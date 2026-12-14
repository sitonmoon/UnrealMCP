# UnrealMCP（UE4适用版）

让 Cursor 等 MCP 客户端通过自然语言操作 **Unreal Editor 4.27** 的编辑器插件，包含两部分：

- `Source/`：C++ 编辑器插件（模块 `UnrealMCP`，类型 Editor，仅 Win64）。在编辑器里监听本机 TCP 端口，执行蓝图、材质、关卡、资产等操作。
- `Python/`：Python MCP 服务（包名 `unrealmcp`）。通过 stdio 对接 Cursor，把每个 MCP 工具调用转换成发给编辑器的 JSON 消息。

不依赖任何特定工程的模块或路径，**816 个工具、39 个命名空间**，完整清单见 `Python/TOOL_INDEX.md`。

许可证为 **MIT**（见根目录 `LICENSE`）：可自由使用、修改与再分发。

---

## 一、目录结构

```
UnrealMCP/
├─ UnrealMCP.uplugin
├─ README.md                      本文
├─ LICENSE                        MIT
├─ .gitignore / .gitattributes
├─ Source/UnrealMCP/
│  ├─ UnrealMCP.Build.cs
│  ├─ Public/                     模块与设置类头文件
│  └─ Private/
│     ├─ UnrealMCP.cpp           模块入口：启动 TCP 服务
│     ├─ Server/                  TcpServer（收发）、Dispatcher（分发到 Handler）
│     ├─ Handlers/                按领域分目录的 C++ 处理器（真正调引擎 API 的地方）
│     │  ├─ Blueprints/  Assets/  Levels/  Rendering/  Animation/
│     │  ├─ Gameplay/    Meshes/  Core/
│     └─ Utils/                   参数解析、签出保存、编译等共用助手
├─ Agent/                         给 AI 用的规则与技能（需复制到你的工程里，见 2.7）
│  ├─ AGENTS.md                   全局规则模板（资产读写、删除、临时资产、验收等约束）
│  └─ skills/                     11 个技能，每个一个子目录，正文是 SKILL.md
└─ Python/
   ├─ pyproject.toml / requirements.txt   依赖：mcp>=2.2.0（官方 Python MCP SDK）
   ├─ mcp.example.json                    Cursor 配置示例
   ├─ tool_index.py / TOOL_INDEX.md       工具清单生成器与生成结果
   └─ src/unrealmcp/
      ├─ server.py                        MCP 服务入口，注册全部工具模块
      ├─ paths.py                         定位 UE 工程目录
      ├─ protocol/messages.py             消息名常量（如 "blueprint.add_variable"）
      ├─ transport/editor_client.py       TCP 客户端：把消息发给编辑器
      └─ tools/                           MCP 工具函数，一个文件对应一个领域
```

---

## 二、安装

### 1. 环境要求

| 项 | 要求 |
| --- | --- |
| 引擎 | **UE 4.27.x**，Launcher 发布版或源码版均可（插件 `EngineVersion` 写的是 4.27.0） |
| 系统 | Windows 64 位（插件 `WhitelistPlatforms` 仅 Win64；Python 侧用到了 `ctypes.windll`） |
| 编译 | Visual Studio 2019（含 UE 4.27 所需组件），工程需要是 C++ 工程 |
| Python | 3.10 及以上 |
| MCP 客户端 | Cursor（或任何支持 stdio MCP 的客户端） |

### 2. 放置并编译插件

插件依赖的引擎模块较多，且需要在引擎里启用这些插件：`Niagara`、`GameplayAbilities`、`CommonUI`、`PythonScriptPlugin`。`.uplugin` 已声明依赖，启用本插件时会自动带上。

**方式 A：放进工程（推荐）**

1. 把整个 `UnrealMCP` 文件夹复制到 `<你的工程>/Plugins/UnrealMCP`。
2. 右键 `.uproject` → Generate Visual Studio project files。蓝图工程需要先新建一个 C++类，把它转成 C++ 工程。
3. 用 VS 编译 `<工程名>Editor | Win64 | Development`，或直接用 UBT/`Build.bat` 编译。
4. 打开编辑器，Edit → Plugins，搜索 `UnrealMCP` 并启用，重启编辑器。

**方式 B：先打包成预编译插件，再分发给没有编译环境的人**

```bat
"<UE_4.27>\Engine\Build\BatchFiles\RunUAT.bat" BuildPlugin ^
  -Plugin="<路径>\UnrealMCP\UnrealMCP.uplugin" ^
  -Package="<输出目录>\UnrealMCP" -TargetPlatforms=Win64 -Rocket
```

产物里带 `Binaries/`，可直接复制到任意 4.27 工程的 `Plugins/` 下，不需要再编译。

### 3. 插件设置

Project Settings → Plugins → **UnrealMCP**（保存在 `DefaultEditor.ini`）：

| 设置 | 默认 | 说明 |
| --- | --- | --- |
| `BindAddress` | `127.0.0.1` | 监听地址。**没有鉴权**，请保持回环地址，不要改成对外地址 |
| `bAutoStart` | `true` | 编辑器启动时自动开启服务 |
| `RequestTimeoutSeconds` | `120` | 单个请求在游戏线程上的等待上限 |

编辑器启动后会在 11000–25000 里随机挑一个空闲端口，并写入 `<工程>/Saved/UnrealMCPPort.txt`（内容含 `port=` 与 `pid=`）。Python 侧每次连接前读这个文件，因此**不需要手动配置端口**。

### 4. 安装 Python 依赖

```bat
python -m venv .venv
.venv\Scripts\python.exe -m pip install -r Plugins\UnrealMCP\Python\requirements.txt
```

也可以用 `pip install -e Plugins\UnrealMCP\Python`，装好后有 `unrealmcp` 命令。

### 5. 在 Cursor 里接入

在 UE 工程根目录用 Cursor 打开，新建 `.cursor/mcp.json`（模板见 `Python/mcp.example.json`）：

```json
{
  "mcpServers": {
    "unrealmcp": {
      "command": "${workspaceFolder}/.venv/Scripts/python.exe",
      "args": ["-m", "unrealmcp"],
      "cwd": "${workspaceFolder}/Plugins/UnrealMCP/Python",
      "env": {
        "PYTHONPATH": "${workspaceFolder}/Plugins/UnrealMCP/Python/src"
      }
    }
  }
}
```

然后在 Cursor 设置 → MCP 里启用 `unrealmcp`。成功后会列出 816 个工具。

可选环境变量（写在上面的 `env` 里）：

| 变量                                                                       | 作用                                                                                        |
| ------------------------------------------------------------------------ | ----------------------------------------------------------------------------------------- |
| `UNREALMCP_PROJECT_DIR`                                                  | 工程目录（含 `.uproject`）。**插件不在** `<工程>/Plugins` **下时必填**，例如装在引擎的 `Engine/Plugins`             |
| `UNREALMCP_TOOLSET`                                                      | 限定暴露的工具命名空间，如 `@core`、`@content`、`@level`、`@ui`、`@anim`、`@perf`，或 `asset,blueprint` 这样的列表 |
| `UNREALMCP_PORT` / `UNREALMCP_PORT_FILE` / `UNREALMCP_HOST`              | 手动指定端口、端口文件位置、主机                                                                          |
| `UNREALMCP_TIMEOUT`                                                      | Python 侧默认超时（秒，默认 125）                                                                    |
| `UNREALMCP_LOG_DIR` / `UNREALMCP_CAPTURE_DIR` / `UNREALMCP_BEHAVIOR_DIR` | 覆盖 Python 日志、截图、行为记录目录                                                                    |
| `UNREALMCP_STRICT_PARAMS`                                                | 默认开启，工具收到不认识的参数名会直接报错；设为 `0` 可关闭                                                          |

工具很多，会占用较多上下文。日常只用某一类工作时，建议设置 `UNREALMCP_TOOLSET`。预设如下：

| 预设 | 命名空间 |
| --- | --- |
| `@core` | asset, editor, logs, project, stats, console |
| `@content` | asset, fbx, audio, texture, staticmesh, skeletalmesh, material, mpc, niagara, particle, vectorfield, editor, logs, stats |
| `@level` | level, pie, asset, editor, logs, stats, console |
| `@perf` | perf, level, pie, console, editor, logs, stats |
| `@anim` | anim, animblueprint, skeletalmesh, blueprint, asset, level, editor, logs, stats |
| `@ui` | widget, blueprint, asset, level, pie, editor, logs, stats |

### 6. 验证

1. 先启动 UE 编辑器（工程里启用了插件）。
2. 在 Cursor 里让 Agent 调用 `editor_ping`，应返回工程名、引擎版本 `4.27.x`、插件版本、构建配置。
3. 再调用 `asset_search` 之类的只读工具确认链路正常。

### 7. 安装 AI 规则与技能（强烈建议）

只装插件，Agent 只"能调用"工具，但不知道哪些操作有风险、该按什么顺序做。`Agent/` 目录里的规则和技能就是补这一层的，它们是用这套 MCP 实际操作资产时总结出的约束与做法。

**放到哪里**

| 源（插件内） | 目标（你的工程内） | 作用 |
| --- | --- | --- |
| `Plugins/UnrealMCP/Agent/AGENTS.md` | `<工程>/AGENTS.md`（与 `.uproject` 同级） | 全局规则，Cursor 每次对话都会自动读取 |
| `Plugins/UnrealMCP/Agent/skills/<技能名>/` | `<工程>/.cursor/skills/<技能名>/` | 技能，Agent 在命中场景时按需读取 |

PowerShell 一键复制（在工程根目录执行）：

```powershell
Copy-Item Plugins\UnrealMCP\Agent\AGENTS.md .\AGENTS.md
New-Item -ItemType Directory -Force .cursor\skills | Out-Null
Copy-Item Plugins\UnrealMCP\Agent\skills\* .cursor\skills\ -Recurse -Force
```

工程根目录已经有 `AGENTS.md` 时，不要覆盖，把需要的章节合并进去。复制完成后重开 Cursor 对话即可生效。技能目录名要保持原样，技能之间会按名字互相引用。

**怎么用**

- 不需要手动调用。Agent 会先读 `AGENTS.md`，再按它里面的"技能索引"在命中场景时读取对应的 `SKILL.md`。
- 也可以在对话里直接点名，例如"按 `unrealmcp-delete-asset` 删除这批资产"。
- 规则按你的团队习惯改：`AGENTS.md` 和各 `SKILL.md` 都是普通 Markdown，可以直接编辑。例如你们不使用源码管理，可以删掉 `AGENTS.md` 里的"源码管理"一节。
- 技能里的脚本放在各自的 `scripts/` 下，需要连编辑器运行。它们会按 `UNREALMCP_PYTHON_SRC` 环境变量，或从当前目录向上查找 `Plugins/UnrealMCP/Python/src` 来定位本插件的 Python 包。建议在工程根目录下运行，并使用装好依赖的那个 Python 解释器。

**包含哪些技能**

| 技能 | 用途 | 附带脚本 |
| --- | --- | --- |
| `unrealmcp-usage` | 调用方契约：参数与返回约定、PIE 写边界、超时恢复、批量与分页、常见误判。**最基础，所有操作前都应读** | 无 |
| `unrealmcp-delete-asset` | 安全删除资产：预检、错误码、内存引用判定、批量风险 | `analyze_unused_assets.py`、`delete_assets_from_manifest.py` |
| `unrealmcp-rename-asset` | 重命名与移动资产，处理 redirector 与引用方验证 | 无 |
| `unrealmcp-repoint-references` | 把材质、Niagara、蓝图、控件等对旧资产的引用改指向新资产 | 无 |
| `unrealmcp-clean-stale-import` | 清除失效引用与残留 import | 无 |
| `unrealmcp-asset-import` | 导入 FBX、图片、音频，重导入语义 | 无 |
| `unrealmcp-level-edit` | 关卡与 Actor 的安全编辑、保存、复制与移动 | 无 |
| `unrealmcp-level-screenshot` | 关卡视口截图 | 无 |
| `unrealmcp-pie-ui-interaction` | PIE 里的 UMG 与指针交互：探测、点击、拖拽 | `pie_probe.py` |
| `unrealmcp-perf-profile` | 性能采集与分析：基线、热点、内存报告 | 无 |
| `unrealmcp-code-trace` | 只读追踪蓝图节点与执行链路 | `trace_bp_flow.py` |

`AGENTS.md` **里约束了什么**（详见该文件）

- 编辑器状态只以 `editor_status` / `editor_ping` 判定；禁止强杀；超时后先取回结果再决定是否重发。
- 资产内部信息只通过 MCP 读取，禁止直接读写 `.uasset` / `.umap`；资产写操作串行。
- 临时资产只放自己的 `/Game/Developers/<用户名>`，正式内容不得引用 Developer 目录。
- 删除资产必须预检，`force` 有明确的禁用范围。
- 引用类改动以资产自身属性或重载后日志验收，Asset Registry 只作初筛。
- 完成前以 `asset_list_dirty` 基线检查，不留空签出与脏包。

---

## 三、MCP 工作流程

### 1. 总览：一次工具调用经过哪几层

```
用户需求
   │  ① Agent 看到的是工具清单（工具名 + 参数 schema），来自 Python 里的 @mcp.tool 函数
   ▼
Cursor / Agent 发起 MCP 调用   tools/call  blueprint_add_variable {...}
   │  ② stdio（MCP 协议）
   ▼
Python MCP 服务（unrealmcp，server.py）
   │  ③ 命中 tools/blueprint/members.py 里的 blueprint_add_variable()
   │     函数体调用  client.call(messages.BLUEPRINT_ADD_VARIABLE, {...})
   ▼
transport/editor_client.py  的  EditorClient.call()
   │  ④ 组装 {"id": <uuid>, "method": "blueprint.add_variable", "params": {...}}
   │     加 4 字节大端长度头，经 TCP 发到 127.0.0.1:<端口>（端口读自 Saved/UnrealMCPPort.txt）
   ▼
编辑器内 C++ 插件：Server/UnrealMCPTcpServer.cpp
   │  ⑤ 读出整帧 JSON，交给 Dispatcher->DispatchOnGameThread()
   ▼
Server/UnrealMCPDispatcher.cpp
   │  ⑥ AsyncTask 切到游戏线程；把 "blueprint.add_variable" 按第一个 '.' 拆成
   │     命名空间 blueprint + 方法 add_variable；在 Handlers 表里找到对应 Handler
   ▼
Handlers/Blueprints/UnrealMCPBlueprintHandler*.cpp
   │  ⑦ Handle() 里按方法名分支 → HandleAddVariable()
   │  ⑧ 调用引擎自己的编辑器 API 完成修改，再编译、保存
   ▼
结果 JSON 原路返回：Handler → Dispatcher → TCP → Python（unwrap）→ MCP → Agent
```

### 2. 以 `blueprint_add_variable` 为例（加蓝图变量）

| 步骤 | 文件 | 内容 |
| --- | --- | --- |
| Python 工具 | `Python/src/unrealmcp/tools/blueprint/members.py` | `blueprint_add_variable(path, name, type, container, value_type, default_value, compile, save)`，只做参数转发 |
| 消息名 | `Python/src/unrealmcp/protocol/messages.py` | `BLUEPRINT_ADD_VARIABLE = "blueprint.add_variable"` |
| 发送 | `Python/src/unrealmcp/transport/editor_client.py` | `call()` 组 JSON、加长度头、发 socket；带重试、超时、请求 id |
| 接收 | `Source/UnrealMCP/Private/Server/UnrealMCPTcpServer.cpp` | 读长度头和 JSON，调 `DispatchOnGameThread` |
| 分发 | `Source/UnrealMCP/Private/Server/UnrealMCPDispatcher.cpp` | 切游戏线程；按命名空间找 Handler；失败时回滚本次签出 |
| 命名空间 | `Handlers/Blueprints/UnrealMCPBlueprintHandler.h` | `GetNamespace()` 返回 `"blueprint"`；Handler 在 `TcpServer.cpp` 里用 `RegisterHandler` 注册 |
| 方法分支 | `Handlers/Blueprints/UnrealMCPBlueprintHandler_3.cpp` | `Handle()` 里 `if (Method == TEXT("add_variable")) return HandleAddVariable(Params);` |
| 封装逻辑 | `Handlers/Blueprints/UnrealMCPBlueprintHandlerMembers.cpp` | `HandleAddVariable`：加载蓝图 → 解析类型 → 签出 → 调引擎 API → 编译保存 |

`HandleAddVariable` 的核心流程：

1. `LoadBlueprint()`：按路径加载资产，确认是蓝图（项目助手）。
2. `FUnrealMCPUtils::ParsePinType()`：把 `"float"`、`"array"` 这类字符串翻译成引擎的 `FEdGraphPinType`（项目助手）。
3. `FUnrealMCPUtils::CheckoutPackage()`：源码管理签出，内部用引擎的 `USourceControlHelpers`。
4. `FBlueprintEditorUtils::AddMemberVariable(...)`**：引擎自带 API，等同于在蓝图编辑器里点"添加变量"。**
5. `FinishBlueprintWrite()`：`MarkBlueprintAsStructurallyModified` → `FKismetEditorUtilities::CompileBlueprint`（如 `compile=true`）→ `UPackage::SavePackage`（如 `save=true`）。

连引脚 `blueprint_connect_pins` 同理：Python 在 `tools/blueprint/graph.py`，C++ 在 `UnrealMCPBlueprintHandlerGraph.cpp` 的 `HandleConnectPins`，核心是引擎的 `UEdGraphSchema::CanCreateConnection` 与 `TryCreateConnection`。

### 3. 例外：`console_python_exec`

这个工具没有固定的 Handler 方法。Python 把一段 Python 代码字符串发给编辑器，由编辑器内置的 `PythonScriptPlugin` 直接执行，使用引擎自带的 `unreal.*` API。它灵活，适合批量或循环逻辑，但没有专用工具的参数校验和自动回滚签出。

### 4. 编辑器端的保护机制

- **游戏线程执行**：所有 Handler 都在游戏线程运行，避免多线程改资产。
- **请求去重与结果缓存**：每个请求带 id。同一个 id 重发会直接返回缓存结果（缓存 120 秒），避免写操作被重复执行。
- **超时不丢结果**：请求超时后，编辑器仍会继续执行并缓存结果；用 `editor_get_request_result` 按请求 id 取回，不要直接重发写操作。
- **签出日志**：每个工具执行前后有签出日志，失败时回滚本次签出。
- **大响应落盘**：响应超过约 8MB（CVar `UnrealMCP.SpillBytes`）会写到 `Saved/UnrealMCP_Results/`，只返回路径和预览。

### 5. 错误怎么读

返回里 `ok=false` 时有 `error.code` 与 `error.message`，常见的：

| code | 含义 |
| --- | --- |
| `EditorUnavailable` | 找不到端口文件或连不上编辑器：编辑器没开，或插件没启用 |
| `Timeout` | 请求超时；`details.still_running=true` 时编辑器还在执行，用 `editor_get_request_result` 取回 |
| `MethodNotFound` | 命名空间或方法名不存在，会给出相近名称提示 |
| `InvalidRequest` | 参数缺失或类型不对 |
| `AssetNotFound` / `CheckoutFailed` / `SaveFailed` | 资产、签出、保存环节失败 |

---

## 四、如何新增一个工具

1. **消息名**：在 `Python/src/unrealmcp/protocol/messages.py` 加常量，例如 `FOO_DO_SOMETHING = "foo.do_something"`。
2. **Python 工具**：在 `Python/src/unrealmcp/tools/foo.py` 里的 `register(mcp, client)` 中用 `@mcp.tool()` 写函数，函数体里 `client.call(messages.FOO_DO_SOMETHING, {...})`。新模块要在 `server.py` 的导入和 `_REGISTRARS` 里登记。
3. **C++ Handler**：在对应领域的 Handler 里实现 `HandleDoSomething(const TSharedPtr<FJsonObject>& Params)`，并在 `Handle()` 里加 `if (Method == TEXT("do_something")) ...`。新命名空间需要新建 Handler 类（实现 `IUnrealMCPHandler`，`GetNamespace()` 返回 `"foo"`），并在 `UnrealMCPTcpServer.cpp` 里 `RegisterHandler`。
4. **方法目录（可选）**：把方法名补进 `Private/Utils/UnrealMCPMethodCatalog.inl`，只用于"方法名拼错"时给提示，不影响功能。
5. **刷新清单**：在 `Python/` 目录执行 `python tool_index.py --write`，再用 `--check` 检查。
6. 编译插件，重启编辑器，并重载 Cursor 里的 MCP 服务。

---

## 五、已知限制与安全

- **已在 UE 4.27 Launcher 发布版上完成一次编辑器模块编译验证。** 相对部分源码定制引擎，Message Log 枚举、Safe Zone 覆盖，以及材质的 `ramp_color` / `mobile_skin` / `mobile_separate_translucency_after_pp` 已改为发布版公开 API；其它引擎差异仍可能存在。
- `sourcecontrol` 系列工具围绕 Perforce 设计，其它源码管理提供者下功能会受限。
- `gas` 系列只覆盖引擎自带的 `GameplayAbilities` 对象。
- **没有鉴权。** 任何能连上本机端口的程序都可以改你打开的工程。不要把 `BindAddress` 改成非回环地址，也不要在不信任的环境里启用。
- **只面向编辑器，不进入打包产物。** 模块类型是 Editor。
- 写操作（改蓝图、保存资产、删除资产等）会直接作用于工程。首次试用建议在可丢弃的测试工程里进行。
- Python 侧使用了 Windows 专有的 `ctypes.windll`（判断进程是否存活），目前仅支持 Windows。

---

## 六、排障

| 现象 | 处理 |
| --- | --- |
| MCP 服务启动即退出，日志里有 `Unreal project not found above ...` | 插件不在 `<工程>/Plugins` 下。设置环境变量 `UNREALMCP_PROJECT_DIR` 指向含 `.uproject` 的目录 |
| `EditorUnavailable` | 编辑器没启动、插件没启用，或 `bAutoStart` 被关闭。看 `Saved/UnrealMCPPort.txt` 是否存在，并确认其中 `pid` 对应的进程还活着 |
| 工具列表是空的或工具太少 | 检查 `UNREALMCP_TOOLSET` 是否限制过头，名称不存在会被忽略 |
| 编译报找不到某个模块 | 确认 `Niagara`、`GameplayAbilities`、`CommonUI`、`PythonScriptPlugin` 在你的引擎里存在并可启用 |
| 保存失败 `EditorInPlay` | PIE 运行期间不能保存资产，先停止 PIE |
| 调 `editor_ping` 正常，但别的工具超时 | 用 `editor_get_request_result` 按请求 id 取回结果，不要直接重发写操作 |
| 想看底层日志 | 编辑器侧 `Saved/Logs/<工程名>.log` 里搜 `LogUnrealMCP`；Python 侧日志在 `Saved/UnrealMCP_Py/` |
