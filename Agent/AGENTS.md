# 工程 AI 协作规则（UnrealMCP 通用模板）

本文件是使用 UnrealMCP 操作 Unreal 4.27 编辑器时，AI（Cursor 等）应遵守的全局规则。使用时放到**工程根目录**（与 `.uproject` 同级），文件名保持 `AGENTS.md`。Cursor 会自动读取。可以按自己团队的约定增删。

## 目录

- [使用方式](#使用方式)
- [技能索引](#技能索引)
- [编辑器与 MCP](#编辑器与-mcp)
- [资产读取](#资产读取)
- [资产修改](#资产修改)
- [临时测试资产](#临时测试资产)
- [资产删除](#资产删除)
- [源码管理](#源码管理)
- [引用类改动的验收](#引用类改动的验收)
- [完成前检查](#完成前检查)

## 使用方式

- 本文件的约束优先于技能。技能细化本文，不得放宽本文的硬性禁令。
- 技能位于 `.cursor/skills/<技能名>/SKILL.md`。动手前先按下表判断是否命中技能，命中就先读对应技能再操作。
- 不确定某个工具的参数、返回值或限制时，先看技能 `unrealmcp-usage`，再看 `Plugins/UnrealMCP/Python/TOOL_INDEX.md` 和工具自身的 docstring，不要凭记忆传参。

## 技能索引

| 场景 | 技能 |
| --- | --- |
| 调用任何 MCP 工具前：参数与返回约定、PIE 写边界、超时恢复、批量与分页 | `unrealmcp-usage` |
| 删除资产 | `unrealmcp-delete-asset` |
| 重命名或移动资产 | `unrealmcp-rename-asset` |
| 把引用从旧资产改到新资产 | `unrealmcp-repoint-references` |
| 清除失效引用与残留 import（`Failed to load`、`LogLinker` 日志） | `unrealmcp-clean-stale-import` |
| 导入 FBX、图片、音频等外部文件 | `unrealmcp-asset-import` |
| 关卡与 Actor 编辑、关卡增删改、保存 | `unrealmcp-level-edit` |
| 关卡视口截图 | `unrealmcp-level-screenshot` |
| PIE 里的 UI 与指针交互 | `unrealmcp-pie-ui-interaction` |
| 性能采集与分析 | `unrealmcp-perf-profile` |
| 只读追踪蓝图或玩法的实现链路 | `unrealmcp-code-trace` |

## 编辑器与 MCP

- 编辑器是否在运行、是否响应，只以 `editor_status`、`editor_ping`、`editor_wait_ready` 的结果为准，不用进程名或固定 `sleep` 猜测。
- 编辑器没有运行时，请用户自行启动，不要自行用命令行拉起。
- 关闭编辑器优先用 `editor_quit`。默认不丢弃未保存改动；`discard_dirty=true` 仅限用户明确要求放弃改动，或清理本轮自建的一次性临时资产。
- 禁止用 `taskkill`、`Stop-Process` 等方式强杀编辑器。进程没有退出时，向用户报告并等待指示。
- 工具调用超时不代表编辑器没有执行。写操作超时后，先用 `editor_get_request_result` 按请求 id 取回结果，确认没有执行再决定是否重发，禁止直接重发。
- 通过 MCP 之外的方式（用户手动退出等）关闭编辑器时，先看日志结尾是否有正常退出记录，再确认进程消失后才考虑重启；不要并发启动第二个实例。

## 资产读取

读取 `Content` 下 UE 资产的内部信息（引用关系、蓝图父类、Widget 树、属性与图节点等），必须通过 MCP 工具查询，禁止直接读取或扫描 `.uasset`、`.umap` 等二进制文件。

- Asset Registry 的引用与依赖记录会滞后更新，并保留历史残留 import。它只能用来发现候选引用方，不能作为"引用已改好"或"失效引用已清理"的验收依据（见 [引用类改动的验收](#引用类改动的验收)）。
- 日志里 `[AssetLog]` 标出的资产不一定是引用的持有者。先用 `asset_get_reference_report(direction=dependencies)` 初筛，再读引用方资产自身的属性确认，确认后才改资产。该报告走 Asset Registry，只作初筛；`direction=dependencies` 时返回行仍在 `referencers` 字段里，要结合 `direction` 与 `classification` 解读。

## 资产修改

- `Content` 下的 `.uasset`、`.umap` 必须通过 Unreal 编辑器（也就是 MCP 工具）修改，禁止直接改磁盘文件。纯文本类内容（如配置表导出的 JSON、脚本源码）按你们工程的流程处理。
- 资产写操作必须串行：并行 `asset_duplicate` 已实测触发渲染线程断言；`asset_delete`、`asset_set_properties` 等写操作同样不要并行，避免游戏线程无响应。
- 先用 `*_get_info` 读取现状再写。只改必要字段；先 `save=false` 验证，再显式保存。
- 不要修改他人的共享资产来做试验。会写共享对象的操作（例如往共享 Skeleton 里加内容的动画工具）只能改用只读检查或临时副本。
- 批量或高风险操作（批量删除、批量重存、全量扫描）前先小范围试跑，观察编辑器状态。

## 临时测试资产

- 临时创建或修改 UE 资产，只在当前用户自己的目录进行：`Content/Developers/<用户名>`（编辑器路径 `/Game/Developers/<用户名>`）。禁止放到正式内容目录，也不要使用他人的 Developer 目录。
- 禁止让正式内容目录中的资产引用或使用 `/Game/Developers` 下的任何内容。生产资产已经引用时，把目标复制到生产目录后改引用（见 `unrealmcp-repoint-references`），不要修改或删除他人的 Developer 原件。
- 删除或修改 `/Game/Developers/<他人>` 下的资产，须先获得该用户确认。目标被他人独占签出时只能等待释放，禁止绕过。
- 关卡写测试必须先建临时关卡，结束后切回原关卡再删除；禁止在生产关卡或共享资产上执行写测试。
- 已知会卡死编辑器的路径不要写进自动化：序列打开后立即删除、对刚编译的 AnimBlueprint 使用 `force` 删除。
- 测试结束后清理临时资产，并用 `asset_list_dirty` 与测试前的基线比对，确认没有新增 dirty 包。

## 资产删除

删除资产一律按技能 `unrealmcp-delete-asset` 执行（预检、错误码、内存引用判定与批量风险都在该技能里）。核心规则：

- 先用 `asset_get_delete_plan` 预检，再普通删除；`AssetOpen`、`PackageDirty`、`ForceUnsafe` 都是停止信号，不得绕过；禁止未预检就 `force`。
- 目录型 PrimaryAssetLabel 覆盖的资产，普通删除必然 `DeleteFailed`。使用 `force=true` 前必须获得用户明确授权，且仅限引用方只剩该标签或同批已删除资产、`open_editors` 与 `memory_referencers` 为空；禁止通过关闭标签或修改标签资产来绕过。
- 禁止对刚编译或改过状态的 AnimBlueprint、`memory_referencers` 非空的资产使用 `force=true`（会卡死游戏线程）；重启编辑器后普通删除。
- 禁止对 `NiagaraSystem`、`NiagaraEmitter`、`NiagaraScript` 使用 `force=true`：会卡在 `Force Deleting` 让游戏线程长期无响应。普通删除反复 `DeleteFailed` 时保留资产，不要改试 `force`。
- `TransBuffer` 等 Transient 引用只能重启编辑器后普通删除，不要反复 `force`。
- 重启编辑器后 Asset Registry 需要重新加载。加载期间删除与预检会返回 `RegistryLoading` 或误报 `AssetNotFound`，要等加载完成再操作，不能据此判定资产不存在。
- 一次删除多个 Widget Blueprint 或测试资产，可能在删除后的 GC 阶段导致编辑器退出：逐个删除并观察进程与文件状态。
- 连续逐个删除数百个资产时，删除与自动保存交错可能触发 `Illegal call to StaticFindObject() while serializing object data` 崩溃：分批执行，重启编辑器后接着上次进度续跑，不要改回批量删除。

## 源码管理

以下规则适用于使用源码管理（如 Perforce）的工程。UnrealMCP 的 `sourcecontrol_*` 工具围绕 Perforce 设计，其它提供者下功能会受限。

- 修改只读资产前先签出；签出失败就停止，禁止直接改文件只读属性。
- 编辑器运行时会持有已加载 `.uasset` / `.umap` 的文件句柄，对其执行还原或删除会报"另一个程序正在使用此文件"。需要撤销签出或清理内容文件时，先用 `editor_quit` 关闭编辑器，处理完再启动。
- 写请求失败后，不应遗留新的签出或 dirty 包；用 `asset_list_dirty` 与失败前的包集合比对，而不是只比数量。
- 没有真实修改的资产，收尾时撤销空签出（编辑器运行时用 `sourcecontrol_revert(unchanged_only=true)`）。
- 提交、创建变更列表等动作只在用户明确要求时执行。

## 引用类改动的验收

- 引用迁移、失效引用清理一类改动，验收必须读**资产自身的属性**，或重载后确认日志里不再出现 `LogLinker` / `Failed to load`；Asset Registry 报告只能初筛。
- 参数已经改好但依赖仍显示旧路径时，对资产执行 `asset_resave` 再 `asset_reload`，清除残留 import，详见 `unrealmcp-clean-stale-import`。
- 软引用（`blocking=false`）要在报告中单独说明。
- 修改蓝图中某个值的有效性（例如把无效引用兜底成有效对象）后，沿 exec 链检查依赖"该值为空则跳过"的下游节点，补 `Is Valid` 或分支保护，避免把空引用暴露到新的执行路径。追踪方法见 `unrealmcp-code-trace`。

## 完成前检查

- 改动仅涉及目标范围，没有误改共享资产或他人的 Developer 内容。
- 以操作前的 `asset_list_dirty` 为基线：收尾没有新增 dirty 包；蓝图编译或写操作会签出并标脏资产，对没有真实修改的资产要撤销。
- 批量重存、保存后：每个被签出的资产都要有实际内容差异，不要留下空签出。
- 资产告警修复要闭环验证：对相关包执行 `asset_reload` 后按时间戳比对日志，确认目标 warning 不再新增。日志刷新有延迟，不要只看总数。
- 涉及 PIE、切图或 GC 的操作，顺序与 PIE 停摆判据见 `unrealmcp-usage`「PIE 会话健康与切图顺序」与 `unrealmcp-level-edit`。
- 说明修改内容与验证结果；未执行或未通过的验证要明确写出。
