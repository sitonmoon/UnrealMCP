#!/usr/bin/env python
# -*- coding: utf-8 -*-
"""Blueprint 节点图追踪器（只读）。

数据来源：unrealmcp `blueprint_find_nodes`（无过滤）返回的 JSON。输出超限时会落盘成文件，
把该路径当第一个参数传进来；落盘文件带 MCP 响应包装层时自动剥离。

    python trace_bp_flow.py <dump.json> list  [regex]
    python trace_bp_flow.py <dump.json> node  <guid>
    python trace_bp_flow.py <dump.json> trace <guid> [--pin Released]
    python trace_bp_flow.py <dump.json> up    <guid>

guid 支持 8 位前缀。纯标准库，需 Python 3.12+（PEP 695 type 别名），
不连接编辑器，只读取落盘的 JSON 文件。

改这个脚本前必须知道的坑
------------------------

- exec 流要方向感知：到达某节点的 input exec 引脚后，要继续走**该节点的
  output exec 引脚**。顺着 linked_to 无脑走会从 input 引脚倒退回上游，
  看起来像死循环。
- 出口引脚名不统一：Sequence 是 then_0 / then_1 / …（按顺序执行），
  Branch 是 then / else，Knot（Reroute）是 InputPin -> OutputPin，
  IsValid 宏是 "Is Valid" / "Is Not Valid"。
- 同一个 Reroute 节点常被多处复用。正向走要用「同一路径上最多展开 2 次」
  的计数防环；只用 visited set 会把正常分支误判成环。
- --pin 只能在起点生效。下游出口叫 then / then_0 / OutputPin，
  每层都筛会走一步就断流。
- 截断提示不能只比行数：walk 提前返回时行数刚好等于上限，
  要单独记一个 truncated 标记。
- 按实际运行的 Python 版本写（最低版本见上，纯标准库）；
  f-string、内建泛型、PEP 695 type 别名、dataclass 均可用，
  现有代码即此风格，维护时沿用。
- 输出含中文，下面的 sys.stdout.reconfigure(encoding='utf-8') 不能删，
  否则 Windows GBK 控制台会 UnicodeEncodeError。
"""

import argparse
import json
import os
import re
import sys
from dataclasses import dataclass, field

try:
    sys.stdout.reconfigure(encoding='utf-8')
except Exception:
    pass

type Node = dict


# 这些节点只做跳转/取值，展开参数没有信息量
NOEXPAND = frozenset({
    'K2Node_VariableGet', 'K2Node_VariableSet', 'K2Node_Knot', 'K2Node_IfThenElse',
    'K2Node_ExecutionSequence', 'K2Node_FunctionEntry', 'K2Node_FunctionResult',
    'K2Node_Event', 'K2Node_CustomEvent', 'K2Node_InputTouch', 'K2Node_InputKey',
    'K2Node_InputAction', 'K2Node_InputAxisEvent', 'K2Node_Self', 'K2Node_Literal',
    'K2Node_Comment', 'K2Node_TunnelBoundary', 'K2Node_MacroInstance',
})
BORING = frozenset({'', 'false', '0', '0.0', 'None', '0, 0, 0', '()'})
SKIP_ARGS = frozenset({'self', 'execute', 'WorldContextObject'})
LINE_WIDTH = 400


class ToolError(Exception):
    pass


@dataclass
class Out:
    """带行上限的输出缓冲。提前 return 时长度刚好等于上限，所以截断要单独记标记。"""

    limit: int
    lines: list[str] = field(default_factory=list)
    truncated: bool = False

    def full(self) -> bool:
        if len(self.lines) >= self.limit:
            self.truncated = True
            return True
        return False

    def push(self, text: str) -> None:
        self.lines.append(text)


class Graph:
    def __init__(self, data: dict, src: str) -> None:
        nodes = data.get('nodes')
        if not isinstance(nodes, list):
            raise ToolError('JSON 里没有 nodes 数组，确认传的是 blueprint_find_nodes 的落盘文件')
        self.data = data
        self.src = src
        self.graph = data.get('graph') or ''
        self.nodes: dict[str, Node] = {}
        for n in nodes:
            guid = n.get('guid')
            if guid:
                self.nodes[guid] = n

    def header(self) -> str:
        kinds: dict[str, int] = {}
        for n in self.nodes.values():
            key = n.get('class') or '?'
            kinds[key] = kinds.get(key, 0) + 1
        top = sorted(kinds.items(), key=lambda kv: (-kv[1], kv[0]))[:6]
        return (f'graph={self.graph} nodes={len(self.nodes)} src={os.path.basename(self.src)} | '
                + ' '.join(f'{k}:{v}' for k, v in top))

    def full_guid(self, guid: str) -> str:
        if guid in self.nodes:
            return guid
        up = str(guid).upper()
        hits = [g for g in self.nodes if g.upper().startswith(up)]
        if len(hits) == 1:
            return hits[0]
        if len(hits) > 1:
            raise ToolError(f'guid 前缀 {guid} 命中 {len(hits)} 个，请给更长的前缀')
        raise ToolError(f'找不到 guid {guid}')

    def node(self, guid: str) -> Node:
        return self.nodes[self.full_guid(guid)]


def _parse_nodes_json(text: str) -> dict | None:
    """解析为 blueprint_find_nodes 的 dict；不是则返回 None。"""
    if not text:
        return None
    try:
        data = json.loads(text)
    except ValueError:
        return None
    if isinstance(data, dict) and isinstance(data.get('nodes'), list):
        return data
    return None


def _unwrap_mcp_text(text: str) -> str | None:
    """客户端落盘的超限结果带 MCP 响应包装层：
    ... [{"type":"text","text":"<真正的 JSON>"}] ...，剥出内层字符串。"""
    idx = text.find('[{"type":"text"')
    if idx < 0:
        return None
    try:
        wrapper, _ = json.JSONDecoder().raw_decode(text, idx)
    except ValueError:
        return None
    if isinstance(wrapper, list) and wrapper and isinstance(wrapper[0], dict):
        inner = wrapper[0].get('text')
        if isinstance(inner, str):
            return inner
    return None


def load(path: str) -> Graph:
    if not os.path.isfile(path):
        raise ToolError(f'文件不存在: {path}')
    try:
        with open(path, 'r', encoding='utf-8') as fp:
            text = fp.read()
    except OSError as exc:
        raise ToolError(f'读取失败: {exc}')
    data = _parse_nodes_json(text)
    if data is None:
        data = _parse_nodes_json(_unwrap_mcp_text(text))
    if data is None:
        raise ToolError(f'不是 blueprint_find_nodes 的 JSON（已尝试自动剥离 MCP 包装层）: {path}')
    return Graph(data, path)


def title_of(n: Node) -> str:
    var = n.get('variable')
    if var:
        return ('SET ' if n.get('class') == 'K2Node_VariableSet' else 'GET ') + var
    return n.get('title') or n.get('class') or '?'


def clip(text: str) -> str:
    return text if len(text) <= LINE_WIDTH else text[:LINE_WIDTH] + '...'


def pin_of(n: Node, name: str) -> dict | None:
    for p in n.get('pins') or []:
        if p.get('name') == name:
            return p
    return None


def src_of(g: Graph, guid: str, pin_name: str, depth: int, seen: set, args_depth: int) -> str | None:
    """输入引脚的值从哪来：链接源节点的标题 + 递归展开它的参数。"""
    n = g.nodes.get(guid)
    if not n:
        return None
    p = pin_of(n, pin_name)
    if not p:
        return None
    links = p.get('linked_to') or []
    if not links:
        dv = p.get('default_value') or ''
        return None if dv in BORING else '=' + dv
    parts = []
    for link in links:
        src_guid = link.get('node_guid')
        sn = g.nodes.get(src_guid)
        if not sn:
            parts.append('?')
            continue
        base = title_of(sn)
        if src_guid in seen or depth >= args_depth or sn.get('class') in NOEXPAND:
            parts.append(base)
            continue
        inner = set(seen)
        inner.add(src_guid)
        args = []
        for sp in sn.get('pins') or []:
            if sp.get('direction') != 'input' or sp.get('type') == 'exec':
                continue
            if sp.get('name') in SKIP_ARGS or sp.get('hidden'):
                continue
            val = src_of(g, src_guid, sp.get('name'), depth + 1, inner, args_depth)
            args.append(f"{sp.get('name')}{val or ''}")
        if args:
            base += '(' + ', '.join(args) + ')'
        parts.append(base)
    return ' | '.join(parts)


def fmt_line(g: Graph, n: Node, indent: int, via: str, args_depth: int) -> str:
    text = f"{' ' * indent}[{n.get('guid', '')[:8]}] {title_of(n)}"
    extra = []
    for p in n.get('pins') or []:
        if p.get('direction') != 'input' or p.get('type') == 'exec':
            continue
        if p.get('name') in SKIP_ARGS or p.get('hidden'):
            continue
        val = src_of(g, n['guid'], p.get('name'), 0, {n['guid']}, args_depth)
        if val:
            extra.append(f"{p.get('name')} {val}")
    if extra:
        text += '  ::  ' + '; '.join(extra)
    if via:
        text += f'   <<{via}>>'
    return clip(text)


def exec_out(n: Node) -> list[dict]:
    return [p for p in (n.get('pins') or [])
            if p.get('direction') == 'output' and p.get('type') == 'exec']


def exec_in_links(g: Graph, guid: str) -> list:
    """全图扫 exec 入边：谁的哪个 output exec 引脚连到了 guid。"""
    res = []
    for n in g.nodes.values():
        for p in n.get('pins') or []:
            if p.get('type') != 'exec' or p.get('direction') != 'output':
                continue
            for link in p.get('linked_to') or []:
                if link.get('node_guid') == guid:
                    res.append((n['guid'], p.get('name')))
    return res


def walk_fwd(g: Graph, guid: str, out: Out, indent: int, seen: dict[str, int],
             opts: argparse.Namespace, via: str) -> None:
    """正向：沿 exec 输出走。必须方向感知——到达某节点的 input exec 引脚后，
    要继续走该节点的 output exec 引脚；顺着 linked_to 无脑走会倒退回上游。"""
    if out.full():
        return
    n = g.node(guid)
    out.push(fmt_line(g, n, indent, via, opts.args))
    count = seen.get(n['guid'], 0)
    # 同一个 Reroute 节点常被多处复用：用「同一路径最多展开 2 次」计数，
    # 纯 visited set 会把正常分支误判成环
    if count >= 2 or indent // 2 >= opts.depth:
        out.push(' ' * indent + '  (stop)')
        return
    inner = dict(seen)
    inner[n['guid']] = count + 1
    for p in exec_out(n):
        # --pin 只筛起点：下游出口叫 then / then_0 / OutputPin，层层筛会立刻断流
        if opts.pin and indent == 0 and p.get('name') != opts.pin:
            continue
        for link in p.get('linked_to') or []:
            walk_fwd(g, link.get('node_guid'), out, indent + 2, inner, opts, p.get('name'))


def walk_up(g: Graph, guid: str, out: Out, indent: int, seen: set, opts: argparse.Namespace) -> None:
    if out.full():
        return
    n = g.node(guid)
    out.push(fmt_line(g, n, indent, '', opts.args))
    if n['guid'] in seen or indent // 2 >= opts.depth:
        out.push(' ' * indent + '  (stop)')
        return
    inner = set(seen)
    inner.add(n['guid'])
    for src, _pin in exec_in_links(g, n['guid']):
        walk_up(g, src, out, indent + 2, inner, opts)


def report(out: Out) -> None:
    for line in out.lines[:out.limit]:
        print(line)
    if out.truncated or len(out.lines) > out.limit:
        print()
        print(f'... 已截断（--lines {out.limit}）：加大 --lines，或用 --pin / --depth 缩小范围')


def cmd_list(g: Graph, opts: argparse.Namespace) -> None:
    try:
        regex = re.compile(opts.pattern, re.I) if opts.pattern else None
    except re.error as exc:
        raise ToolError(f'正则无效: {exc}')
    rows = []
    for n in g.nodes.values():
        hay = ' '.join(str(n.get(k)) for k in ('title', 'variable', 'class', 'comment') if n.get(k))
        if regex and not regex.search(hay):
            continue
        rows.append(f"[{n.get('guid', '')[:8]}] {(n.get('class') or '').replace('K2Node_', '')}"
                    f"  {title_of(n)}  @{n.get('x')},{n.get('y')}")
    rows.sort()
    out = Out(opts.lines)
    for row in rows:
        if out.full():
            break
        out.push(row)
    report(out)


def cmd_node(g: Graph, opts: argparse.Namespace) -> None:
    n = g.node(opts.guid)
    print(f"[{n.get('guid')}] <{n.get('class')}> {title_of(n)}  graph={g.graph}  @{n.get('x')},{n.get('y')}")
    if n.get('comment'):
        print(f"comment: {n['comment']}")
    for p in n.get('pins') or []:
        links = ', '.join(f"{l.get('node_guid', '')[:8]}.{l.get('pin')}"
                          for l in (p.get('linked_to') or []))
        print(f"  {p.get('direction')} {p.get('type') or ''} {p.get('name')}"
              f"{' (hidden)' if p.get('hidden') else ''}"
              f"{' =' + p['default_value'] if p.get('default_value') else ''}"
              f"{' -> ' + links if links else ''}")
        for sp in p.get('sub_pins') or []:
            print(f'      sub {sp}')


def cmd_trace(g: Graph, opts: argparse.Namespace) -> None:
    out = Out(opts.lines)
    walk_fwd(g, opts.guid, out, 0, {}, opts, '')
    report(out)


def cmd_up(g: Graph, opts: argparse.Namespace) -> None:
    out = Out(opts.lines)
    walk_up(g, opts.guid, out, 0, set(), opts)
    report(out)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog='trace_bp_flow.py',
        description='Blueprint 节点图追踪器（只读）。第一个参数是 blueprint_find_nodes 落盘的 JSON。')
    parser.add_argument('dump', help='blueprint_find_nodes 输出的 JSON 文件路径')
    sub = parser.add_subparsers(dest='cmd')
    sub.required = True

    p = sub.add_parser('list', help='按正则列出节点，用于挑起点')
    p.add_argument('pattern', nargs='?', default='', help='匹配 title / variable / class / comment')
    p.add_argument('--lines', type=int, default=150)
    p.set_defaults(func=cmd_list)

    p = sub.add_parser('node', help='打印单个节点的全部引脚与连线')
    p.add_argument('guid')
    p.set_defaults(func=cmd_node)

    p = sub.add_parser('trace', help='正向追 exec 流')
    p.add_argument('guid')
    p.add_argument('--pin', default='', help='只筛起点的 exec 输出引脚名，如 Released')
    p.add_argument('--depth', type=int, default=40)
    p.add_argument('--args', type=int, default=3, help='数据引脚参数展开深度')
    p.add_argument('--lines', type=int, default=400)
    p.set_defaults(func=cmd_trace)

    p = sub.add_parser('up', help='反向查谁触发了这个节点')
    p.add_argument('guid')
    p.add_argument('--depth', type=int, default=12)
    p.add_argument('--args', type=int, default=2)
    p.add_argument('--lines', type=int, default=200)
    p.set_defaults(func=cmd_up)

    return parser


def main(argv: list[str]) -> int:
    opts = build_parser().parse_args(argv)
    g = load(opts.dump)
    if getattr(opts, 'guid', None):
        g.full_guid(opts.guid)  # 先校验，免得错误信息前面还挂着一行 header
    print(g.header())
    opts.func(g, opts)
    return 0


if __name__ == '__main__':
    try:
        sys.exit(main(sys.argv[1:]))
    except ToolError as exc:
        print(f'ERROR: {exc}')
        sys.exit(1)
    except BrokenPipeError:
        sys.exit(1)
