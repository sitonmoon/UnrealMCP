---
name: unrealmcp-code-trace
description: Traces how a gameplay behavior is implemented across Blueprint graphs and engine C++ (reflection info), read-only, using unrealmcp node/link/flow queries (blueprint_get_node, blueprint_list_links, blueprint_trace_flow, blueprint_find_node_references) plus a bundled graph tracer fallback. Use when asked how a Blueprint works, why a click/input/interaction/UI/camera flow behaves a certain way, where a BlueprintNativeEvent or BlueprintImplementableEvent is implemented, or when a whole EventGraph would exceed the token limit. Do not use to modify any asset or Blueprint - use the matching editing skill instead.
---

# 代码追踪（蓝图 / C++）

只读分析一个行为在蓝图与 C++ 两层的完整链路，结论落到「资产路径 + 图名 + 节点」或 `file:line`。不改资产、不签出、不编译。

## 两层结构

| 层 | 位置 | 怎么进 |
| --- | --- | --- |
| 蓝图 | `Content/**/*.uasset`（二进制，禁止直接读） | unrealmcp MCP，见下 |
| C++ | 工程 `Source`、插件 `Source` | grep 类名 / 函数名 |

串联方式：C++ 的 `BlueprintNativeEvent` / `BlueprintImplementableEvent` → 蓝图里的同名函数或事件 → 蓝图函数体里继续调用的其它蓝图函数 / C++ `BlueprintCallable`。要看某个蓝图类自己的变量、函数、事件、父类，先用 `blueprint_get_info`（必要时配合 `blueprint_list_variables`、`blueprint_list_functions`、`blueprint_list_overrides`、`blueprint_list_callables`），比整图 dump 省 token，也便于确定要进哪个函数图。

`Saved/`、`Intermediate/`、`Binaries/`、`DerivedDataCache/` 一律不读。

## 蓝图侧只读工具

| 目的 | 工具 |
| --- | --- |
| 父类 / 变量 / 函数 / 图表清单 | `blueprint_get_info`、`blueprint_list_graphs` |
| 定位节点（title、variable、function 子串） | `blueprint_find_nodes`，支持 `offset` / `limit` / `node_fields` |
| 单节点完整引脚与链接 | `blueprint_get_node`，guid 支持 8 位以上唯一前缀；链接自带 `node_class` / `node_title` |
| 单节点出入边 | `blueprint_list_links`，`direction=in/out/both`，`pin` 可选 |
| exec 正向/反向追踪 | `blueprint_trace_flow`，`direction=down/up`、`start_pin`、`max_nodes`、`max_depth` |
| 跨图查函数 / 变量 / 事件引用 | `blueprint_find_node_references`（单个蓝图内） |
| 跨蓝图资产查引用 | `blueprint_search_nodes`、`blueprint_search_node_references` |
| 小图整体读取 | `blueprint_find_nodes`（不传过滤即列全量），支持 `offset` / `limit` / `node_fields` |
| 让用户自己看 | `asset_locate(open_editor=true)`、`blueprint_open_function` |

`asset_search` / `asset_get_reference_report` / `level_search_actors`（编辑器世界与 `world="pie"`）默认只返回精简字段（`object_path`、`asset_name`、`class` 等）；需要 `filesystem_path`、`rotation`、`hard/soft/game` 等字段时传 `fields=["*"]`。

**优先用 `blueprint_get_node` + `blueprint_list_links` + `blueprint_trace_flow`**，不要先整图 dump：EventGraph 动辄几十万字符，会浪费 token。只有旧插件构建缺这些工具、或确实需要一次性完整图时，才走下面的整图落盘回退。

落盘文件可能带 MCP 响应包装层（`The MCP server responded with: [{"type":"text","text":"..."}]`），脚本会自动剥离，直接把工具结果里给出的路径当第一个参数。不要分段 `Read` 这个 JSON。

## 回退：整图落盘脚本

`scripts/trace_bp_flow.py`（位于本技能目录下），纯标准库，需 Python 3.12+。仅在 `blueprint_get_node` / `blueprint_trace_flow` 不可用或需要一次看全图时使用。把 `<落盘JSON>` 换成 `blueprint_find_nodes`（无过滤）结果里给出的落盘文件路径，`<python>` 换成本机可用的 Python 3.12+ 解释器：

```bash
PY=<python>
S=<本技能目录>/scripts/trace_bp_flow.py
D=<blueprint_find_nodes 落盘的 JSON 路径>

"$PY" "$S" "$D" list  'InputTouch|Click Action|Event Tick'   # 按 title/variable 正则找节点，输出 GUID
"$PY" "$S" "$D" trace EF60941A --pin Released --lines 60     # 正向追 exec 流
"$PY" "$S" "$D" up    1BE9FFF6                               # 反向查谁触发了它
"$PY" "$S" "$D" node  2073F01A                               # 单节点全部引脚与连线
```

guid 支持前缀，8 位够用。`--pin` 只筛起点的 exec 输出（例如 `InputTouch` 有 Pressed / Released / Moved 三个出口）。输出是缩进树：`[guid8] 标题 :: 数据引脚来源 <<上游 exec 引脚名>>`，数据引脚会递归展开纯节点的参数（`Branch` 的 Condition、`SET` 的赋值来源、函数调用的实参）。每次调用第一行是 `graph= nodes= src=` 加 class 计数，用来确认喂对了文件。`list <regex>` 不限于挑起点：任何要拿 GUID 的节点（如某个函数调用）都能按 title / variable 正则定位，不要退回用 shell 过滤 JSON。

选项：`--depth`（层数，trace 默认 40、up 默认 12）、`--args`（参数展开深度，默认 3 / 2）、`--lines`（输出行上限，默认 400 / 200 / list 150，截断会提示）。出错只打一行 `ERROR: ...` 并返回 1，不吐 traceback。

要改这个脚本，**先读它 docstring 里的「改这个脚本前必须知道的坑」**（exec 流方向感知、各类节点的出口引脚名、Reroute 复用导致的防环计数、`--pin` 只在起点生效、截断标记、UTF-8 重设不能删）。那些是维护知识，和追踪任务本身无关，所以放在脚本里而不是这里。

## 判读要点

- **bool 返回值的语义由调用方决定**。先分清调用点是门禁还是 fallback 链：某个「尝试做 X」的函数返回 false 可能只表示「这次不算 X」，调用方随后照样走别的分支并 `return true`。结论要沿调用点下游的 exec 链确认，不要只凭函数名判断。
- **同类判定常有两套阈值**（例如访问距离与锁定距离、交互半径与选中半径）。遇到「明明失败却生效」先怀疑阈值不一致。
- **认死代码**：定义却从未调用的函数 / 宏、exec 没接上的 Return Node、`PrintString` 调试节点、大段注释掉的逻辑。不要把它们写进结论。
- **判定某蓝图变量是否真被消费（删变量前的只读核实）**：「所有实例都被统一赋了同一个值」≠「被消费」——赋值可能只是历史遗留的设计器默认，没有任何逻辑读它。三路核实后才能下「死变量」结论：① 各 referencer 图 `blueprint_find_node_references(variable=…)`（先 `asset_get_reference_report` 拿全 referencer，逐个查，别只查声明它的蓝图；跨资产可用 `blueprint_search_node_references`）；② 子类与关卡里的实例覆盖值（`level_get_actor` / `asset_get_properties`）；③ C++ `grep`（排除生成目录）。真正的驱动常落在 `PreConstruct`、`Construct` 或 Construction Script 图里，别只看变量列表就判断用途。
- **实例可编辑变量的运行期生效值可能被代码覆盖**：设计器里读到的（如 `widget_get_widget` 的 `properties`）只是初值；父界面常在初始化 / 刷新函数里调 `Set*` 把它改成运行期值。审计「有效值」要同时看设计器默认与运行期调用点两处，只报设计器值会漏。
- **`TraceTypeQueryN` → 通道名**：N 是引擎 TraceTypeMapping 的序号：Visibility=1、Camera=2，其后按 Channel 编号升序收录工程 `Config/DefaultEngine.ini` 中 `bTraceType=True` 的自定义通道（False 的不计入）。通道增删后按同规则重数，不要沿用旧序号。
- **谁能被射线命中由碰撞预设决定**：查 `DefaultEngine.ini` 的 `+Profiles=` 和 C++ 里的 `SetCollisionProfileName`，也可用 `blueprint_get_collision` / `level_get_collision` 读组件实际设置。

## 不要做

- 不改 uasset：`blueprint_set_*` / `blueprint_add_*` / `blueprint_remove_*` / `blueprint_compile` / `asset_save_dirty` / `sourcecontrol_*` 都不属于分析。需要改动时先问用户。
- 不签出、不改文件属性，全程只读。
- 不用 `Read` 打开 `.uasset` / `.umap`（二进制）。
- 不要只看一层就下结论：决定性判定可能落在蓝图或 C++ 的任意一层。

## 常见失败

| 现象 | 处理 |
| --- | --- |
| MCP 报编辑器未连接 | 先 `editor_ping`；编辑器没起就请用户自行启动编辑器后重试；仍不可用时退化为 C++ grep 的静态分析 |
| `blueprint_find_nodes` 结果被截断 | 优先改用 `blueprint_get_node` / `blueprint_trace_flow`；确需整图时用结果里给出的落盘路径当脚本第一个参数 |
| `blueprint_get_node` 返回 `AmbiguousGuid` | guid 前缀太短；用 `error.details.candidates` 里更长的前缀 |
| `blueprint_trace_flow` 只走一两步就停 | `start_pin` 名写错（它只筛起点），或该节点出口不叫 `then`；先 `blueprint_list_links` 看引脚 |
| `blueprint_trace_flow` 返回 `truncated:true` | 提高 `max_nodes` / `max_depth`，或从更靠后的节点继续追 |
| C++ 里函数没有实现体 | 是 `BlueprintImplementableEvent` 或实现在蓝图的 `BlueprintNativeEvent`；grep `_Implementation` 找 C++ 默认实现，再去蓝图里找同名事件 / 函数 |
| 报「不是 blueprint_find_nodes 的 JSON」 | 脚本已自动剥离 MCP 包装层；仍报错说明传的不是完整落盘文件（如只复制了预览片段），改用工具结果里给出的落盘路径 |
| `UnicodeEncodeError` 或中文乱码 | 别删脚本开头的 stdout `reconfigure`；Windows 下可设环境变量 `PYTHONUTF8=1` |
