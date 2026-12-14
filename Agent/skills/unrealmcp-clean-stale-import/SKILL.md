---
name: unrealmcp-clean-stale-import
description: 排查并清理资产包内残留的失效贴图/资产引用（日志 Failed to load '<path>': Can't find file），通过重存资产清除历史 import，不改图节点与参数。Use when a material or material instance keeps logging Can't find file for an asset that does not exist, when the referenced path has no redirector, or when Asset Registry reports a dangling dependency.
---

# 清理失效资产引用（残留 import）

材质（Material / Material Instance Constant）包内常残留指向已不存在路径的历史 import：每次加载都刷 `Failed to load '<path>': Can't find file`，但图节点与参数本身正常。本技能只处理「引用目标已不存在」的残留，不负责把引用改到新目标（那是 `unrealmcp-repoint-references`）。

## 症状与判定

- 日志形如 `LogLinker: Warning: [AssetLog] .../M_Xxx.uasset: Failed to load '/Game/...': Can't find file.`，同一个包每次加载重复 2~4 条。
- `asset_exists` 目标路径 `exists=false`，且该路径没有任何 redirector。
- `asset_get_reference_report(direction=dependencies)` 的依赖列表里出现 `object_path` 为空串的条目。
- 图的贴图参数（`texture_parameter_values`、表达式 `Texture`）都指向有效资产，说明不是断链，而是残留 import。

## 前置条件

- 编辑器运行、非 PIE/Simulate：`asset_resave` / `asset_reload` 在 PIE 期间返回 `EditorInPlay`。需要停止 PIE 时先征得用户同意，停后等 `pie_get_status` 显示非 active 再继续。
- 只处理自己可签出的资产；使用源码管理时，被他人独占签出（exclusive）的文件必须先等对方释放。

## 定位

1. 确认真实资产位置：`asset_search(name="<资产名>")`；使用源码管理时，可用 `sourcecontrol_get_history` 确认失效路径从未入库（排除移动/删除）。
2. 判定归属包：分别 `asset_reload` 父材质与具体 MIC。
   - 父材质重载无警告、MIC 重载稳定复现，说明 import 在该 MIC 包内。
   - 反之则沿父链继续排查。
3. 全项目找引用方（编辑器 Python，经 `console_python_exec`，比逐资产遍历快得多）：

```python
import unreal
ar = unreal.AssetRegistryHelpers.get_asset_registry()
opt = unreal.AssetRegistryDependencyOptions(True, True, False, False, False)
refs = [str(r) for r in ar.get_referencers(unreal.Name("/Game/.../失效包路径"), opt)]
```

返回的是 package 名。需要区分 hard/soft 时，分别用只含 hard 或只含 soft 的 `AssetRegistryDependencyOptions` 再对每个引用方取 `get_dependencies` 交叉验证。

## 修复

先分叉判断：目标资产是**误删**还是**有意删除**。

- 误删：从版本库历史恢复文件（工程使用源码管理时），恢复后让编辑器重新登记（`console_python_exec` 调 `unreal.AssetRegistryHelpers.get_asset_registry().scan_paths_synchronous([...], True)`）并 `asset_reload` 引用方资产，不需要重存。
- 有意删除：清掉引用方对它的引用（Widget `brush.resourceObject` 置空、资产属性改指向等），编译保存后重载引用方确认日志不再出现。

残留 import（引用的包已不存在、但资产自身属性已不指向它）按下面重存处理：

1. `asset_resave` 会先签出再保存；如需手动签出，用 `sourcecontrol_checkout`。
2. `asset_resave(paths=[...])`（每批 ≤20）；大规模批量时可在编辑器内用 `unreal.EditorAssetLibrary.save_asset(path)` 循环保存，逐项统计失败。
3. `asset_reload` 目标后 `log_search` 查 `Failed to load`：无新增即修复完成。
4. 改引用后出现「参数已指向新资产、依赖报告仍显示旧路径」时，同样按残留 import 处理：`asset_resave` + `asset_reload` 后再查；软引用（如 MIC 对 StaticMesh）可能长期残留且 `blocking=false`，不要反复重存。

重存会重写 import 表，残留引用自然消失；不需要改图、不需要换贴图。但 **Material 与 MIC 的重存效果不同**：MIC 用 `asset_resave` 即可；父材质（Material）只 resave 往往清不掉，日志仍会 `Failed to load`，需要 `material_recompile(path=<Material>, save=true)` 重建引用表，再 `asset_reload` 验证。实测某批 16 个引用方中 11 个 MIC/材质 resave 即清，5 个父材质必须 recompile。

## 验收

- **以日志为准**：`asset_reload` 指定包后 `Failed to load` 不再出现。查日志必须按操作时间点切窗口（`log_search` 的 `time_from`，或按重载前后分段统计）；直接取"最近 N 分钟条数"会把重存前的旧记录算进来，误判成没修好。
- Asset Registry 在保存后会滞后更新，可能仍显示旧依赖；不能作为唯一验收依据，也不能因为 Registry 未更新就重复重存。
- 反向也成立：Registry 列出的引用方必须抽样真实加载确认，不能只信 Registry。

## 批量与坑

- 独占签出：签出失败（被他人独占）的文件先收集跳过，最后统一列出待办，等他人释放后补做。
- 不修改 `/Game/Developers/<他人>` 下的资产，即使它在引用方列表里。
- 目标是"空壳包"（文件存在但只有 Package 元数据、`asset_exists=false`、无引用方）时不属本技能范围：`asset_delete` 会返回 `AssetNotFound`，处置见技能 `unrealmcp-delete-asset`『无资产对象的空壳包』。
- 在 PowerShell 里用 `Set-Content` 写文本文件默认是 UTF-16LE，用 Python 读取时用 `rb` + decode，避免空匹配。
- 保存后核对 `asset_list_dirty`（应回到操作前基线）；使用源码管理时，`sourcecontrol_get_opened` 列出的文件里没有实际内容变化的空签出，用 `sourcecontrol_revert(unchanged_only=true)` 撤销。
- `material_search_parameters` 只报材质默认值、不报 MIC 覆盖值；MIC 的覆盖贴图用 `console_python_exec` 读 `texture_parameter_values`。

## 相关技能

- 把引用改到新目标：`unrealmcp-repoint-references`
- 删除资产前的引用判定：`unrealmcp-delete-asset`
- 工具调用契约与 Registry 滞后的机制说明：`unrealmcp-usage`
