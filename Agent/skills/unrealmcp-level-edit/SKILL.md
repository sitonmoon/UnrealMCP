---
name: unrealmcp-level-edit
description: Safely edits levels and actors through UnrealMCP level tools - spawning, transforms, properties, components, selection, folders, streaming, saving, map list/duplicate/move, batch spawn/set/copy, and level audit/references - with temp-map-only write tests, actor rename identity, transaction batch semantics, level_save BuiltData checkout behavior and the editor-world streaming limitation. Use when asked to 改关卡 / 修改 actor / 摆放或删除场景对象 / 批量编辑关卡 / 盘点或复制地图 / set actor properties or transforms in the editor. Do not use for screenshots (unrealmcp-level-screenshot).
---

# 通过 MCP 修改关卡与 actor

适用：修改编辑器已打开世界中的 actor、组件、变换与属性。编辑只标脏，保存走 `level_save`。

## 安全规则

- 写测试只在 `/Game/Developers/<用户名>` 的临时图：先 `level_create`，结束后 `level_open` 切回原图并删除临时图。禁止在生产关卡或共享资产上做写测试。
- 本节是 PIE/GC 与临时图删除规则的唯一出处；其它技能引用本节。
- 切图（`level_open`/`level_create`）前确认 PIE 非 active；PIE/Simulate 运行中禁止切图。停止 PIE 后要等 `pie_get_status` 的 `active`、`playing`、`simulating`、`queued` **全部为 false** 再切图/删除资产：`active` 只看 `PlayWorld`，而 `EditorInPlay` 用的是 `IsPlaySessionInProgress`，只等 `active` 会在 teardown 窗口期触发 `EditorInPlay`。
- 切回原图后会触发 GC；删除临时图或资产前额外等待数秒，禁止在 teardown/GC 期间调用 `asset_delete`（会触发 `StaticFindObject() while collecting garbage`）。
- 当前世界有未保存关卡时，`level_open` / `level_create` 返回 `LevelDirty`；先 `level_save` 或传 `save_dirty=true`，不会弹出保存对话框。
- 编辑只标脏；`level_save` 才写 `.umap`，并在工程启用源码管理时签出。默认 `checkout_related=true` 会同时签出目标关卡与 persistent level 的脏 `_BuiltData.uasset`，并在返回里给出 `checked_out_packages`/`built_data_packages`；`checkout_related=false` 退回只签 `.umap`（引擎可能随后弹签出框）。不带 `level` 会保存所有脏关卡，可能连带重写共享 streaming 子关卡及其 `_BuiltData.uasset`；只存目标关卡时显式传 `level`。返回 `saved`（所有脏关卡都写入才为 true）、`saved_packages`、`saved_count`、`failed`/`failed_count`、`dirty`；单个关卡失败不影响其它关卡，按 `failed` 里的 package/code 处理。
- Play/Simulate 的写保护由 handler 自动施加（level 的 `RequireWorld(bWrite)`、asset 侧 `RejectEditorBusy`/`IsPlayActive`）：改包身份或重载内容的写返回 `EditorInPlay`，静态光照或编辑器构建期间返回 `LightingBuildInProgress`，两者不要混用。`pie_get_status` 用于切图、保存与清理的先后顺序，不是每次写操作的前置条件。通用 PIE 写清单见 `unrealmcp-usage`。
- `level_save` 超时（`Timeout`/`EditorUnavailable` 且可能已执行）不要换新 id 重发：用 `details.request_id` 调 `editor_get_request_result`，再用 `asset_list_dirty` 与再次 `level_save` 回显确认实际保存状态。
- Developer 临时图不参与源码管理的关联签出：`_BuiltData` 在 `/Game/Developers/` 下跳过 checkout/add，避免 `CheckoutFailed` 卡住保存；正式地图仍会签出关联包。
- 自动化写测试不要改当前图或重命名共享 actor；批量编辑测试用专门创建的 actor，结束时在 `finally` 切回原图再删临时资产。临时图逐资产 `asset_delete` 在启用源码管理时会查询状态，数分钟无输出不等于卡死，先看编辑器日志里 `asset.delete` 是否还在推进。
- 挂动态流送子关卡的地图在换图/重开时会把共享子关卡重新登记而置脏，`level_open(save_dirty=false)` 会间歇返回 `LevelDirty`；这是加载期脏、不是本次写坏，先 `level_save(level="")` 再重试 open 即可。

## actor 身份

- actor 由 `level` + 对象名唯一确定；名字在已加载关卡中唯一时可省略 `level`。
- `level_spawn_actor` 的 `label` 会成为对象名；`level_set_actor(label)` 只改 outliner label，不改对象名；`level_rename_actor(name, new_name)` 只改对象名，label 保持不变。改完后一律用返回的新 `name`。
- 对象名查询会回退到 label：`level_rename_actor` 后按旧对象名查询，若旧名恰好是当前 label 仍会命中，不要据此断定改名失败；以返回的 `previous_name` / `name` 为准。
- `level_search_actors` 按 `class_name` / `label` / `tag` 过滤，分页用 `offset` / `limit`，默认精简字段，需要更多字段传 `fields=["*"]`。
- 选择用 `level_select` 统一入口：`actors` / `folder` / `tag` / `clear=true` 只能给一个；空 `actors` + `clear=true` 仍表示清空。folder/tag 可用 `level` 限定。取景用 `level_focus_actors`；PIE 下 `world="pie"` 只接受一个 actor、不接受 `padding`，`restore=true` 忽略 actor 并恢复相机。
- `level_set_transforms`、`level_set_properties_many`、`level_destroy_actors` 是单事务批量操作：任一失败则全部不生效。

## 组件与属性

- 组件操作的 `component` 是组件对象名，如 `StaticMeshComponent0`；为空时多数工具使用根组件或首个匹配组件。
- `level_get_components` 查询一个 actor 的组件（`component_class`/`component_name` 过滤，`include_properties`/`include_transform` 读取属性与 relative/world 变换）；`level_set_component_transform` 写 scene 组件的相对变换（`world=true` 写世界位置/旋转），`component` 为空用 root，非 scene 返回 `ComponentNotScene`。
- 组件选择用 `level_select(components=[{name, level?, component}])`，读取用 `level_get_selection(include_components=true, component_offset/limit/fields)`；组件选择与 actor/folder/tag/clear 互斥。
- `level_remove_component` 只能删 instance 组件；native、构造脚本和默认根组件返回 `ComponentNotRemovable`。
- 属性值是 UE export text；结构体传 JSON 对象、数组传 JSON 数组，`null` 清空对象引用或容器；不可编辑返回 `PropertyNotEditable`。
- 结构体字段不能用属性搜索定位：`level_search_actors_by_property` 的字段解析只匹配顶层属性（`FindStructFieldForJsonKey` 是平的），`MyStruct.Field` 这类嵌套路径查不到；按 `class_name` 搜出 actor 后逐个 `level_get_actor(include_properties=true, property_fields=["myStruct"])` 读取。
- 写结构体优先整结构体一次写：`values={"MyStruct": {"Type": "EMyType_A", "Id": 30001}}`，内部键用 C++ 属性名；拆成 `MyStruct.Type` + `MyStruct.Id` 两条路径会触发两次 `PostEditChangeProperty`。
- `PostEditChangeProperty` 里的图内副作用（如蓝图按某个字段重建 ChildActor）不在批量事务的撤销范围：`level_set_properties_many` 失败或回读不一致时不要保存，用 `level_open(..., reload=true)` 丢弃内存状态并停止整轮。

## 地图资产与批量编辑

- `level_list` 只读盘点 `/Game` 下的 World；`include_open_state=false` 可跳过当前世界读取。`level_duplicate(include_streaming=true)` 会把源的直接 World 依赖复制到 `<destination>_Streaming` 并重指向，仅支持非 World Composition，且要求当前世界无脏关卡；嵌套 streaming 不递归复制，操作非原子。`level_duplicate`/`level_move` 要求源地图未被打开（`LevelInUse`），不会自动保存或提交源码管理；没有 `level_save_as`（会弹模态保存框）。`level_create(template=...)` 用 `NewMapFromTemplate` 复制模板的 actor 与关卡蓝图，失败会恢复原图。
- `level_spawn_actors` 逐项 spawn，单项失败不影响其它项；`level_set_actors` 是单事务原子批量（label/folder/hidden/tags）；`level_copy_actors` 先 duplicate 再 move，跨关卡复制，非原子，失败时尽力清理副本。
- 批量遍历多张地图时，`level_open` 返回的 `previous_map` 是「本次调用之前」的图；只保留第一次的值，才能恢复到任务开始时的原图。
- `level_get_summary` 给出各 loaded level 的 actor/组件计数、bounds、关卡蓝图、包大小与 class 直方图（`include_level_classes`/`include_package_size` 开启细项）；`level_get_references` 默认查当前图的依赖并标记缺失包（`/Script` 原生模块不算缺失，`missing_limit` 控制磁盘检查上限）。两者都有扫描上限，`total_exact=false` 时计数是下界。
- `level_build_hlod(all=true)` 同步执行完整 HLOD 构建，可能有隐藏流送关卡时返回 `LevelHidden`；`level_cancel_navigation`/`level_wait_build` 用于导航/光照构建的取消与等待。

## 分页与批量契约

- `level` 列表工具的 `limit=0` 表示该工具的硬上限，负 `offset`/`limit` 返回 `InvalidRequest`；`level_get_current` 支持 `levels_offset`/`levels_limit`、bookmarks 分页，以及 sockets/layers/landscape layers/splines 的 `fields` 投影。
- `level_get_actor_many` 使用 `actors` 数组逐项传 `name`/`level`/property/component 分页参数；传 `names` 返回 `InvalidRequest` 并建议 `actors`。`level_search_actors_by_property` 的 `limit=0` 也是硬上限（200），负值拒绝；`level_get_actor` 的 `component_limit` 0 表示最多 100、上限 500。
- `level_get_current` 的每个 level 行报告 `has_level_script` 和 `level_script` 路径，可直接交给 Blueprint 工具编辑关卡蓝图。

## 关卡与 streaming

- 非 World Composition 的编辑器世界不会卸载 streaming 关卡，`level_unload_streaming` 返回 `UnloadNotSupported`；要移除引用用 `level_remove_streaming`，要隐藏用 `level_set_level visible=false`，不要反复重试。
- Always loaded 且已驻留的关卡返回 `StreamingAlwaysLoaded`。
- `level_remove_streaming` 只删引用不删 `.umap`；World Composition 地图上会删除瓦片文件并保留 LOD 包。
- 加载/卸载瓦片或移除已加载 streaming 会清空编辑器 undo 缓冲。

## 收尾

- 检查 `asset_list_dirty`；需要保存时明确调用 `level_save`。
- 工程使用源码管理（如 Perforce）时，对比操作前后的 dirty 基线：未真实修改的资产不应留下签出，空签出用 `sourcecontrol_revert` 撤销；失败的写不应留下残留签出。
- 截图/取景用 `unrealmcp-level-screenshot`。
