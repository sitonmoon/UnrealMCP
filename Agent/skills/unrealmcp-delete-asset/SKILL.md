---
name: unrealmcp-delete-asset
description: Safely deletes /Game Content assets through unrealmcp asset_delete (per asset, normal delete first), with asset_get_delete_plan / asset_get_reference_report prechecks, a project_scan_references scan of non-asset sources, directory-type PrimaryAssetLabel handling, editor/transient memory-reference guards (AssetOpen / PackageDirty / ForceUnsafe), restart-then-delete for transient in-memory references, and source-control pending-delete verification. Use when asked to delete a Content asset, Blueprint or Widget (删除资产 / 删蓝图 / 删除 Widget). Do not use for folders, Levels, non-Content files, or rename and move (use unrealmcp-rename-asset).
---

# 删除 /Game 资产

## 适用范围与前置条件

- 目标是一个或多个 `/Game` 资产（蓝图、Widget、DataAsset 等），删除必须经 UnrealMCP 在编辑器内完成；禁止直接删磁盘上的 `.uasset` / `.umap`，也禁止用源码管理的命令行代替编辑器删除 Content 资产。
- 编辑器未运行时由用户自行启动编辑器；用 `editor_status` / `editor_ping` 确认可用后再继续。
- **无资产对象的空壳包**：文件存在但只有 Package 元数据（约 700B–1KB，`strings` 只剩包路径与 `Package/PackageLocalizationNamespace`），`asset_exists=false`、registry 记录 0、引用方 0、cooked 目录无产物；`asset_delete` 必然返回 `AssetNotFound`，不属本技能可处理范围。不要用 force 或改属性绕过，也不要自行用源码管理命令行删除：先向用户说明"编辑器无法识别该包、只能从版本库/磁盘侧删除"，由用户明确决策，处理后复核 `asset_list_dirty` 与磁盘。
- 不处理文件夹、Level、非 Content 文件；文件夹删除只在用户单独明确要求时用 `asset_delete_folder`。
- 重命名和移动用 `unrealmcp-rename-asset`，不要用本技能。
- 目标被正式内容引用、需要换到正式目录的资产时，用 `unrealmcp-repoint-references` 改引用，不要靠删除绕过。

## 硬规则（摘要）

- 优先普通删除（`force=false`）；`AssetOpen`、`PackageDirty`、`ForceUnsafe` 都是停止信号，不得绕过；禁止未预检就 `force=true`，也禁止未获用户明确授权就 force。
- 目录型 PrimaryAssetLabel（`bLabelAssetsInMyDirectory=true` 且递归）覆盖的资产，普通删除必然 `DeleteFailed`；预检的 `label_only`、`blocking=false` 不代表可普通删除。force 前必须获得用户明确授权，且仅限引用方只剩该标签或同批已删除资产、`open_editors` / `memory_referencers` 为空；禁止通过关闭标签或删除/修改标签资产绕过。
- 禁止对刚编译或改过状态的 AnimBlueprint、`memory_referencers` 非空的资产使用 `force=true`（会卡死游戏线程）；重启编辑器后普通删除。
- 禁止对 `NiagaraSystem` / `NiagaraEmitter` / `NiagaraScript` 使用 `force=true`；普通删除反复 `DeleteFailed` 时保留资产，不得改试 force。
- `TransBuffer` 等 Transient 引用只能重启编辑器后普通删除，不要反复 force。
- 重启后 Asset Registry 需重新加载：加载期间删除与预检会返回 `RegistryLoading` 或误报 `AssetNotFound`，必须等加载完成后再操作，禁止据此判定资产不存在或已删除。
- 一次删除多个 Widget Blueprint/测试资产可能在删除后的 GC 阶段导致编辑器退出：逐个删除并观察进程与文件状态。
- 连续逐个删除数百个资产时，删除与自动保存交错可能触发 `Illegal call to StaticFindObject() while serializing object data` 崩溃：重启编辑器后按 `delete_results.jsonl` 续跑，不要改回批量删除。
- `MaterialParameterCollection` 的 `/Engine/Transient.MaterialParameterCollectionInstance_*` 每次编辑器启动都会重建，重启后普通删除仍会 `DeleteFailed`；该类资产经用户明确授权可 force 一次，不得反复重试。

## 机制速查

### UnrealMCP 工具

- `asset_delete path=/Game/A/B timeout=<秒>`：删除单个资产，内部走非强制删除，并先签出文件（工程使用源码管理时）。新建/仅内存中的资产不需要签出，可直接删除。支持 `retries`（0-5，默认 0）和 `retry_delay`（0-5 秒，默认 1），在单次调用内重试 `DeleteFailed`；`max_retry_seconds`（默认 2，最大 10）限制总等待。`ignore_missing` 默认 false，传 true 时已不存在的路径返回 ok 且 `missing=true`。
- `asset_delete_many paths=[...] force=<bool> timeout=<秒>`：一次最多 10 个（move/rename/duplicate 的 20 不适用于删除）；同批互相引用的资产必须放在同一次调用里。`ignore_missing` 默认 false，显式传 true 时已不存在的路径才进 `missing` 并继续删除其余项。`retries`/`retry_delay`/`max_retry_seconds` 与 `asset_delete` 相同，只对 `DeleteFailed` 生效。删除不落盘，回显 `save_requested=false`/`saved=false`/`dirty=false`；`ok` 表示没有缺失项，`partial` 表示部分成功。**本技能的删除流程不使用该工具**：批量删除（包括非 Blueprint 的 Struct/DataTable/PhysicalMaterial）曾在删除后的 GC 阶段让编辑器退出，见『坑与要点』；此处仅记录接口契约。
- `force=true` 等价于 Content Browser 的 Force Delete，会跳过引用保护；但编辑器仍打开该资产时返回 `AssetOpen`，存在 `/Engine/Transient`、`REINST_*`、`TRASHCLASS_*` 等内存引用时返回 `ForceUnsafe`（`details.memory_referencers`），都不得硬闯。
- **刚编译/改过状态的 AnimBlueprint 禁止 force 删除（已确认会卡死）**：机制见下方『内存引用（Transient / 编译残留）』。
- 其它 Blueprint/WidgetBlueprint/Struct/Enum：先普通删除；`memory_referencers` 出现 Transient 预览引用时同样建议重启后普通删除，不要盲目 force。Widget Blueprint 常见被 `TransBuffer`（Undo 事务缓存）引用，同样只能重启后普通删除；批量删除的 GC 退出风险与逐个删除要求见下方『坑与要点』。
- `asset_get_delete_plan path=/Game/A/B`：删除预检，返回 `can_delete_without_force`、`blocking`、`non_blocking`，目录型 PrimaryAssetLabel 自动归为 `non_blocking`（`ignore_labels` 默认 true）。它只用 Asset Registry，不加载、不签出、不删除；`can_delete_without_force` 仅供参考，运行时仍可能 `DeleteFailed`。
- `asset_get_reference_report path=/Game/A/B`：需要 `hard` / `soft` / `label_only` / `redirector` / `editor_only` 分类明细时用它。
- `project_scan_references path=/Game/A/B`：在 Registry 之外扫描工程文件中的路径字符串（见『步骤 2』）。
- 需要批量编排（审计、逐资产删除）时，可直接用 `unrealmcp.transport.editor_client.EditorClient` 写脚本（方法名形如 `asset.delete`、`asset.get_delete_plan`），脚本放工程的 `Saved/` 下；本技能自带的 `scripts/` 就是这样实现的。

错误码处理：

| 错误码 | 含义与处理 |
| --- | --- |
| `DeleteFailed` | 有外部引用、目录型 PrimaryAssetLabel 软引用，或删除结果滞后。`error.details` 含 `referencer_count`、`truncated`、最多 10 条 `referencers`（`package_name` / `object_path` / `class` / `hard` / `classification` / `blocking`）、`open_editors`，以及最多 10 条 `memory_referencers`（`object_path` / `class` / `outer`）与 `memory_referencers_total`；先核对磁盘与源码管理状态（可能已删除），再按「判定」小节处理 |
| `AssetOpen` | 资产仍在编辑器中打开；先 `asset_close_editors`（或让用户关闭），不要用 force 硬闯 |
| `PackageDirty` | 打开中的包有未保存修改；先保存或让用户决定，不要 force |
| `EditorInPlay` | Play/Simulate 运行中；删除/批量删除/删除文件夹属于改包身份操作。按 `unrealmcp-level-edit` 停止 PIE 并等到非 active，再重试 |
| `LightingBuildInProgress` | 静态光照或编辑器构建进行中；等构建结束，不要重试或 force |
| `ForceUnsafe` | `force=true` 时仍有 Transient/`REINST_`/`TRASHCLASS_` 内存引用；重启编辑器后普通删除，禁止再次 force |
| `LevelInUse` | 目标是当前打开的关卡；请用户保存并关闭该关卡，禁止强杀编辑器 |
| `CheckoutFailed` | 源码管理未登录或文件被他人签出；停止并报告，不要重试 |
| `TooManyAssets` | 超过单次上限；拆批，但互引资产必须同批 |
| `RegistryLoading` / 误报 `AssetNotFound` | 编辑器刚启动，Asset Registry 仍在加载；等加载完成（实测约 1 分钟）再预检和删除 |

### 内存引用（Transient / 编译残留）

- `DeleteFailed` 的 `memory_referencers` 非空时，说明引用不在 Asset Registry：常见是 `/Engine/Transient.World_0` 里的预览 `AnimInstance`、`REINST_*` 重实例化类、`TRASHCLASS_*` 编译垃圾类。`GCObjectReferencer` 只是 GC 记账，已被过滤，不算编辑器引用。AnimBlueprint 最典型：编译留下的这些残留会引用该资产，普通删除 `DeleteFailed`，`force=true` 会卡死在 `Force Deleting`（游戏线程不再响应，只能重启）。
- 这类引用清不掉：需要关闭并重新启动编辑器（先 `editor_quit`，未保存改动由用户决定，之后由用户启动编辑器），再普通删除；**不要用 force**。
- 重启后 Asset Registry 仍在加载：此时预检/删除会返回 `RegistryLoading`（或 `AssetNotFound` 误报），必须等加载完成再操作；先用 `--precheck-only` 确认 `blocked=0 missing=0` 再正式删除。
- **Niagara 可能引擎级不可删**：删除流程加载系统时会在 `/Engine/Transient` 生成预览 emitter（`NE_*`），反向引用系统内部的 emitter/script；`OBJ GC` 清不掉，`asset_delete` 报 in-use `DeleteFailed`，`force=true` 会触发 `ForceDeleteObject failed ... package potentially corrupt` 的 ensure，重启后第一次删除又会重新生成。处置：保留该资产、改为修引用（见 `unrealmcp-repoint-references`），不要反复 force。引擎日志可能建议"关编辑器后从文件系统删除"：该做法绕过了编辑器内删除流程，不得自行执行；确有需要时向用户说明风险，由用户明确决策。
  - 实测补充：`referencers`、`memory_referencers`、`open_editors` 全空的 Niagara 也会连续 `DeleteFailed`；`force=true` 有两种结果——卡在 `Force Deleting` 让游戏线程不可恢复（只能经用户授权结束进程后重启），或返回 `ForceDeleteObject failed ... this package is now potentially corrupt` 后仍失败。两种都按「保留资产」处理，并核对源码管理中是否残留 `edit` 签出。
- **MaterialParameterCollection 的 Transient 实例**：`/Engine/Transient.MaterialParameterCollectionInstance_*` 由编辑器世界/预览场景在每次启动时重建，重启 + `GC` 后普通删除仍会 `DeleteFailed`；该类资产经用户明确授权可 `force=true` 一次（实测不卡死），失败即保留。
- 需要确认引用链时，用 `console_exec` 执行 `OBJ REFS NAME=<完整对象路径> external direct`，结果在 `LogReferenceChain` 日志里（用 `log_search` 查资产名）。`asset_get_delete_plan` 只定位到包级；包内具体引用者常是蓝图函数的局部变量默认值（如局部变量指向目标 DataTable），用 `blueprint_list_local_variables` 确认，`blueprint_set_local_variable` 传空 `default_value` 清除后重新预检。

### 引用查询（Asset Registry）

- `asset_get_reference_report(path=/Game/A/B, direction=referencers, kind=all, max_depth=1)`：返回直接引用方，每项含 `package_name`、`object_path`、`class`、`depth`、`hard`、`soft`、`game`；只查 Asset Registry，不加载资产。
- 引用方 `class=PrimaryAssetLabel` 时，用 `asset_get_properties(path=<引用方>)` 确认 `properties.bLabelAssetsInMyDirectory` 为 `true` 且规则递归；确认后才把该引用视为非阻塞误报。
- Registry 不索引 Niagara / emitter 级引用；目标是 VFX、Niagara、材质类资产时可能漏报，禁止自动 force，须向用户声明风险。
- `asset_get_folder_references` 适合快速看「目录外有哪些包在引用」，但单次上限 500 个资产，超出返回 `TooManyAssets`；大目录只能逐资产 `asset_get_delete_plan`，或先用 `asset_search` 拆子目录。
- 判定“未使用资产”时要按文件夹做闭包：从文件夹外的引用出发，`label_only` 不计；文件夹内引用方若也全部未使用，则整组都算未使用。`/Game/Developers` 下的引用不算正式使用，单独归为“仅 Developer 引用”，删除前与用户确认是连带删除引用方还是接受残留软路径。
- Registry 的引用记录会滞后，并保留历史残留 import：只能用于发现候选引用方，不能作为"引用已清理"的验收依据；验收读资产自身属性，或重载后确认日志不再出现 `LogLinker` / `Failed to load`。

### 目录型 PrimaryAssetLabel

- PrimaryAssetLabel 配置 `bLabelAssetsInMyDirectory=true` 且规则递归时，会把目录下所有资产写成软引用；非强制删除这些资产必然 `DeleteFailed`。
- 这类引用在 Registry 中表现为 `class=PrimaryAssetLabel` 的软引用，用 `asset_get_properties` 确认后属于非阻塞误报；不要为了绕过删除保护去修改标签资产。
- 实测：`asset_get_delete_plan(ignore_labels=true)` 返回 `can_delete_without_force=true` 的资产，`asset_delete(force=false)` 仍会因该标签返回 `DeleteFailed`；`label_only`、`blocking=false` 只说明不是真实外部引用，不代表普通删除可行。此时按『步骤 4』的受限 force 重试：先预检，仅当引用方只剩该标签或同批已删除资产、`open_editors` 与 `memory_referencers` 为空且 `details.truncated=false`、并获得用户明确授权时 `force=true` 重试一次；出现其它引用或截断即停止。
- 先用 `asset_search(class_name="PrimaryAssetLabel")` 找出工程里的目录型标签及其覆盖范围，删除这些目录下的资产一律按受限 force 路径处理（Niagara、AnimBlueprint 见各自限制）。

### 源码管理

以下仅在工程使用源码管理（如 Perforce）时适用；用 `sourcecontrol_get_provider` 确认。

- 删除由 MCP 自动签出，产生 pending delete；除非用户要求，不提交（`sourcecontrol_submit` 仅在用户明确要求时使用）。
- `sourcecontrol_revert` 不回滚「标记删除」；回滚 pending delete 只能在源码管理客户端中完成，并且先 `editor_quit` 关闭编辑器（运行中持有文件句柄）。
- UE 资产（.uasset/.umap）撤销残留签出（如 force 失败后残留的 `edit` 签出）：编辑器运行时用 `sourcecontrol_revert`——它先自动关闭目标资产的编辑器（丢弃未保存改动）再执行并安全重载，返回 `closed_editors`；只撤销空签出传 `unchanged_only=true`。PIE/SIE 运行中会被拒绝（`EditorInPlay`），先停 PIE。revert 后日志出现 `ReloadPackage failed to purge` / `REINST_` 告警时，受影响资产本会话内不要再开关其编辑器，必要时重启编辑器。
- 批量删除已不使用（见『坑与要点』）；删除失败同样可能把目标包留在 `edit` 签出或脏包状态，重启或退出编辑器前按脏包处理。`editor_quit(discard_dirty=true)` 只能由用户明确确认后调用，不要自行丢弃。
- 删除前用 `sourcecontrol_get_status` 查是否被他人独占签出：被他人 exclusive 签出会返回 `CheckoutFailed`，属暂时状态，记录后在锁释放时重试普通删除，不要 force。
- 失败的删除可能残留 `edit`（而非 `delete`）签出：收尾用 `sourcecontrol_get_opened` 列出，把非 delete 项用 `sourcecontrol_revert` 还原；该工具接受 `/Game` 路径、工程内绝对路径或相对工程目录的路径。

## 步骤

1. **确认目标**
   - 规范化路径；被工程忽略规则（如源码管理的 ignore 文件）命中的目标不读、不改、不删。
   - 若使用源码管理，用 `sourcecontrol_get_status` 确认已入库；若已有 `action`（已被签出或删除），先向用户确认，不要重复处理。
   - 列出删除集合，标出互相引用的资产；互引资产必须同批。
   - 删"未使用资产"时集合要**闭合**：某个未使用资产的所有引用方也必然未使用，必须一并纳入删除集，否则逐个 `DeleteFailed`。闭合后外部引用只应剩目录型 `PrimaryAssetLabel` 和用户明确要求保留的资产；出现其它外部引用方即停止并重新确认范围。
   - 先记录 `asset_list_dirty` 基线包集合。删除失败会让目标包变脏；只有基线里没有的脏包才可认定为本轮产生，重启或 `editor_quit(discard_dirty=true)` 时据此判断丢弃范围（仍须用户确认）。

2. **预检引用**
   - **Registry 预检**：对每个目标调用 `asset_get_delete_plan path=<pkg>`。
     - `can_delete_without_force=true` → 可进入删除；
     - `blocking` 非空 → 逐项处理，只有确认是目录型 PrimaryAssetLabel 才忽略；
     - 需要 `hard/soft/label_only/redirector/editor_only` 明细时用 `asset_get_reference_report`；确认标签资产时读 `asset_get_properties`。
   - **非资产来源扫描**：`project_scan_references path=/Game/A/B [limit=200]`（`max_matches` 为 legacy 别名，与 `limit` 双传报 `AmbiguousLimit`），默认扫描工程的 Config（`*.ini`）、Source（`*.h` / `*.cpp` / `*.cs`）与 Content 下的 `*.json` / `*.csv`；`include_globs` 可替换默认 glob 列表，装有 openpyxl 时也会扫 `*.xlsx`。命中任一 `matches` 即按 `external` 处理（xlsx 命中带 `sheet` / `cell`）。
   - 如工程有外部（非 UE 资产）数据或脚本引用 `/Game` 路径（配置表、脚本源码、编译产物、策划表格等），而默认 glob 没覆盖到，请用 `include_globs` 扩展，或自行检索这些来源；这些引用 Registry 不记录，删除前必须补查。
   - Developer 内容中的引用同样算外部引用。

3. **判定**

   | 预检结果 | 处理 |
   | --- | --- |
   | `asset_get_delete_plan` 有 `blocking`，或 `project_scan_references` 命中 | 停止，报告引用方，不删除 |
   | 仅 `intra-set` / 目录型 PrimaryAssetLabel | 先同批普通删除，标签误报可忽略；普通删除 `DeleteFailed` 后的受限 force 须先预检并获得用户明确授权（『步骤 4』），不因此直接改用 force |
   | `AssetNotFound` 或扫描报错 | 停止（先排除 `RegistryLoading` / 编辑器刚启动的误报） |

4. **删除**
   - 先以 `force=false` 逐个调用（每个资产一次 `asset_delete`）；禁止用 `asset_delete_many` 替代，理由见『坑与要点』。即使 `can_delete_without_force=true`，运行时仍可能返回 `AssetOpen` / `PackageDirty` / `ForceUnsafe`，按错误表处理。
   - 按硬引用链倒序删除：先删引用方，再删被引用方。soft 引用不阻塞，但会出现在 `DeleteFailed` 的 `referencers` 明细里，判定时不要当成外部阻塞。
   - 蓝图与非蓝图资产一律逐资产删除，不使用 `asset_delete_many`。
   - 单个 Niagara 删除约 25s；目标上百时按「引用方先删」多轮收敛，不要按清单顺序逐个硬删（每轮把仍有阻塞的项留到下一轮）。
   - `DeleteFailed` 先核对磁盘和源码管理状态：可能已实际删除（随后查询返回 `AssetNotFound`）。确认仍在后，先用 `retries=4`、`retry_delay=1`（共 5 次）等待滞后；仍失败且 `details` 无 `open_editors`、无 `memory_referencers`，且 `referencers` 只有目录型 `PrimaryAssetLabel`（`classification=label_only`、`blocking=false`）时，须先预检并向用户说明，获得用户明确授权后才可同路径 `force=true` 重试一次；存在其它引用方时停止并报告。AnimBlueprint 的 force 额外受限：`memory_referencers` 非空或本次会话编译/改过状态时禁止 force（重启编辑器后普通删除）；两者都不成立且用户已明确授权时，才可先普通删除取 details 确认安全后再 force 一次。
   - 删除调用超时（`Timeout`/`EditorUnavailable`）时可能已经删除：先用 `details.request_id` 调 `editor_get_request_result`，再核对磁盘与源码管理状态，不要换新请求直接重删。
   - force 判定要**按资产类过滤**：`DeleteFailed` 且引用方都在删除集内时，`NiagaraSystem` / `NiagaraEmitter` / `NiagaraScript` 一律 defer 到下一轮普通删除，不得 force（见『内存引用』）。
   - 中断续跑：`delete_results.jsonl` 中 `fatal` / `timeout_unresolved` 的记录不会被自动跳过，必须先把该包从 `delete_manifest.json` 移除，再重新预检后续跑。
   - 日志出现 `ForceDeleteObject failed`、`BlueprintActionDatabase` ensure 或 `DEADCLASS` 时：立即停止 force，残留的 `edit` 签出用 `sourcecontrol_revert` 还原（.uasset 会自动先关闭其编辑器），重启编辑器后逐个重试；仍失败则保留资产并报告，禁止反复 force。
   - 其它错误码按上表处理，不盲目重试。
   - 核对返回的 `deleted` 列表与 `count` 是否覆盖全部目标；缺失项不得宣称已删除。

5. **后置检查**
   - 确认对应 `.uasset` / `.umap` 已从磁盘消失；返回 `DeleteFailed` 的项也要复核，可能已删除。
   - 若使用源码管理：`sourcecontrol_get_opened` 应显示每项为 delete（pending delete）；不提交，并告知用户回滚方式（在源码管理客户端 revert，须先关闭编辑器；恢复文件后编辑器可能需要重新扫描资产）。
   - `asset_list_dirty` 与基线相比无新增脏包。

## 辅助脚本

`scripts/` 下两个脚本经 `unrealmcp.transport.editor_client.EditorClient` 直连编辑器（Python 源路径按 `UNREALMCP_PYTHON_SRC`、当前目录向上找 `Plugins/UnrealMCP/Python/src`、脚本自身位置向上查找的顺序解析）：

- `analyze_unused_assets.py --path /Game/Folder [--out <目录>] [--refresh]`：只读审计，输出 `<slug>_usage.csv` 与 `<slug>_report.json`，状态为 `used` / `developer_reference_only` / `developer_chain_only` / `unused`。输出目录默认 `<工程>/Saved/AssetAudit`。
- `delete_assets_from_manifest.py --from-csv <usage.csv> | --manifest <json> [--extra-package /Game/...] [--label-package <标签包路径>] [--content-root <Content 目录>] [--out <目录>] [--precheck-only | --build-only]`：先预检（PIE 状态、脏包基线、`asset_get_delete_plan`），再逐资产删除；仅当引用方只剩目录型标签（`--label-package` 可追加，用于忽略指定标签包）或同批删除集合、且无 `open_editors` / `memory_referencers` / 截断时才受限 force，结果逐条追加到 `delete_results.jsonl`，可中断续跑。`--content-root` 默认从找到的 `.uproject` 所在目录推断 `Content`，找不到 `.uproject` 时必须显式传入。正式删除前先 `--precheck-only`，并确认已获得用户对受限 force 的明确授权。
- 脚本默认按 `unused` / `developer_reference_only` / `developer_chain_only` 三类生成删除清单；`developer_*` 两类删除前须与用户确认（见『引用查询』）。
- 脚本只用 Asset Registry 判定使用情况，不扫描非资产来源：`unused` 只是候选，仍须对结果逐个做『步骤 2』的 `project_scan_references` 或自行检索。

## 验证

- 脚本最后一行 `DELETE_DONE` / `PRECHECK_DONE` 与各资产结果、退出码一致。
- `asset_get_delete_plan` / `asset_get_reference_report` 的引用方分类与最终判定一致；被当作非阻塞的标签引用方已用 `asset_get_properties` 确认。
- 使用源码管理时，每个目标都是 pending delete，且没有其它文件被意外签出；`DeleteFailed` 的资产已用磁盘和源码管理复核真实状态。
- 磁盘上目标文件不存在，同目录其它资产未受影响。
- 若删除是为修复 Cook 失败，提醒用户重新打包验证；本技能不自动提交或打包。

## 坑与要点

- 目录型 PrimaryAssetLabel 覆盖的目录下，非强制删除必然 `DeleteFailed`，这不代表真的有人引用；不要因为“预检非阻塞”反复普通重试，也不要直接 force：按『步骤 4』走受限 force，先预检确认引用方只剩该标签或同批已删除资产、无 `open_editors` / `memory_referencers`、未截断，并获得用户明确授权后才 force 一次，否则停止并报告。
- 审计未使用资产时若没有过滤目录型 PrimaryAssetLabel 的软引用，整个目录会被判成“全部在用”（实测某 UI 目录首扫 273/273）；看到 100% used 先怀疑标签是否被计入。
- 逐资产删除在启用源码管理的环境实测：被标签覆盖的 UI 资产（受限 force 路径）约 21–22 秒/个，Niagara 约 25 秒/个，上千个资产以小时计；目标上百时脚本必须把每项结果追加到 JSONL 并支持跳过已完成项，超时或重启后可续跑。看编辑器日志中 `asset.delete` 的推进判断是否卡住，不要因为慢改回批量删除。
- force 会跳过所有引用保护：只有预检通过、`details` 没有 `open_editors` / `memory_referencers`、且已获用户明确授权时才允许 force（`label_only` 引用属误报，不算阻塞）；`BLOCKED`、AnimBlueprint、Transient 引用存在时禁止 force。
- 互引资产（A↔B，如 AnimBlueprint↔角色蓝图、SkeletalMesh↔PhysicsAsset）逐个删除会彼此阻塞：两者普通删除都会 `DeleteFailed`。用 `delete_assets_from_manifest.py` 时必须把它们放进同一个 manifest，脚本的 allowed 集合才允许受限 force 收敛；分成两次跑会互相判 blocked。不要为此改用 `asset_delete_many`。
- 非资产来源（Config/ini、外部数据表、脚本源码及其编译产物等）都可以按路径字符串引用资产，但 Registry 不记录；删除前必须补查。编译产物与源码同时命中是正常的；只有产物命中而源码无命中时，说明存在手写或残留产物，需要人工确认。
- xlsx 的短名匹配是保守判定，命中即按外部引用处理，不因命中形式不够精确而放行；用 `data_only=True` 读取缓存值，公式没有保存计算结果时可能漏报，必要时让作者在 Excel 中重算保存。
- 蓝图 force 删除可能让 BlueprintActionDatabase 残留指向已删类的 Spawner，触发 ensure 并让编辑器退出；重启后逐个删除通常可成功。
- **批量删除致编辑器 GC 退出（实测，本条为事故权威记录）**：`asset_delete_many` 批量删除（包括非 Blueprint 的 Struct/DataTable/PhysicalMaterial）会在删除后的 GC 阶段让编辑器退出。清理测试资产一律逐资产 `asset_delete`；使用源码管理时每个删除都要查状态/比对，几十个资产可能十几分钟，不要因为慢改回批量删除。
- `DeleteFailed` 可能滞后：同批部分资产已删除却仍被报告失败，随后查询返回 `AssetNotFound`；以磁盘与源码管理状态为准。
- 连续大量删除时，删除与自动保存（SavePackage）交错可能触发 `Illegal call to StaticFindObject() while serializing object data` 崩溃；重启编辑器后按 JSONL 续跑即可。4.27 的 autosave 开关未暴露给 Python，无法在会话内关闭，不要为此改 `Saved/Config` 以外的配置。
- Developer 内容引用正式资产也算外部引用，不能因为路径在 `/Game/Developers` 就忽略；反过来，正式内容不得引用 `/Game/Developers`。
- 预检是底线而非保证：Registry 对 VFX 类引用可能漏报，删除后仍可能暴露其它问题，必要时重新 Cook 验证。
- 不要通过关闭 `bLabelAssetsInMyDirectory` 或改标签资产来让删除通过。
- 中文资产名按 `/Game` 原样传递，不改写、不转义。
- 在 Git Bash（MSYS）里，形如 `/Game/...` 的命令行参数会被改写成本地路径前缀；脚本里直接用 Python 调用不受影响，在 shell 里传这类参数时加 `MSYS_NO_PATHCONV=1` 前缀，不要手工转换成 `Content/...`。

### PIE 与 GC 安全

- PIE/Simulate 运行中删除会被 handler 以 `EditorInPlay` 拒绝；`pie_get_status` 只用于确认“何时可以删”（teardown/GC 顺序），不是每次删除的前置调用。
- teardown/GC 期间禁止删除（可能触发 `StaticFindObject() while collecting garbage`）；刚切回/关闭的地图资产至少等数秒并确认编辑器仍在响应，完整等待与切图顺序见 `unrealmcp-level-edit`。
- 删除过程中编辑器退出或出现 `ForceDeleteObject failed` 时，重启后重新做预检，不要沿用上次的判定与签出状态。

## 禁止事项

- 禁止 `rm`、资源管理器删除或直接改磁盘文件代替编辑器删除。
- 禁止用源码管理命令行（如 Perforce 的 delete 命令）代替编辑器删除 Content 资产。
- 未经用户明确要求禁止提交。
- 禁止未做预检或未获用户明确授权就 `force=true`。
- 禁止对刚编译的 AnimBlueprint 或 `memory_referencers` 非空的资产使用 `force=true`；重启编辑器后普通删除。
- 禁止对 Niagara 系列资产使用 `force=true`。
- 禁止用 `asset_delete_folder` 代替逐个资产确认。
