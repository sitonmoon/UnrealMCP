---
name: unrealmcp-asset-import
description: Imports source files (FBX, PNG, WAV, IES, DDS) into /Game through UnrealMCP, covering asset_import/asset_import_many, fbx_import, audio_import, texture import and reimport semantics, the default no-overwrite rule, destination-folder requirements, result verification, disposable developer-folder test fixtures and cleanup. Use when asked to 导入资产 / import a model, texture, sound or IES file into Content, or to replace an imported asset's source. Do not use for renaming, moving or deleting existing assets.
---

# 通过 MCP 导入源文件

适用：把磁盘源文件导入 `/Game`，或替换已导入资产的源文件；不改已有资产的位置与名字。

## 前置

- 目标目录必须已存在；缺失时先用 `asset_create_folder` 创建。
- 测试导入只在 `/Game/Developers/<用户名>`；夹具放系统临时目录，成功后删除测试资产与夹具。
- 导入工具负责保存；工程启用源码管理时，新增资产会标记 add、替换已有资产时会先签出。不要再手工执行源码管理的 add 或另存。

## 选择工具

| 场景 | 工具 |
| --- | --- |
| 任意单文件（导入为一个主资产） | `asset_import(file, path, replace, save)` |
| 通用批量（1-20） | `asset_import_many(items)` |
| FBX 静态网格 / 骨骼网格 / 动画 | `fbx_import(file, path, kind, ...)` |
| WAV | `audio_import(file, path, ...)` |
| 纹理新建 | `texture_import(file, path, kind=..., ...)`；`kind` 取 `texture2d` / `texture2darray` / `texturecube` / `texturelightprofile`，目标已存在时按资产类自动识别 |
| 纹理换源 | `texture_reimport(path, file=...)`，保留未传入的设置；RenderTarget 与 VolumeTexture 用 `texture_create` / `texture_set_source` 重建 |
| 其它带导入数据的资产换源 | `asset_reimport(path, file=...)` |

## 规则

- 默认不覆盖：目标已存在返回 `AssetExists`；只有用户明确要求覆盖时才传 `replace=true`。
- FBX 动画必须给 `skeleton`；多 take 写到同目录 `<path>_<AnimStack>`；主资产类型不符返回 `WrongClass`。
- 纹理换源优先 `texture_reimport`：沿用已存的压缩、LOD、采样等设置；用 `texture_import` 重建会丢设置。
- 纹理设置在导入后用 `asset_set_properties` 写；属性名是引擎名首字符小写（例见 `unrealmcp-usage`『通用资产反射与纹理』），先用 `asset_get_properties` 读真实键名。
- 导入后核对返回的 `primary`、`class`、`imported`：`imported` 含导入器额外创建的兄弟包，不能只看 `primary`。
- 按错误码处理，不盲目重试：`ImportFailed`（扩展名无工厂或工厂失败）、`SkeletonRequired`、`WrongClass`、`AssetExists`。
- 夹具：PNG/WAV 用脚本生成；DDS cubemap 用规范头；畸形 DDS 2DArray 会让编辑器崩溃，禁止作为夹具。

## 收尾

- 测试资产用 `asset_delete` 删除；只清理自己创建的路径，不碰他人 Developer 内容。
- 正式资产需要改名、移动或删除时转 `unrealmcp-rename-asset` / `unrealmcp-delete-asset`。
