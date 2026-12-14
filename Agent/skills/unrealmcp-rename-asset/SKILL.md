---
name: unrealmcp-rename-asset
description: Renames or moves an existing Content asset via unrealmcp asset_move (new_name or destination), with redirector fixup, referencer verification and source-control checkout handling. Use when asked to rename, renumber or relocate a /Game asset (重命名 / 移动资产). Do not use for creating or editing assets.
---

# Content 资产重命名/移动

通过 UnrealMCP（编辑器操作）重命名或移动 /Game 内容资产，修复 redirector 并核对源码管理状态。全程不改 C++/脚本源码、不编译（除非检索发现字符串引用需同步）。

## 机制速查

- `asset_move` 用 `new_name`（同目录改名，只传资产名）或 `destination`（跨目录，完整资产路径）二选一，共用同一套重定位流程：走 AssetTools 的重命名，使用源码管理时自动签出资产与引用方；旧路径上无法更新引用方时会留下 redirector，结果的 `redirector` 字段为空表示没有留下。`timeout` 参数覆盖引用方的加载与保存。
- redirector 只保证旧路径可解析；必须 `asset_fixup_redirectors` 重写磁盘引用者并删除 redirector，否则残留永久 redirector。
- 源码管理侧：编辑器改名在版本库里的表现取决于提供者（可能是 delete + add，也可能保留历史）；这是编辑器标准行为，不要手工用源码管理命令行 move 干预。
- 引用者修复范围：直接引用者（硬引用如摆了实例的 `.umap`；软引用如 DataTable 里的类路径、PrimaryAssetLabel）被 fixup 检出重存；间接引用者（经别的资产间接引用该资产）路径不变、不受影响。
- 字符串引用不会被 fixup 更新：脚本、C++、Config、外部数据表里以字符串路径引用资产的地方都不会改——改名前必须检索排查，命中需手工同步改名。
- 同名资产陷阱：不同目录可存在同名资产，所有 MCP 操作一律用完整对象路径。

## 步骤

前提：编辑器运行且 UnrealMCP 可用（`editor_ping` 成功）；未运行时由用户启动编辑器。

1. **前置检查**：
   - `asset_search` 确认新名未被占用（已占用时工具返回 `DestinationExists`）。
   - `asset_get_reference_report`（direction=referencers, max_depth=2）记录直接引用者与分类，作为改名后核对基线。
   - `project_scan_references path=<旧路径>` 扫工程文件（Config、Source、Content 下的 json/csv，装有 openpyxl 时含 xlsx）中的字符串引用；命中先规划手工同步。工程另有外部数据或脚本引用 `/Game` 路径而默认 glob 没覆盖时，用 `include_globs` 扩展或自行检索。
   - 先记录 `asset_list_dirty` 基线。
2. **改名**：`asset_move` path=完整对象路径、new_name=新名（记录返回的 redirector）；`CheckoutFailed` 等错误即停。批量改名逐个执行，最后统一 fixup。
3. **修复 redirector**：`asset_fixup_redirectors` path=资产所在目录、recursive=true。默认 `dry_run=true` **只预览**：先核对 `found`/`packages_modified`，再显式 `dry_run=false` 真正执行；执行后核对 `deleted`/`remaining`/`saved`/`dirty`，`remaining` 非空读编辑器 Message Log（`messagelog_list`）排查。
4. **确认无遗留**：`asset_save_dirty` 预期 `saved=[]`、`failed=[]`。
5. **验证**：
   - `asset_search`：新名存在、旧名消失。
   - `asset_get_reference_report` 新路径：引用者与第 1 步基线一致。
   - 软引用回读：如 DataTable 行里的类路径，用 `datatable_get_row` 确认指向新路径。
   - 使用源码管理时，`sourcecontrol_get_opened` 的文件集应是「新增 + 删除 + 引用者 edit」，无语义无关文件混入。
6. **提交**：除非用户明确要求，不提交（`sourcecontrol_submit`）；redirector 未清零前不提交。

## 把 NeverCook 目录下的资产迁到生产目录

适用于资产被正式内容引用、但位于 `DirectoriesToNeverCook` 的测试子目录（打包后引用会断），且用户同意迁移：

1. 记录基线：`asset_get_reference_report path=<旧路径> direction=referencers max_depth=2`，并在引用方属性层面抽查（材质表达式 / Niagara 渲染器 / 蓝图属性）。
2. `asset_move` 到目标正式目录；返回的 `redirector` 非空是预期结果。
3. `asset_fixup_redirectors path=<旧目录> recursive=false`：先 `dry_run=true` 核对 `found`/`packages_modified`，再 `dry_run=false`；要求 `remaining` 为空。
4. 预期变更：旧目录外的引用方（含其它测试内容）会被 fixup 连带检出重存，属正常。
5. 验收：直接读引用方属性确认已指向新路径；Registry 的 referencers 可能滞后，不能单独作为验收依据。`asset_save_dirty` 后 `asset_list_dirty` 无新增。

不能迁移时（他人 `/Game/Developers`、`/Engine` 资产、需要保留原件）改用 `unrealmcp-repoint-references` 复制到正式目录后逐项改引用。

## 坑与要点

- 改名/fixup 会检出被连带重存的引用者（如 PrimaryAssetLabel、摆了实例的地图 `.umap`），属预期变更。
- 工作区里混入语义未变的重存：对比语义后用 `sourcecontrol_revert`（`unchanged_only=true` 只撤销空签出）还原，或询问用户。UE 资产的 revert 规则（编辑器运行时用 `sourcecontrol_revert`——它先自动关闭目标资产的编辑器并安全重载、返回 `closed_editors`；PIE 运行中会被拒绝；revert 后出现 `ReloadPackage failed to purge` / `REINST_` 告警时本会话内不要再开关其编辑器，必要时重启编辑器）见 `unrealmcp-delete-asset`『机制速查 · 源码管理』。
- `remaining` 非空不放过、不提交；redirector 未清零前不提交。
- 纯改名不会改动外部数据表中以别名/ID 引用资产的行；只有以路径字符串引用时才需同步。
- 临时文件放工程的 `Saved/<任务>/` 下，用后删。
- 只管已有资产的改名/移动；新建同类资产的变体按各自的创建流程（`asset_duplicate` 等）。
