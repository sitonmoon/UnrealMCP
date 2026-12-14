---
name: unrealmcp-pie-ui-interaction
description: Drives PIE UI and pointer interaction through UnrealMCP - probing a viewport point with pie_hit_test, tapping UMG buttons with pie_click_widget, moving with pie_click_ground, clicking actors with pie_click_actor, dragging with pie_pointer, moving the camera driver actor with level_set_transform, converting with pie_project and waiting with pie_wait, then verifying with level_capture. Use when asked to 点按钮 / 走一遍界面 / 让角色移动 / 拖拽视野 / 移动镜头 / 让角色居中 / 看某个点会点到什么. Do not use for gameplay logic questions.
---

# PIE 指针与 UI 交互

用 UnrealMCP 在 PIE 里做「看这一下会点到什么 → 点下去 → 等状态 → 截图复核」的闭环。工具契约以 `unrealmcp-usage` 的「PIE 指针与 UMG 交互」为准，本技能只给执行顺序与常见落点。

## 前提

1. 编辑器运行且 `editor_ping` 正常；PIE 用 `pie_start(destination="new_window")` 起，就绪判据与等待时间见「会话生命周期」（`active=true` 之后还要等世界时间推进才可交互）。
2. 工具列表变化后确认 MCP 连接已刷新：服务端 `list_tools` 应包含 `pie_pointer`/`pie_hit_test`/`pie_click_widget`/`pie_project`；缺失时向用户说明，由用户在 AI 工具宿主侧重启 MCP 服务，不要臆造宿主工具调用。
3. 坐标一律用**视口像素**：`pie_pointer` 返回的 `viewport_x`/`viewport_y` 就是视口尺寸，与 `level_capture(world="pie")` 图像同一坐标。

## 步骤

1. **探点**：`pie_hit_test(x, y)` 看 `leaf.kind`（`umg` 会被 UI 吃掉，`slate` + `is_game_viewport=true` 才是游戏视口）与 `world.blocked`；需要控件矩形用 `pie_get_widget(name, widget="...", include_geometry=true)`——`geometry` 是选中控件、`geometry_target` 给出它的名字/路径，选中后代时 `root_geometry` 是根控件矩形。已知控件名时直接 `pie_hit_test(widget="...", widget_owner="...")`，回 `hits_target` 判断它是否在点击链上。
2. **点 UMG 按钮**：`pie_click_widget(name, index=0, method="broadcast")`。`buttons[]` 里选 `index`；若按钮点击由它自己的 Slate 控件处理（broadcast 后界面没反应），改 `method="pointer"`。
3. **点地板移动**：`pie_click_ground(location={"x","y","z"}, touch=true)` 或 `pie_click_ground(x, y, touch=true)`。角色是否移动由游戏判定（阻挡、迷雾、UI 遮挡都会拒绝），不要绕过游戏去改坐标。
4. **点 actor**：`pie_click_actor(name, touch=true)`（先用 `level_search_actors(world="pie")` 找名字）。相机原点附近的 actor 会返回 `NotProjectable`，属正常。
5. **拖拽视野**：滑动/双指缩放/长按优先用 `pie_gesture(kind="swipe"|"pinch"|"long_press", x, y, to_x, to_y, ...)`——它按阶段拆成多次请求并留帧间隔，游戏能 tick 到按住与双指状态；简单拖拽也可 `pie_pointer(x, y, action="drag", to_x=..., to_y=..., steps=8)`，需要按住跨调用时用 `events=[{type:"down"...}]` 与 `events=[{type:"up"...}]`。拖拽不生效时改为平移相机驱动 actor，见「移动镜头」。
6. **等状态**：`pie_wait(condition="active"|"inactive"|"begun_play"|"paused")` 或 `pie_wait(world_seconds=n)`，不要手写 sleep 轮询。
7. **复核**：`level_capture(world="pie", force_redraw=true)` 出图，`pie_list_widgets(include_geometry=true)`/`pie_get_widget` 断言控件状态，世界/对局状态用 `pie_get_world_state`（GameMode/GameState/players/时间）；只想看某个控件时传 `widget`/`widget_owner`。嵌套 WBP 控件的 path/scope 读取规则见「坑与要点 · 嵌套 UserWidget 的读取规则」。焦点、导航和 ListView 条目用 `pie_get_widget(include_focus/include_navigation/include_entries=true)` 读取。

## 列表条目、滚轮与控件族

字段契约（条目点击与 `entry_index`、滚轮 events、TreeView 展开、DynamicEntryBox、状态类控件、`control_kind` 命中链、运行时 `slot`/`layout`、CommonUI 运行时与点击的 `control` 取值）以 `unrealmcp-usage`「UMG 编辑与运行时读取」为准。运行时样式与材质的回包在 `material_parameters_readback`，未知字段回 `InvalidRequest`、kind 不匹配回 `NotSupportedForWidget`；MenuAnchor 的 `popup_addressing=delegate|unsupported` 表示菜单由 delegate 生成或未设置 MenuClass，无法枚举；`pie_drag_widget` 的 source 必须在 mouse-down 返回 DetectDrag，否则 `DragNotStarted`，测试可用插件自带的 `UUnrealMCPDragProbeWidget` 子类作为拖拽源。

- CommonUI 抽象类不能直接放置：测试夹具用 `widget_create(parent_class="/Script/CommonUI.CommonButtonBase")` 建 WBP 子类，再作为普通 UserWidget 放进宿主 WBP；`CommonRotator` 需要 WBP 子类里放名为 `MyText` 的 TextBlock（BindWidget）；`register_tab` 配具体 `button_class`；`UCommonWidgetCarouselNavBar` 设 `linked_carousel` 前先给 `buttonWidgetType`。同源于继承的 BindWidget 名（`MyText`、`Text_ActionName`）必须与继承属性同名。
- 控件族夹具仍遵守「先编译再 PIE」（见「坑与要点 · PIE 夹具必须先编译通过」）：含 ListView/TileView/DynamicEntryBox/CommonUI 的临时 WBP 先 `blueprint_compile`，确认 `success=true` 再启动 PIE；样式写入用临时资产，删除前先 `asset_save` 并重启编辑器清 TransBuffer（`TransBuffer` 等 Transient 引用只能重启编辑器后普通删除，见 `unrealmcp-delete-asset`）。

## 验证

- 每次点击后至少一条非空断言：控件 `clicked/bound/handled`、`pie_get_status` 状态变化、或截图对比。

## 会话生命周期

1. `pie_start(destination="new_window")` 后先轮询到 `begun_play`，再等世界时间推进 **2-5 秒**才操作控件：刚起来时 UMG 还没构建，`pie_click_widget` 会返回 `WidgetNotFound`。
2. 若游戏依赖外部服务/后端（登录、网关等），点登录前先确认这些服务仍在运行：上一轮 PIE 结束后服务可能已停止，此时点登录没有反应、世界一直停在登录图。
3. 换图会重建 UI 与世界：控件实例序号变化（如 `WBP_Foo_C_2 → _C_3`），每次重新 `pie_get_widget` 取 path，不要复用上一屏结果；切图期间截图可能只有过渡帧，判断以 `pie_get_status.worlds[].map` 为准。
4. **停摆判据与恢复**：见「坑与要点 · PIE 世界不 tick 的判据与恢复」；重启 PIE 无效时，经 `editor_quit` 优雅关闭编辑器，由用户自行重新启动。

## 目标选择

1. **先枚举再点**：用 `console_python_exec` 遍历 world 的 actor 类（`get_all_actors_of_class`），确认目标类的实例数、最近实例与距离，再用 `pie_project` 算屏幕点；不要凭截图猜坐标。
2. **类不存在不等于查错**：战斗 actor 这类对象常由服务端或游戏逻辑按状态动态生成，没有存活个体时该类实例数为 0；先看类清单再决定是不是换了承载类。
3. **同类 actor 的命中表现随视角/距离变化，不能互推**：同一批 actor 在某些角度下射线可能整体落到地形等背后的 actor 上。命中判据只有三条：日志里游戏自己打印的命中目标名（若有）、`pie_get_player` 坐标变化、`pie_get_entity_info` 的状态字段；`handled=true` 不算命中。一次点不中时换点/走近重点，不要断言该类不可点。
4. 目标在视口外时先走近再点，见「坑与要点 · 远目标先走再点」。
5. **`pie_hit_test` 落在地形上不代表目标不可点**：模型无 visibility 碰撞时射线会穿透到地形；定位用 `level_search_actors` + `pie_project`，命中以游戏侧的实际反应为准；射线确实打不到的目标走「坑与要点 · 模型可能没有可点碰撞」的游戏入口兜底。

## 移动镜头

`pie_set_camera` 只改 `view_target`/FOV，不是"移动镜头"的通用手段：

- `mode="pawn"` 会把视角切成角色自身相机（fov、pitch/yaw 可能被重置），**不是**让角色居中的视图。
- 恢复快照必须 `mode="restore"` + `restore=true`；只传 `restore=true` 而 mode 仍是默认 `actor` 会报 `InvalidRequest: target is required for mode=actor`。
- 若游戏的相机由某个 actor 驱动（如固定俯视相机臂），`PlayerCameraManager` 的真实相机位 = 该 actor 根节点 + 固定世界偏移（偏移以当前会话实测为准，可对比 actor 根位置与 `pie_get_camera` 得出）。要移动镜头就用 `level_set_transform(name="<相机驱动 actor>", world="pie")` 改根节点：`根节点 = 目标相机位 - 偏移`。
- 让角色居中：`相机位 = 角色位 - forward * 距离`，forward 取当前相机朝向（由当前 pitch/yaw 算出）。
- 必须用 `pie_project` 复核，判定标准是视口中心（视口尺寸以当前会话 `pie_pointer` 返回的 `viewport_x`/`viewport_y` 为准，中心即其一半）。
- 平移只改视角、不入库，但**所有旧屏幕坐标立刻失效**，必须重新 `pie_project`。视口覆盖的世界范围有限，一次只能罩住少数目标；换区域就分批「移相机 → 重投影 → 再点」。

## 坑与要点

- **世界点击是否需要 `touch=true` 取决于游戏**：若游戏的移动/交互绑在蓝图 `InputTouch` 上，无触摸设备的机器上鼠标点击只会被 `SPIEViewport` 收下、游戏侧毫无反应，此时世界点击必须带 `touch=true`。判据：**按住不放**（`events=[{type:"down",touch:true}]`）时读游戏侧的"触摸已开始"状态变量应为 `True`——`Released` 分支通常会把它置回 `False`，所以一次性 tap 之后读到 `False` 不代表失败；命中 actor 时看游戏自己的日志；角色是否移动用 `pie_get_player` 看坐标。
- **触摸的按下和抬起必须落在不同帧**：一次协议调用在单个游戏线程任务里跑完，`click` 的 down/up 同帧送达时游戏侧不产生有效点击（角色不动、无命中日志），即使 `handled=true`。现在 `pie_pointer` / `pie_click_ground` / `pie_click_actor` 在 `touch=true` 且末事件是 `click`（或批量末尾是 `up`）时会自动拆成两次请求、中间隔 `max(interval_ms, 50)`ms，返回的 `events` 因此是 `down` + `up` 两行。自己拼 `events` 时要同样拆开。
- **远目标先走再点**：目标不在视口内时 `pie_click_actor` 返回 `OutsideViewport`；先向目标方向 `pie_click_ground` 走 2-3 段（每段用 `pie_project` 校验落点在屏幕内、`pie_get_player` 确认真的移动了），等目标进画面再点。
- **模型可能没有可点碰撞**：部分功能性建筑/道具的模型没有 visibility 碰撞，屏幕射线打在地形等背后的 actor 上；`get_actor_bounds(only_colliding=True)` 也可能只有很小一块。兜底走游戏自身入口：`console_python_exec` 里调用游戏暴露的 `BlueprintCallable` 点击入口，它跳过指针命中判定，只用于射线确实打不到的场景。同类对象表现并不一致，不要用一次成功推断同类都能点，也不要用一次失败推断都不能点。
- **两套坐标空间不能混用**：`pie_project` / `pie_pointer` / `pie_hit_test` / `level_capture` 用 Slate 视口坐标；Python 里 `unreal.GameplayStatics.project_world_to_screen` 返回玩家视口像素（高 DPI 下可能差 1.5 倍）。混用会点偏一整块区域，所有点击坐标只用 `pie_project` 换算。`get_actor_bounds()` 默认包含相机等组件，要用 `only_colliding=True` 才是模型包围盒。
- **PIE 世界不 tick 的判据与恢复**：`pie_get_status.time_seconds` 长时间停在同一值（含启动后恒为 0）、`pie_wait(world_seconds)` 超时、`pie_stop` 无法完成，但 `asset_list_dirty` 等编辑器侧方法仍正常响应——说明游戏线程没死、是 PIE world 没推进。重启 PIE 无效，只能关掉编辑器重开（经 `editor_quit`，不要强杀）。编辑器连续多轮 PIE 后易出现，判断周期用会话时长而不是失败次数。
- **PIE 夹具必须先编译通过，否则会卡在模态框**：Widget Blueprint 编译失败时，PIE 启动前的自动重编译会弹 "Blueprint Compilation Errors" 模态框，表现为 `pie.start` 返回后 `active`/`begun_play` 恒 false、`time_seconds` 为 0，随后所有编辑器写工具报 `EditorInPlay`。常见根因：`UListViewBase` 要求 `EntryWidgetClass` 非空且实现 `/Script/UMG.UserListEntry`；`CommonBoundActionBar` 必须配置非抽象的 `ActionButtonClass`（用 WBP 子类）；BindWidget 控件名必须与继承属性一致。建临时 WBP 后先 `blueprint_compile` 确认 `success=true` 再 `pie_start`。已经卡住时，查编辑器日志 `Blueprint failed to compile` + `Dialog displayed`，需要用户在编辑器里手动关闭该模态框（或对该进程的顶层窗口发 `WM_CLOSE`）让 shutdown 继续，不必强杀。
- **编辑器退出判定用 `editor_status` / `editor_ping`**：不要按进程名猜测（调试配置的进程名可能带配置后缀，按工程名查会假阴性），否则会留下第二实例并锁住 uasset，之后 `widget_create` 报 `AlreadyExists`（即使资产已从 registry 删除）。旧实例锁文件时只能先让它真正退出再删文件，不要并发启动第二个实例。
- **写接口的回读是嵌套对象**：`pie_set_widget` 的槽位在 `slot_readback`、CommonUI 在 `common_ui_readback`、设计期样式在 `readback`，根层只有 `applied`/`before`/`after`；断言读到根层会误判成功能失败。
- **CommonUI 夹具约束**：见「列表条目、滚轮与控件族」的夹具条目（抽象基类建 WBP 子类、BindWidget 同名、`button_class`、`buttonWidgetType`）。
- **world-space WidgetComponent 的控件没有视口几何**：`pie_get_widget(include_geometry)` 只给 `space="world"` 和本地尺寸；`pie_hit_test(widget=...)` / `level_capture(widget=...)` 会返回 `NotInViewport`，这是预期而不是坐标错误。屏幕空间 WidgetComponent（`space=Screen`）有真实视口几何；不要为了让它“可点”去改坐标。
- **嵌套 UserWidget 的读取规则**：`pie_get_widget` 的 tree/texts/controls 会穿透嵌套 `UUserWidget` 实例，行里带 `path`、`owner`（最近嵌套实例名）和 `nested`；`widget=` 也按完整 path 解析（如 `Root/NestedA/Canvas/InnerText`），同名控件跨实例会返回 `WidgetAmbiguous` + `details.paths`。`widget_count` 与 tree 使用同一 walker。默认 `scope="root"` 保持旧行为；要看选中子树内的 texts/tree/controls 必须显式 `scope="target"`。`max_widgets`/`max_texts`/`max_controls` 与 `max_depth` 都是硬上限，截断时看 `*_truncated`/`*_depth_truncated`。ListView 池化 entry 不在 WidgetTree 中，`widget=` 不会解析到它们，条目状态用 `include_entries`。
- **面板的按钮列表有陷阱**：`pie_click_widget` 的 `buttons[]` 里可能含全屏背景按钮（点了会关面板）、0×0 且屏幕外的隐藏按钮，真正的目标按钮排在后面；布局随版本变化，以当前 `buttons[]` 实测为准。不能盲选 index 0，按 `buttons[].on_screen`/宽高筛，或直接用 `pie_pointer` 点按钮中心（坐标先经 `pie_get_widget` 几何实测）。
- **解锁/激活类结果的判据**：面板关闭后看 `pie_get_entity_info` 的状态字段（如 `lock_state`/`is_locked`）并核对游戏/服务端日志；截图看场景表现只能作辅助。
- `pie_pointer` 的 `path_ok=false` 表示该点没有 Slate 路径（越界、点在窗口装饰上）；`(0,0)` 常落在窗口装饰控件而非游戏视口。
- 登录页等整屏 UMG 会盖住「地面」，此时 `pie_click_ground` 命中的是 UI；先 `pie_hit_test` 确认。
- 拖拽/点击只在 PIE 有效；`pie_pan_camera` 改的是运行时 `view_target`，不落盘。
- 旧绕行手段（broadcast 点按钮、OS 级 mouse_event 等）见 `unrealmcp-usage`「PIE 指针与 UMG 交互」末尾。平移相机驱动 actor 根节点是受支持的改视角方式，见「移动镜头」，不算绕行。
- 停止 PIE 后要等 `pie_get_status` 的 `active`、`playing`、`simulating`、`queued` **全部为 false** 再切图/删除资产，判据与原因见 `unrealmcp-level-edit`『安全规则』。

## 脚本

- `scripts/pie_probe.py`：只读探针。打印视口尺寸、指点的 hit_test 链路、世界命中、按钮候选（含几何），可投影世界点。

脚本直接使用插件 Python 包 `unrealmcp`，按环境变量 `UNREALMCP_PYTHON_SRC`、当前目录向上的 `Plugins/UnrealMCP/Python/src`、脚本自身位置向上的 `Python/src/unrealmcp` 的顺序定位包路径；需要一个装有 `mcp` 依赖的 Python 3.10+ 解释器（依赖见 `Python/requirements.txt`）。例：

```
python scripts/pie_probe.py --x 276 --y 480
```
