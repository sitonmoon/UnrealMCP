---
name: unrealmcp-usage
description: Guides calling UnrealMCP (unrealmcp) tools - parameter and response contracts, PIE write boundaries, timeout/disconnect recovery with request ids, batch envelopes, identity fields, paging/projection, global-state rules and PIE session health. Use when deciding what to pass, judging success, retrying after a timeout, or performing any asset/level/perf operation.
---

# 调用 UnrealMCP 工具

本技能是**调用方契约**的唯一出处：传什么参数、如何判断成功、PIE 中哪些写会被拒、超时后能否重试、批量与身份字段怎么读。工具全集与逐工具说明见插件根的 `README.md` 与 `Python/TOOL_INDEX.md`（下文简称 README、TOOL_INDEX）。

## 核心原则

- 工具签名与 docstring 是权威；不要凭记忆传参。先查 `Python/TOOL_INDEX.md` 或工具 docstring。
- 工具层参数名与协议层不同：`class_name`（工具）vs `class`（协议/`EditorClient`）。直接用 MCP 工具时用工具层名。
- 成功 payload 通常**没有顶层 `ok`**：判成功用 `"error" not in result`。`*_many` 的 `ok` 表示“全部条目成功”，不是“请求已执行”。
- 写的默认习惯：只改必要字段；先用 `save=false` 验证，再显式保存；临时资产只放 `/Game/Developers/<user>`，正式内容不得引用 `/Game/Developers`。
- 编辑器未运行或 MCP 不可达时，先用 `editor_status` / `editor_ping` / `editor_wait_ready` 判断状态；编辑器未运行时请用户自行启动编辑器，不要用进程名或固定 sleep 猜测编辑器状态。需要关闭编辑器时用 `editor_quit` 优雅退出，禁止强杀进程。
- 读取 `.uasset` / `.umap` 的内部信息必须通过 MCP 工具，禁止直接读写这些二进制文件。

## 参数契约

- 未知参数由 `strict_params` 拒绝，返回 `UnknownParameter` + `details.suggestions` + `details.allowed`。旧名/别名只给建议，**不会静默接受**，也不要在客户端做兼容改写。
- 已改名的规范参数（旧名会得到建议）：
  - `template_asset`（Blueprint 组件模板）、`expression_asset`（Material 表达式）、`input_asset`（Niagara data interface）、`spawnable_asset`（Sequencer spawnable）
  - `copy_offset`（actor 复制位移）、`pivot_offset`（编辑器 pivot）
  - `collision_enabled`（碰撞模式，不是 bool）
- `fields` 投影：省略=该工具默认（列表通常精简、表格通常全量）；`["*"]`=全量；显式 `null` 或 `[]` 非法。未知字段返回 `UnknownParameter` 且带 `details.parameter`/`unknown`/`allowed`。大多数工具按返回行推导合法键，**空页不校验**；声明了固定行 schema 的工具（如 `level_list_folders`）空页也会拒绝未知字段。写回显永远全量、不分页、不投影。
- 分页：`offset`/`limit`；`count` 是本页条数，`total` 是全量，`truncated` 表示还有后续。`level_*` 列表工具的 `limit=0` 表示该工具的硬上限，负值返回 `InvalidRequest`；asset/pie 的 `limit=0` 含义仍按各自 docstring。
- 次级列表分页：`asset_search(include_folders=true)` 的 `folders` 用 `folder_offset`/`folder_limit`（`folder_limit=0` 全量，`folders_truncated` 反映截断）；`level_list_landscape_layers` 的 `offset`/`limit` 分页 layers（`layers_total` 全量）；`level_list_landscape_splines` 的 `offset`/`limit` 分页 control points（`points_total` 全量）。
- 扫描型：同时看 `max_seconds`/`max_assets`/`stopped_reason`/`total_exact`/`scanned_*`；`total_exact=false` 时 `total` 只是下界。
- 枚举/几何参数错误：`details.parameter`、`details.unknown`、`details.allowed`。范围/类型错误（`count must be from 1 to 5`）没有 `allowed`。
- 批量 item 与嵌套 spec 的错误带 `index`/`field`，定位到具体条目与字段；`UnknownParameter` 附 `allowed`/建议。
- 可选参数“未提供”与传 0 不同（实现按 presence 区分）；默认值以工具签名为准。
- 嵌套属性路径：`level_get_property` 的 `property_name` 与 `level_set_properties`/`level_set_properties_many` 的 `values` 键接受 `A.B`、`Items[0].Field`；数组元素用 `[index]`，只支持 struct/object 元素，map/set 不支持。失败返回 `PathSegmentNotFound`（`details.index`/`segment`/`candidates`，越界带 `array_count`）或 `ObjectNotFound`；`level_get_object` 的 `mode=property` 同样接受路径。
- 对象属性分页：`level_get_object` 的 `mode=properties` 支持 `property_fields`/`property_offset`/`property_limit`（`limit=0` 全量，max 5000；省略时按 `max_properties`），返回 `properties_count`/`properties_total`/`property_offset`/`property_limit`/`properties_truncated`。

### 通用资产反射与纹理

- `asset_get_properties` / `asset_set_properties` 的属性名是引擎属性名首字符小写：`sRGB`、`maxTextureSize`、`lODGroup`、`bDitherMipMapAlpha`，不是 snake_case。先读 `asset_get_properties` 的 `properties` 键；写错只得到 `PropertyNotFound` 与候选名。
- `asset_get_properties` 的属性键分页：`property_count` 是本页条数，`properties_total` 是总数，`truncated` 表示还有键；`fields` 过滤发生在分页之前。批量读/写用 `asset_get_properties_many` / `asset_set_properties_many`。
- 纹理统一用 `texture_get_info` / `texture_import` / `texture_reimport` / `texture_create` / `texture_set_source(s)`；`texture_import` 的 `kind` 只在目标不存在时需要。纹理设置走 `asset_set_properties`（键名见上）。
- 从图片生成 Texture2DArray：先 `texture_import` 两张同尺寸/同格式的 Texture2D，`texture_create(kind="texture2darray")` 建空数组（`texture_create` 也支持 `kind="texture2d"` + `size_x`/`size_y`），再 `texture_set_sources(textures=[...])`（返回 `slice_count`）。`texture_set_sources` 只接受已存在的 array：若工程使用源码管理，对未保存的新包签出会因文件不存在失败，所以建完要先把数组保存下来。
- `editor_cancel_request(request_id)` 只中断会轮询取消的长扫描（资产/actor 属性检索、Blueprint 节点扫描）；`requested=false` 表示该 id 已结束或未在运行，用 `editor_get_request_result` 取结果。被取消的扫描返回 `stopped_reason=cancelled`、`total_exact=false`。
- 未映射的资产类：`asset_get_info` 返回 `reader=""`、`reader_kind="generic"`、`reader_hint="asset_get_properties"`；此时直接用 `asset_get_properties` 读反射字段。`include_tags=true` 返回 `tags`、`tags_count`、`tags_truncated`（最多 256 个），不再需要单独的 tags 工具。
- `material_get_function_info` 的 `inputs` 每行含 `preview_value {x,y,z,w}` 与 `use_preview_value_as_default`，`inputs_total`/`inputs_truncated` 说明上限；`niagara_script_get_info` 返回 `usage`、`compile_status`、`version_*`、`provided_dependencies`，以及 `parameters`/`internal_parameters`/`attributes`（编译后 VM 数据）和 `rapid_iteration_parameters`（override 值）。
- Widget 蓝图编译用 `blueprint_compile(save=false, strict=true)`（失败返回 `CompileFailed` + `details.compile`）；删除 Widget 用 `asset_delete`（widget 专用编译/删除工具已退休）。

### 蓝图类型编辑与编译

- `blueprint_compile(save=false)` 仍可能签出并标脏资产；收尾用 `asset_list_dirty` 与编译前基线比对，并对未修改的 `.uasset` 撤销空签出：编辑器运行时用 `sourcecontrol_revert(unchanged_only=true)`；不要只凭 `save=false` 判断没有落盘。
- `blueprint_set_variable` / `blueprint_set_function` 的 `type` 可直接传枚举对象路径（如 `/Script/Engine.ECollisionChannel`）；容器用 `container="map"` + `value_type`。若工程使用源码管理，保存前确保对应 `.uasset` 可写（已签出）。
- 全量核对蓝图用逐资产 `blueprint_compile` 加 `blueprint_search_node_references` 分区补扫。
- GUID 前缀接受度不一致：`blueprint_get_node` / `blueprint_trace_flow` 接受 ≥8 位唯一前缀，但 `blueprint_connect_pins` / `blueprint_set_pin_default` 等写工具要**完整 GUID**（8 位前缀报 `NodeNotFound`，`details.candidates` 里有全量）；连线前从 add_node/find_nodes 结果取完整 GUID。
- 改图流程（实测可用）：`blueprint_add_node` / `blueprint_connect_pins` / `blueprint_set_pin_default` 全程 `compile=false, save=false` 累积改动，用 `blueprint_trace_flow` / `blueprint_get_node` 核对连线，最后 `blueprint_compile(save=true, strict=true)` 一次编译落盘；收尾按上条比对 dirty 基线。枚举比较节点（`K2Node_EnumEquality`）新建时 A/B 是 wildcard，先连上枚举返回值引脚再 `set_pin_default` 写枚举值名。
- 删除事件分发器用 `blueprint_remove_dispatcher`（删变量、签名图、调用/绑定节点）；`blueprint_remove_variable` 用于普通变量，对 mcdelegate 会顺带清理签名图但不应作为删除分发器的常规入口。只删变量会留下孤立签名图，每次编译报 `No delegate property found for <Name>`。
- C++ 类被删除后遗留的 CDO 陈旧子对象（日志报 `Unable to load ... because its class does not exist`）：`asset_resave` 不生效，需 `blueprint_compile(save=true)` 重建组件模板后再 `asset_reload`，以日志不再出现为验收。
- 修改蓝图中的值流会改变下游执行路径：把「无效值」兜底成有效对象后，原先被 `Is Valid` 跳过、依赖另一个空对象的节点会首次真正执行。改完按 exec 链逐节点核对空值保护（追踪方法见 `unrealmcp-code-trace`）。

## 返回契约

- 错误信封：`{ok:false,error:{code,message,details}}`。常见 details：`candidates`（名称候选，≤5；没有足够接近的名字时该键省略）、`requested`、`hint`、`allowed`、`expected`、`packages`、`referencers`。
- `expected` 描述参数形状：几何组件缺失是组件名数组（如 `location must be an object with x, y, z` → `details.parameter="location"`、`expected=["x","y","z"]`），标量类型错误是类型名（`x must be a number` → `expected="number"`）。`allowed` 仍只用于枚举允许值。
- 索引型 `*NotFound`（niagara module/renderer、level bookmark/point、anim segment/blend pose、sequencer section 等）带 `requested_index` + `<count>_count`（`module_count`/`renderer_count`/`slot_count`/`bookmark_count`/`point_count`/`segment_count`/`pose_count`/`section_count`）与最多 5 个有效索引；先看这些字段判断是索引写错还是对象不存在。`CommandNotFound`/`WorldNotFound`/`PlayerNotFound` 这类没有候选集合，不要等 `candidates`。
- 写回显：
  - `saved` 恒为 **bool**：是否全部写入成功。
  - 计数用 `saved_count`；包清单用 `saved_packages`（`level_save`、`asset_resave`、`asset_save_dirty`）。
  - `save_requested` 是请求意图；`dirty` 是当前包状态；`save=false` 时 `saved=false` 且 `dirty=true`。共享保存路径失败时顶层仍是 `SaveFailed`，真实原因在 `details.cause_code`（如 `CheckoutFailed`、`LevelNotOnDisk`）。
  - 不落盘的写（如 `asset_delete_many`，该工具的用法见『批量与扫描预算』）回显 `save_requested=false`/`saved=false`/`dirty=false`；`sourcecontrol_revert`/`checkout` 只回 `save_requested=false`/`saved=false`（没有 `dirty`）。
  - 失败的写不留下签出或脏包：属性/参数校验失败的请求（`PropertyNotFound`/`InvalidRequest`）不会签出文件；批量写全部条目无效时 `saved=false` 且 `dirty=false`。验收用失败前后 `asset_list_dirty` 的包集合相等，不要只比计数。
  - 写请求返回错误时，dispatcher 会回滚本次请求签出的只读文件并恢复原始脏状态（签出日志；已保存、包不再 dirty 的写入不回滚）。因此失败后 `sourcecontrol_get_opened` 与 `asset_list_dirty` 都不应新增条目。
- 输出与文件读取：console 类工具用 `max_output_chars` 限制 `output`/`log`/`result`（`output_chars`/`output_total_chars`/`*_truncated` 回报截断）；`.memreport` 等异步文件仍被引擎占用时返回 `FileBusy`，等对应 capture 的 `writing=false` 再重试，不要把 `FileBusy`/`FileUnavailable` 当永久错误。
- 身份字段按来源区分：
  - 已加载对象 `*_get_info`：`name`（对象名）+ `path`（完整对象路径，含 `.Asset`）。
  - Asset Registry 行：`asset_name` + `object_path` + `package_name`。
  - actor/component：`name`（对象名）+ `label`（编辑器标签）；PIE 行另有 `editor_name`。
  - 不要用 `filesystem_path` 推断 `/Game` 路径。
- `*_many` 行：`index`/`ok`/`input`/`result|error`；领域扩展允许（level 的 `function/return/outputs/skipped`、widget 的 `name/slot`）。缺失项进 `missing`，部分成功看 `partial`。
- 批量计数：整数 `failed_count` 是所有批量通用的取数键；`count == total`（输入条数），`skipped`/缺失不计入 `failed`。`failed` 保留两种历史形状（asset/sourcecontrol 为明细数组，level/widget/table 为整数），不要按形状判断成败。

## 写操作安全（PIE）

Play/Simulate 期间，**改包身份或重载内容**的操作返回 `EditorInPlay`：

- 删除/批量删除/删除文件夹、move/rename、duplicate/duplicate_many/duplicate_folder（会新建包）
- import/reimport（含 texture/audio/fbx 等所有导入）
- `asset_save`/`reload`/`resave`/`save_dirty`/`set_tags`
- `sourcecontrol_revert`、`sync`/`sync_directory`、`submit(save=true)`
- `level_open`/`level_create`/`level_save`

允许：同包就地写（material/texture/dataasset/table/widget 的 setter 可保存）、`sourcecontrol_submit(save=false)`。写资产时不得影响运行时：不得销毁 PIE/Game world 中的组件实例（如 Niagara），widget 写在 PIE 中跳过隐式编译并在结果里回报 `compile_skipped`，显式 `compile=true` 才重建生成类。

- `level_set_level` 写完 `visible` 会回读当前关卡状态；不生效时返回 `VisibilityFailed`，`details` 带 `requested`/`actual`，不要当成成功。
- `EditorInPlay`（PIE/SIE）≠ `LightingBuildInProgress`（光照/编辑器构建）；后者等构建结束。
- 只读调用在 PIE 中可安全使用（如 `validate(rebuild=false, save=false)`）。
- PIE teardown/GC 的等待与切图顺序见 `unrealmcp-level-edit`；删除策略见 `unrealmcp-delete-asset`。
- 写测试只在 `/Game/Developers/<user>` 的临时资产/临时图；不要在生产地图或共享资产上做写测试。

## 运行时世界路由（world）

`level_*` 的 actor/组件读写工具统一用 `world="editor"`（默认）或 `world="pie"` 指向运行时世界，不再有同名的 pie_get_actor/pie_set_transform/pie_capture 等工具（协议方法仍保留）。

- `pie_instance` 只在 `world="pie"` 时有效，取值来自 `pie_get_status().worlds[].pie_instance`；编辑器世界传它返回 `InvalidRequest`。
- PIE 写（`level_set_transform`/`level_set_properties`/`level_call_function`）只改运行时副本，不落盘、不建 undo；`level_set_properties` 在 pie 只接受一个属性。
- 编辑器专属参数在 pie 会明确报 `InvalidRequest`，不会静默忽略：`fields`（`level_list_functions`）、`suppress_dialogs`（`level_call_function`）、`continue_on_error=false`（many）、`actors`（`level_capture`）。`level_capture` 的 `widget`/`widget_owner` 只在 pie 有效；editor 传入会报 `InvalidRequest`。`level_get_actor` 的 `include_components` 在 editor 与 pie 都支持。
- PIE 专属读取：`level_trace(world="pie")`（PlayWorld 射线，返回命中 actor/component/bone/physical_material）、`pie_get_movement`（CharacterMovement 速度/落地/模式）、`pie_get_player`/`pie_get_camera`、`pie_list_widgets`/`pie_get_widget`、`level_get_transform_report(world="pie", include_anim=true, include_bones=true, bones=...)`（动画状态与骨骼变换，含 local 空间）、`pie_get_entity_info`、`pie_input_key`/`pie_input_axis`，以及生命周期 `pie_start`/`pie_stop`/`pie_pause`/`pie_resume`/`pie_get_status`；聚焦镜头用 `level_focus_actors(world="pie", restore=...)`。
- 运行时 actor 列表用 `level_search_actors(world="pie")`；`query`/`tag`/`scope` 是编辑器专属，pie 下返回 `InvalidRequest`。运行时控制台用 `console_exec(target="pie")`（可选 `pie_instance`），pie_console 已退休。
- 运行时组件与挂接：`level_add_component`/`level_remove_component`/`level_attach_actor`/`level_detach_actor` 支持 `world="pie"`，只改内存、不保存、不重跑构造脚本，响应带 `runtime=true`；editor 路径在 PIE 下仍返回 `EditorInPlay`。
- `level_capture(world="pie")` 会先经 Slate 重绘，包含 HUD/UMG；编辑器世界的 `level_capture` 不含 Slate 内容。传 `widget`（可用 `widget_owner` 指定所属 UUserWidget）会裁剪到该控件并回 `crop`；世界空间 WidgetComponent 返回 `NotInViewport`，控件在视口外返回 `WidgetOffscreen`，`padding` 默认 8。

## PIE 指针与 UMG 交互

坐标统一用**视口像素**（左上角 0,0），与 `level_capture(world="pie")` 的 PNG 同尺寸；世界坐标只在需要时经 `pie_project` 换算。

推荐顺序：`pie_get_status` → 探点（`pie_hit_test` 或 `pie_get_widget(include_geometry=true)`）→ 操作（`pie_pointer` / `pie_click_widget` / `pie_click_ground` / `pie_click_actor`）→ `pie_wait` 等状态 → `level_capture` 复核。

- `pie_pointer(x, y, action="click", button="left", to_x, to_y, steps, touch=false, interval_ms=0)`：经 `FSlateApplication` 路由的真实指针事件，`action` 为 `move`/`down`/`up`/`click`/`drag`。
  - `touch=true` 改走 `OnTouchStarted`/`OnTouchMoved`/`OnTouchEnded`（逐事件也可带 `touch` 覆盖）；此时 `handled` 表示 touch 指针被接受，不代表控件处理。
  - `interval_ms`（0-1000，单次调用最多等 2000ms）在步骤之间等待，跑在游戏线程上，等待期间引擎不 tick。
  - `events` 覆盖单事件参数并顺序发送（≤32），可跨调用按住（先 `down` 后 `up`）。
  - `steps`（1-32）、`touch_index`（0-9，逐事件同）、`interval_ms`（0-1000）、`player_index`（>=0）越界或非整数返回 `InvalidRequest`（`details.parameter`，逐事件带 `index`）。
  - 返回 `viewport_x/y`、`count`、`failed` 与每行 `handled`/`touch`/`path_ok`/`steps`/`leaf`。`OutsideViewport` 越界、`NoWidgetPath` 该点无控件、`TooManyItems` 超批量。
- `pie_click_widget(name, index=0, method="broadcast", touch=false)`：按控件名点 UMG 按钮。`method="broadcast"` 派发 `OnClicked`（返回 `bound`），`method="pointer"` 在该按钮中心走真实 down/up，`touch=true` 时这一步按 touch 发送。`buttons` 列出候选（含 `visibility`、`is_enabled`、视口 `x/y/width/height`）；`ButtonNotFound` / `WidgetNotFound` / `OutsideViewport`。
- `pie_hit_test(x, y, max_chain=8, trace_channel="visibility", widget="", widget_owner="")`：`chain` 是 leaf-first 的 Slate 链路（`kind` 为 `umg`/`slate`、`interactive`、`visibility`），`is_game_viewport` 表示 leaf 就是游戏视口，`world` 是该点的屏幕射线结果。传 `widget` 会探测该控件中心并回 `target` 与 `hits_target`，与 `x`/`y` 互斥。先用它判断「这一下会打到 UI 还是地面」。
- `pie_project(mode="world_to_screen"|"screen_to_world", locations|location, x/y, trace)`：批量投影或反投影；`screen_to_world` 可带 `trace=true` 直接给出地面命中点。`PlayerNotFound` / `OutsideViewport` / `ProjectionFailed`。
- `pie_click_ground(location| x,y, touch=false)`：真实点击地面点，走游戏自己的点地板逻辑（角色是否移动、是否被阻挡拒绝由游戏决定）。`pie_click_actor(name, touch=false)`：读取 actor 位置后投影点击，选中/访问/锁敌走游戏自身处理（可能返回 `NotProjectable`）。若游戏的世界交互绑定在触摸输入事件（如蓝图 `InputTouch`）上，两个工具都要传 `touch=true`，否则事件到不了游戏。
- `pie_pan_camera(dx,dy,dz)`：移动相机 `view_target` 做运行时视口偏移，不落盘；相机不跟随 actor 时返回 `CameraTargetNotFound`。
- `pie_wait(condition="active", world_seconds, timeout, poll)`：有界轮询 PIE 状态（阻塞调用），`WaitTimeout` 的 `details.last_status` 带最后一次状态。

不要再用旧绕行：`console_python_exec` + `on_clicked.broadcast()` 点按钮、平移相机 actor 代替拖拽、OS 级 `mouse_event` 注入点击（实测进不了游戏）。

### UMG 编辑与运行时读取

- 设计期建树用 `widget_build`（嵌套 spec；深度 32、500 节点；失败整体回滚并回 `error.details.node`）。`replace=true` 先摘旧树，但新控件复用旧**变量控件**名仍返回 `NameConflict`；需要复用名称就先 `widget_clear` 再 build。`widget_clear` 会删除整棵树、bindings、变量节点和动画轨道。
- `widget_set_slot_layout` 按 slot 类接受字段：Canvas 用 `anchors`/`offsets`/`alignment`/`auto_size`/`z_order`；Grid 用 `padding`/`row`/`column`/`row_span`/`column_span`/`layer`/`nudge`；UniformGrid 只用 `row`/`column`/alignment（无 `padding`）；Horizontal/VerticalBoxSlot 额外支持 `size {value (0-1), rule (auto|automatic|fill)}`；WrapBoxSlot 支持 `fill_empty_space`/`fill_span_when_less_than`；SafeZoneSlot 支持 `title_safe`/`safe_area_scale`；其余 slot 用 `padding`/`horizontal_alignment`/`vertical_alignment`（4.27 ScrollBoxSlot 无 `size`）。响应含规范化 `slot_layout`；不支持字段返回 `InvalidRequest` + `details.allowed`，写后回读失败返回 `SlotLayoutFailed`。
- `widget_apply_layout` 用 `[{name,x,y,width,height,z_order?}]` 批量写 CanvasPanelSlot 的绝对位置/尺寸，先逐项校验再签出；非 Canvas slot 返回 `NotSupportedForWidget` + `slot_class`，回读不一致返回 `SlotLayoutFailed`。它只使用左上锚点，响应回 `position`/`size`/`z_order`/`slot_layout`；需要锚点或 stretch 时用 `widget_set_slot_layout`。
- `widget_get_layout_report` 创建设计期临时实例并按 `width`/`height` 布局，返回每个控件的 `desired_size`、`actual_size`、`overflow`、`text_overflow`、`slot_layout`；`widget` 限定子树，`max_widgets` 限预算，`truncated`/`scan_truncated`/`stopped_reason`/`elapsed_ms` 报告截断。它是设计期快照，不含 PIE 运行时状态和 world-space WidgetComponent。
- `widget_set_style` 支持 Image/Button/TextBlock/ProgressBar/Border/Slider/EditableText/CheckBox/ComboBox，以及 ScrollBox/ScrollBar/SpinBox/ExpandableArea；后四者与 EditableText 的 brush 用 `target` 选择具体样式项（如 `top_shadow`、`bar_normal_thumb`、`background`、`border`、`background_normal`），未知 target 返回 `InvalidRequest` + `allowed`。TextBlock 还接受 `auto_wrap`/`wrap_text_at`/`line_height_percentage`/`min_desired_width`/`text_transform_policy`。Button 用 `state` 逐状态写；ProgressBar 的 brush 写资产 `WidgetStyle`，不会主动刷新已构造的 Slate 控件。字段与 kind 不匹配返回 `InvalidRequest`，kind 与控件类不匹配返回 `NotSupportedForWidget`。
- `widget_list_widgets` 的 `name`/`class_name`/`visibility` 过滤在分页前生效（`total`/`widget_count` 是过滤后计数）；`detail=true` 追加 `visibility` 与 `slot`，不能和 `fields` 同用。`widget_get_widget` 用 `property_fields`/`property_offset`/`property_limit` 分页属性，未知字段返回 `UnknownParameter`；`slot_properties` 仍全量。
- `widget_set_tracks_many` 先做 item 键校验，再逐条以 compile/save 关闭写 `widget_set_keys`，全部成功后统一编译/保存；中途协议失败保留已写轨道并 `saved=false`，不是原子批。
- `widget_set_key` 单键 upsert/remove：upsert 的 `key` 与 `widget_set_keys` 元素同形状并以 `key.time` 为准；`tolerance` 0-0.5 秒按帧匹配，替换保留原时间；remove 用 `time`，找不到返回 `KeyNotFound`（含 `nearest_time`/`keys_total`）。`interp` 默认沿用轨道现有插值，非 cubic 会丢弃 `arrive`/`leave`；材质参数仍需 `parameter` + `parameter_type`，bool 返回 `UnsupportedTrack`。
- `widget_capture(animation="", time=None, widget="", padding=None)` 在离屏渲染前应用一个 WBP 动画；`time` 省略取动画起点，必须在 `[start,end]` 内，且不能脱离 `animation` 单独使用（`InvalidRequest`），未知动画返回 `AnimationNotFound`；结果含 `animation_time`/`animation_duration`/`animation_applied`。`widget` 单独渲染该控件（Canvas 用 slot 尺寸，其它用 desired 尺寸）并加 `padding`（0-1024，默认 8），回 `widget`/`widget_class`/`widget_path`/`source_width`/`source_height`；这是子树渲染，不是整图裁剪。
- 运行时 `pie_get_widget(include_controls)` 的 `kind` 包含 button/checkbox/slider/progress/listview/text/editabletext/combobox/scrollbox；ComboBox 行带 `selected_option`/`option_count`/`options`，ScrollBox 行带 `scroll_offset`/`scroll_offset_of_end`。`include_properties` 用 `property_fields`/`property_offset` 分页，`widget` 选后代并回 `property_target`。`include_geometry` 同时给树行几何与 `widget_component` 元数据；`include_focus`/`include_navigation` 读焦点与六方向导航；`include_entries` 对 ListView 回 `list_view` 条目与分页。
- `pie_set_widget` 的 `text` 支持 TextBlock/RichTextBlock/EditableText/EditableTextBox；`selected_option` 只对 ComboBoxString、`scroll_offset` 只对 ScrollBox，其余字段按控件类返回 `NotSupportedForWidget`。`focus=true` 调 `SetKeyboardFocus`。
  - 运行时样式用 `style={kind,...}`（image/text/button/progress/border/slider/scroll_box 的引擎 Setter 子集）；材质参数用 `material_parameters={scalar,vector,texture}` + `material_target=auto|image|retainer_effect`。
  - `pie_get_widget(include_common_ui=true)` 给目标加 CommonUI 块（tab 的 `tabs`、bound action bar 的 `entries`），`include_material_parameters=true` 读 Image/Retainer 材质参数；MenuAnchor 的 `popup_widgets` 可在打开后按名继续 `pie_get_widget`/`pie_click_widget`。
  - `pie_drag_widget` 做真实指针拖放并读 `operation.payload_*`，source 必须请求 DetectDrag。
- `pie_widget_animation` 的 `animation` 同时接受对象名与 `_INST` 后缀；`action` 为 play/stop/pause/resume/reverse/seek；seek 用 `start_at_time`，必须在动画仍有活动 sequence player 时调用（stop 后不生效）；`end_at_time` 仅 play/resume。
- **条目类交互**：`pie_click_widget(control="listview", entry_index=N, method="pointer", ...)` 直接点第 N 个已显示条目（与 `method="broadcast"` 互斥），返回 `entry {entry_widget, entry_index, item_index, item_name}`；条目未显示返回 `EntryNotDisplayed`（带 `displayed_first`/`displayed_last`/`displayed_total`/`item_count`），先 `pie_set_widget(scroll_index=N)` 或滚轮滚进视口。`pie_get_widget(include_entries=true)` 的行含 `entry_index`/`item_index`/`item_name`/`is_selected`，摘要含 `list_kind`（list/tile/tree）、`entry_widget_class`、`entry_implements_user_list_entry`；ListView/TileView/TreeView 同一实现。
- **滚轮**：`pie_pointer(events=[{type:"wheel", x, y, delta}])`，`delta` 取 -10..10 且非 0，与 `touch` 互斥；滚动是否生效看 `handled` 加条目/滚动偏移的实际变化，不能只看 `handled`。
- **TreeView / DynamicEntryBox**：`pie_set_widget(expand_all=true|collapse_all=true|tree_expand=[{item_index, expanded}])` 返回 `tree_expanded`；引擎不暴露每行 depth/expanded。`pie_set_widget(create_entries=N)` / `reset_entries=true` 返回 `entries_created`/`num_entries_after`；`pie_get_widget(include_controls=true)` 的 `dynamic_entry_box` 行给 `num_entries` 与 `entry_widget_class`。
- **状态类控件**：`pie_set_widget` 另支持 `is_expanded`（ExpandableArea，广播 `OnExpansionChanged`）、`blur_strength`（BackgroundBlur 0-100）、`is_open`（MenuAnchor，打开失败 `MenuOpenFailed`）、`text_style_set`（RichTextBlock 的 DataTable）、`selected_index`（也支持 ComboBoxString，负数清空）、SpinBox 的 `value_commit=true` 广播 `OnValueCommitted`、`delta` 设步长；`text` 覆盖 `MultiLineEditableText`。
- **命中链**：`pie_hit_test` 每行含 `control_kind` 与 `hit_testable`；`interactive` 覆盖 button/checkbox/slider/combobox/spinbox/editable/list/tree/scrollbox/switcher/input_key_selector/expandable_area/menu_anchor；自定义/插件控件的 kind 为 `custom`，状态读写走 `properties`。
- **运行时布局**：`pie_set_widget` 支持 `slot`（Canvas/Grid/UniformGrid/Box/Wrap/Overlay/ScrollBox/Border/SizeBox/SafeZone 的 position/size/anchors/offsets/alignment/padding/row/column/span/size_rule 等）、`layout`（SizeBox override、ScaleBox stretch、SafeZone pad、BackgroundBlur strength、WindowTitleBarArea、RetainerBox phase/render、InvalidationBox 缓存、ScrollBox 滚动条）、`spin_min`/`spin_max`、`scroll_to(start|end)`、`active_widget`（按名激活 WidgetSwitcher）；槽位写走引擎 Setter，回包 `slot_readback`，`layout` 回包 before/after。
- **CommonUI 运行时**：`pie_set_widget(common_ui={...})` 覆盖 CommonButtonBase（selected/interaction_enabled/style_asset/is_selectable/is_toggleable/min_width/min_height/input_action `{data_table,row}`）、CommonRotator（selected_index/shift_left/shift_right）、CommonTabListWidgetBase（select_tab/register_tab/remove_tab，注册需 `button_class`）/linked_switcher（同级 CommonAnimatedSwitcher 名）、CommonActivatableWidget activate/deactivate、ActivatableWidgetContainer push_widget_class/pop_widget/clear_widgets、Carousel（page_index/next_page/previous_page/begin_auto_scroll/end_auto_scroll）、CarouselNavBar linked_carousel、CommonVisibilityWidgetBase、CommonActionWidget、CommonVideoPlayer、CommonBoundActionBar、LoadGuard、NumericTextBlock、DateTimeTextBlock、LazyWidget；回包 `common_ui_readback`；未列出的 CommonUI 类返回 `NotSupportedForWidget`。
  - `pie_click_widget` 的 `control` 另支持 `common_button`（broadcast 走 `HandleButtonClicked` 或 `OnClicked()`，回 `click_path`）、`common_rotator`（`direction=left/right`）、`common_carousel`（`direction` 或 `value` 跳页）、`common_tab_list`（`tab_id` 调 `SelectTabByID`，未注册 `TabNotFound`）、`common_switcher`（`value` 调 `SetActiveWidgetIndex`）、`menu_anchor`（`ToggleOpen`，click 只开关菜单，`popup_entries_supported=false`，popup 条目先 `include_controls` 读取再按名点击）。
  - `control=button` 与 `auto` 也会收集 CommonButtonBase。

## 超时与断线恢复

- `Timeout`/`EditorUnavailable` 的 `details`：
  - `sent=true`：请求帧已完整发出，可能已执行；`may_have_executed=true`。
  - `sent=false`：未送达，重试安全。
  - `request_id`：用于取回结果。
- 已发送/可能已执行时，**不要换新 id 重发写请求**。用 `editor_get_request_result(request_id)` 取回原结果（缓存 120 秒；仍在执行的请求会等待到该工具超时）。
- 同一 id 重发：原请求仍在执行返回 `RequestInFlight`；完成后重放 `deduplicated`，客户端也暴露 `result.transport_deduplicated=true`。
- 客户端只自动重放“未完整发出”的请求；不要依赖它处理写超时。
- 资产写请求必须串行：并行 `asset_duplicate` 已实测触发 `SceneRenderTargets` 渲染线程断言并导致编辑器退出；`ConnectionLost` 后先用 `editor_get_request_result` / `asset_exists` 核实是否已执行，再决定是否重试。

## 全局状态与采集

- stat 组、trace、PIE、相机/视口、CSV/stat 采集用完必须恢复；采集未停不得重开。
- PIE 期间 stat 与 capture 使用 `GameViewport`，编辑器使用 `GStatProcessingViewportClient`。
- CSV：`perf_csv_start` 的 `capturing=true` 只表示命令被接受；`start_pending=true` 时尚未生效，先轮询 `perf_capture_status` 的 `csv.capturing`。`perf_csv_stop` 后等 `csv.writing=false` 再读/比较/删除。
- `perf_capture_stop` 只停止采样采集，不会停止已启动的 CSV；CSV 仍需 `perf_csv_stop`。
- `.ue4stats`/`.utrace` 在编辑器退出前可能被写线程占用；重启后再清理，禁止强删。

## PIE 会话健康与切图顺序

- PIE/Simulate 运行中禁止切图；停止 PIE 后先等 `pie_get_status` 非 active 再切图或删除资产，禁止在 PIE teardown/GC 期间调用资产删除；临时关卡测试结束后先切回原图再删除。完整安全规则见 `unrealmcp-level-edit`『安全规则』。
- **PIE 停摆判据**：`pie_get_status.time_seconds` 停止推进（含刚启动后恒为 0）、`pie_wait(world_seconds=…)` 超时、`pie_stop` 无法完成，而 `asset_list_dirty` 等编辑器侧工具仍正常响应时，判定为编辑器侧 PIE 停摆，只能用 `editor_quit` 关闭并让用户重启编辑器；禁止反复重启 PIE 来试，也不要把它当成游戏逻辑问题排查。

## 运行时表现问题排查

- 画面异常（黑屏、镜头跳变、角色停在 T-pose、看不到模型）先读运行时状态再改代码，顺序固定：
  1. `pie_get_camera`：一次拿到 `view_target`、`location`、`rotation`、`fov`，先确认“当前是谁在当相机”（例如是否被 LevelSequence 的序列相机接管）；
  2. `level_search_actors(world="pie", class_name=...)`：把相关 actor 的 `location` 放在一起比对，坐标空间不一致（如流关卡 `LevelTransform` 偏移）会直接暴露；
  3. `level_capture(world="pie")`：截图区分“全黑”还是“构图错误”；UI 正常但 3D 区域全黑，通常就是相机位置/朝向问题。
- 日志：编辑器日志位于 `<工程>/Saved/Logs/`，用 `log_list` / `log_tail` / `log_search` 按关键字、`last_minutes` 取回。排查时把关键分支拆成可区分的文本（如 `AnimInstance 为空` / `资产加载失败` / `骨骼不匹配 mesh=.. anim=.. seq=..`），不要只打一句笼统的“失败”。
- 运行时查询全部只读，不改变世界状态；不要为了排查重放写请求或重启 PIE。

## 批量与扫描预算

- 表批量写（DataTable/StringTable/CurveTable）单次上限 1000，超限 `TooManyItems`。
- 单条写工具已收敛到批量：单条调用写成 1 元素列表，如 `datatable_set_rows(rows=[...])`、`material_set_parameters(parameters=[{"type": "scalar", ...}])`、`staticmesh_set_materials(materials=[{"material": ...}])`；返回值是批量信封，单条结果在 `items[0].result`。`remove_rows` / `remove_entries` 用 `missing="error"` 复现旧单条的严格语义。
- `asset_delete_many` 上限 10（`MaxDeleteManyAssets`），删除多个资产时逐个调用 `asset_delete`（见 `unrealmcp-delete-asset`）；move/rename/duplicate 上限 20（`_AssetHandler::MaxBatchAssets`）；通用 `*_many` 上限以签名 docstring 为准（常见 10/20）。
- 安全默认（C++ 协议层与 Python 工具层一致）：`delete_many(ignore_missing=false)`、`datatable_set_rows(overwrite=false)`、`stringtable_set_entries(overwrite=false)`；`create_folder(exist_ok=true)`、`fixup_redirectors(dry_run=true)` 仍为幂等预览默认。单个删除/销毁与 `level_destroy_actors` 各自默认见签名。
- 组合检索：固定每资产上限、在资产之间停止；`max_matches` 只是硬上限，不要随 `offset+limit` 放大。
- 批量 item 与嵌套 spec 的键必须显式校验：`strict_params` 只覆盖顶层参数；批量 item（`behaviortree_set_node_properties_many`/`blackboard_add_keys_many` 等）与 `behaviortree_build` 的 node/decorator/service/composite/link 各层遇到未知键返回 `UnknownParameter` + `allowed`/建议，不要静默忽略。
- 写前校验：属性/参数类写先完成校验再签出，校验失败不会留下签出（调用方后果见上文『返回契约』）；`ignore_missing=true` 的删除会跳过“Did you mean”成本，但仍返回 `missing`。
- `asset_search` 的过滤段受 `max_seconds`（默认 10）与 `editor_cancel_request` 约束；早停时 `total` 是下界、`total_exact=false`，并返回 `scanned_assets/scan_truncated/stopped_reason/elapsed_ms`。
- `level_move_actors` 会校验目标关卡实际落地数；引擎 cut/paste 未落地时返回 `MoveFailed`（`moved/expected/items/missing/hint`），源 actor 可能已被删除，重试前先用 `level_get_actor` 核实。
- `blueprint_find_nodes` 不传 `title`/`variable`/`function`/`class_name` 时列全量（替代已退休的 list_nodes 系列）；大图仍要给 `max_nodes`/`max_seconds`。
- `blueprint_search_node_references` / `blueprint_find_node_references`：`function` 传 **C++ 函数名**（`SetVisibility`），传显示名（“Set Visibility”）会 0 命中；`asset_class` 是子串匹配（`Blueprint` 已含 Widget/Anim）；扫描版单次 `max_assets` 上限 200 且无资产级 offset，超限返回 `stopped_reason="assets"`、`total_exact=false`，须按子目录分区补扫后才能断言「无引用」。

## 调用前后检查清单

调用前：

1. 读工具 docstring，确认参数名与默认值。
2. 判断读/写；写操作先想好 `save` 与失败回滚。
3. PIE/Simulate 是否 active；目标是否 Developer 临时资产。
4. 大列表考虑 `fields`/`limit`；扫描类给 `max_seconds`。

调用后：

1. 检查 `error`（不是只看 `ok`）；需要时读 `details.candidates`/`allowed`/`hint`。
2. 写操作核对 `save_requested`/`saved`/`dirty`，批量看 `failed`/`missing`/`partial`/`saved_count`。
3. 超时/断线先按 `request_id` 取回结果，再决定是否重试。
4. 清理临时资产，确认 `asset_list_dirty` 无新增、PIE 已停止、原图已恢复；若工程使用源码管理，对未真实修改的资产撤销空签出（`sourcecontrol_revert(unchanged_only=true)`）。

## 常见误判

count/total 语义、`saved` 回显形状、PIE 写边界、`fields` 先投影后分页等见上文对应章节，此处只列容易踩空的点：

- 成功 payload 没有 `ok`；不要用 `ok` 判断单工具成功。
- `perf_csv_phases` 不会自动停止采样；运行中返回 `CaptureRunning`，需 `stop=true`。
- `perf_trace_stop` 在编辑器重启后返回 `TraceStale`，旧文件在 `error.details.file`；它不是 `TraceNotFound`，也不要再对旧文件做分析。
- 协议层参数名不是工具层参数名；`EditorClient.call` 用协议名。
- `asset_get_delete_plan` 的 `can_delete_without_force=true` 与 `asset_get_reference_report(ignore_labels=true)` 的 `label_only`/`blocking=false` 只是 Asset Registry 分类结果；目录型 PrimaryAssetLabel 仍会让 `asset_delete(force=false)` 返回 `DeleteFailed`，不要据此判断普通删除可行。
- `asset_get_reference_report` 的 referencers/dependencies 可能滞后：MIC 等包会保留历史 import，改完属性、`asset_resave`、甚至对目录做注册表重扫后仍显示旧引用；改引用的验收要读资产自身属性（expression `properties`、`niagara_list_renderers` 的 material/mesh、`niagara_list_data_interfaces` 的 `asset`/`assets`、实例参数）或重载后确认日志无 `LogLinker` / `Failed to load`，Registry 只用于发现候选引用方。**Registry 不索引 Niagara / emitter 级引用**，找 Niagara 候选要用 `niagara_search_data_interfaces`，不要只看 referencers。
- `asset_get_reference_report(direction=dependencies)` 的返回行仍在 `referencers` 字段；按 `direction` 与 `classification` 解读。MIC 对 StaticMesh 等软引用可能重存后仍在且 `blocking=false`，不能据此判定引用未改。
- `material_search_parameters` 只报材质默认值、不报 MIC 的覆盖值；查实例覆盖用 `console_python_exec` 读 `texture_parameter_values`。
- `widget_set_properties` 的 `property="brush"` 无法清除 brush 内嵌的 `resourceObject`（传 `{"resourceObject": null}` 后读回仍是原对象）；清空/替换图片资源用 `console_python_exec` 取 `UImage` 后 `brush.set_editor_property('resource_object', None)` 再写回，之后 `blueprint_compile(save=true)` 落盘。
- 改类 CDO 默认值（`blueprint_set_variable_default` 等）后，**已加载**的父包里其实例经 `widget_get_widget`/`blueprint_get_property` 读到的仍是改动前的旧值（内存快照），不是磁盘真值；要判断传播效果先 `asset_reload` 父包再读。无 delta 的「继承」实例会随类默认自动翻转（reload 后可见，无需逐个重存），带「显式 delta」的实例钉死不变、不受类默认影响；不 reload 无法区分二者，会误判一次 CDO 改动的实际波及面。要给某实例固定成与类默认相反的值，用 `widget_set_properties`/`blueprint_set_property` 写显式覆盖。

## 相关技能

- 性能剖析流程：`unrealmcp-perf-profile`
- 关卡/PIE/GC 顺序：`unrealmcp-level-edit`
- 删除策略与错误处理：`unrealmcp-delete-asset`
- 改资产引用（无 ReplaceReferences）：`unrealmcp-repoint-references`
- 改名/移动资产：`unrealmcp-rename-asset`；清理残留 import：`unrealmcp-clean-stale-import`
- PIE 内 UI 与指针交互：`unrealmcp-pie-ui-interaction`；蓝图逻辑追踪：`unrealmcp-code-trace`
- 导入资产：`unrealmcp-asset-import`；关卡截图：`unrealmcp-level-screenshot`
- 字段全集与逐工具说明：`README.md`（含『MCP 工作流程』『错误怎么读』）与 `Python/TOOL_INDEX.md`
