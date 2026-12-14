---
name: unrealmcp-repoint-references
description: Repoints existing asset references from one asset to a replacement through unrealmcp - material expressions and material instances, Niagara renderers and data interfaces, blueprints, widgets, data tables and mesh slots - after copying the replacement into a production folder. Use when asked to repoint references (改引用 / 替换资产引用 / 把引用从 A 改到 B / 把开发者目录或测试目录的资产引用改到正式副本). Do not use for deleting assets (unrealmcp-delete-asset), renaming or moving an asset (unrealmcp-rename-asset), or creating new assets.
---

# 改资产引用

把已存在的引用从资产 A 改到资产 B（通常是复制到正式目录的副本），全程在编辑器内经 UnrealMCP 完成。典型来源：cook 报 `imported Serialize:..., but it was never saved as an export`，目标位于 `DirectoriesToNeverCook` 或 `/Engine/EditorMaterials`。

## 适用范围与前置条件

- 只处理"已有引用换目标"，不删除资产（`unrealmcp-delete-asset`）、不改名/移动（`unrealmcp-rename-asset`）、不新建资产。
- 编辑器运行、非 PIE/Simulate；改动前确认目标资产的签出状态干净。
- 目标在他人 `/Game/Developers` 目录或 `/Engine` 时不迁移原件，只复制/替换后改引用。

## 先决策：迁移还是逐项改

| 目标情况 | 做法 |
| --- | --- |
| 目标在自己可控的目录（含 NeverCook 测试子目录），允许迁移 | `asset_move` + `asset_fixup_redirectors` 自动改写全部引用，见 `unrealmcp-rename-asset` 的「把 NeverCook 目录下的资产迁到生产目录」 |
| 目标在他人 Developers、`/Engine`，或必须保留原件 | `asset_duplicate` 到正式目录后逐项改（本技能） |
| 目标已有正式目录的同名副本 | 直接逐项改，不复制 |
| `/Engine` 资产 | 不能 `asset_duplicate` 进 `/Game`（`InvalidPath`）：清引用或换成工程内等价资产，换图会改外观，需美术确认 |

## 工具矩阵

| 引用形态 | 定位 | 修改 | 验证 |
| --- | --- | --- | --- |
| 材质里的材质函数节点 | `material_list_expressions` → `material_get_expression`（`MaterialFunction`、`FunctionInputs`） | `material_set_expression` `properties={"MaterialFunction": ...}`；pins 失配时 remove + add + `material_connect` 重建 | `material_get_statistics` 无 `compile_errors` |
| 材质/实例的纹理默认值 | `material_get_expression`（`Texture`、`ParameterName`） | `material_set_expression` `properties={"Texture": ...}` | 同左，重新编译 |
| MIC 贴图覆盖 | 参数覆盖读 `texture_parameter_values`（`console_python_exec`）；`material_search_parameters` 只报材质默认值 | `material_set_parameters(parameters=[{"type": "texture", "name": ..., "value": ...}])` | 再读参数值 |
| MIC 父材质 | `material_get_info` 的 `parent` | `material_set_parent` | `material_get_info` 复核 |
| Niagara 渲染器材质/网格 | `niagara_list_emitters` → `niagara_list_renderers`（`id`/`name` + `index`） | `niagara_set_renderer(path, id/name, index, material=/mesh=)` | `niagara_list_renderers` + `niagara_compile` |
| Niagara 数据接口资产（VectorField / AudioPlayer / mesh / texture，用户参数或模块输入） | `niagara_list_data_interfaces`（`source` 指出 editor_parameter / parameter_store / module_input / package）；候选资产用 `niagara_search_data_interfaces` 扫，不要信 Registry | 单个：`niagara_set_data_interface_asset`；整包：`niagara_repoint_asset`（先 `dry_run=true`） | `niagara_list_data_interfaces` 读回 + `remaining_source_references` 为 0；Emitter 资产按 `niagara_compile` 不可用，以其读回为准 |
| 蓝图组件属性 | `blueprint_get_info` 取组件名 → `blueprint_get_property target=<组件>` | `blueprint_set_property target=<组件>` | 再读属性，编译成功 |
| Widget 属性 | `widget_list_widgets` → `widget_get_property name=<控件>` | `widget_set_properties` `property`/`value` | 再读属性 + `blueprint_compile(save=false, strict=true)` |
| DataTable 行 | `datatable_get_row` | `datatable_set_rows` / `datatable_update_rows` | 再读行 |
| 静态网格材质槽 | `staticmesh_get_info` | `staticmesh_set_materials` | 再读 |

## 步骤

1. **登记三元组**：列出 `(源资产, 旧目标, 新目标)`；同一目标被多个源引用时逐个源处理，不要只改一个就断言完成。
2. **准备目标**：`asset_exists` 确认新目标存在；缺失则 `asset_duplicate`（源必须在 `/Game`）。复制后用 `asset_get_reference_report direction=dependencies` 检查副本是否仍依赖 NeverCook 资产，有则一并复制或停下报告。
3. **定位**：按类型读属性，确认旧路径确实存在**该属性**上；不能按资产名或目录位置猜测，同一资产里可能同时存在指向旧、新目标的同名节点。Niagara 引用先用 `niagara_search_data_interfaces(input_asset=<旧资产>)` 找全候选——`input_asset` 传包路径或对象路径都行；Registry 漏报 Niagara 引用（见 `unrealmcp-usage`『常见误判』），referencers 只是下界。全项目扫描（`path=/Game`，500+ 个 Niagara 资产）约十几分钟，必要时按目录分区；`candidates_truncated=true` 或 `stopped_reason=assets/time` 时结果只是观测下界。
   - Niagara System 必须遍历**全部** emitter（含 `enabled=false`）的 renderers；禁用 emitter 仍产生硬依赖，实际出现过只在禁用 emitter 中引用额外开发者 Mesh 的情况。
   - 材质：先 `asset_get_reference_report(direction=dependencies)` 确认父材质与贴图的全部开发者依赖；复制父材质和贴图到正式目录，再用 `material_set_parent` + `material_set_parameters` 改 MIC；图内直接引用的贴图用 `material_list_expressions` → `material_get_expression` → `material_set_expression`。
4. **修改**：一次改一个属性，带 `save`；读返回的 `compile_errors` / `saved`。
5. **验收**：直接读资产自身属性；材质 `material_recompile` + `material_get_statistics`，Niagara `niagara_compile`，蓝图/控件复核属性值。Asset Registry 结果滞后，**不能作为验收依据**（机制见 `unrealmcp-usage`『常见误判』）。
6. **源码管理**：若工程使用源码管理，改动会自动签出相关资产；收尾以操作前 `asset_list_dirty` 为基线，对没有实际内容变化的空签出用 `sourcecontrol_revert(unchanged_only=true)` 撤销；除非用户要求，不提交。

## 坑与要点

- `material_set_expression` 直接改 `MaterialFunction` 会绕过 `SetMaterialFunction`，pins/`FunctionInputs` 可能失配；先设函数再连 pins，必要时 remove + add 重建节点。
- Niagara 的 `niagara_set_renderer` 需要 `id` 或 `name` 指定发射器，`index` 是该发射器内的渲染器序号；改完必须 `niagara_compile`。
- Niagara 向量场/音频等数据接口引用：先用 `niagara_list_data_interfaces` 看清 `source`（`editor_parameter` / `parameter_store` / `module_input` / `package`，`fields=["*"]` 才带 `outer`）再动手；`niagara_repoint_asset` 默认就是预览（`dry_run=true`），核对 `modified` 后显式 `dry_run=false` 才写入，写完看 `remaining_source_references` 是否为 0，并用 `niagara_list_data_interfaces` 读回（Registry 漏报 Niagara 引用，不能当验收）。
- 需要新建向量场用户参数时用 `niagara_add_parameter(type="vector_field", value=<vf 资产>)`（也接受 `audio` 或 DI 类名/路径）；之后用 `niagara_set_data_interface_asset` 改指向。`niagara_list_data_interfaces` 默认只回精简字段，要多字段就传 `fields=["*"]`。
- 删除目标资产会清空 Niagara 数据接口的 raw 指针（`Field`、`SoundToPlay` 等），内存里已无可匹配路径；`niagara_repoint_asset` 会如实回 `source_resolved=false`、`modified_total=0`。改指要在删除前做，或只对软引用有效；不要指望事后修复悬空 raw 引用。
- `niagara_repoint_asset` 只改**一个资产包**内的引用；用 `niagara_search_data_interfaces` 找出的每个 System 和 Emitter 资产都要各自调用一次，Emitter 源资产和系统内嵌副本属于不同包。
- 源资产可迁移时优先 `asset_move` + `asset_fixup_redirectors`（见 `unrealmcp-rename-asset`），它能自动改写包括 Niagara 数据接口在内的全部引用，不要逐项改。
- 改完引用后对受影响的材质/实例执行 `asset_resave` + `asset_reload`：参数已指向新资产但依赖报告仍显示旧路径时，是包内残留 import；软引用（如 MIC 对 StaticMesh）可能重存后仍在且 `blocking=false`，不要反复重存。
- 资产写操作必须串行；并行 `asset_duplicate` 已实测触发 `SceneRenderTargets` 渲染线程断言并导致编辑器退出。
- 加载 Niagara 系统会生成 `/Engine/Transient` 预览 emitter，可能让后续删除/重命名受阻（见 `unrealmcp-delete-asset`）。
- 目标在 NeverCook 目录且被多个包引用时，参考引用报告的 `referencers` 列全量处理；漏改一个就仍会在 cook 报同一条告警。
- 目标资产**已不存在**（日志 `Failed to load '<path>': Can't find file`、`asset_exists=false` 且该路径无 redirector）时不要按本技能改引用：这是包内的历史残留 import，重存即可清除，按技能 `unrealmcp-clean-stale-import` 处理。

## 禁止事项

- 禁止按"资产名相同"推断引用已经改好。
- 禁止只用 Asset Registry 的结果作为验收。
- 禁止未定位到具体属性就批量覆盖，或对改不动的引用直接 force 删除源资产。
- 禁止在 PIE/Simulate 运行期间做本技能的写操作。
