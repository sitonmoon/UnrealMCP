---
name: unrealmcp-level-screenshot
description: Captures level viewport screenshots through unrealmcp level_capture with force_redraw, actor-bounds cropping and orthographic framing. Use when asked 截关卡图 / screenshot a map / capture an actor or area / compare viewport framing. Do not use for widget, skeletal mesh or animation preview captures (use widget_capture, skeletalmesh_capture or anim_sequence_capture).
---

# 关卡截图

## 适用

- 截当前编辑器关卡视口；可以整帧，也可以按演员包围盒裁剪。
- 不再使用脚本裁剪或反复试拍。

## 工具

- `level_capture(force_redraw=true, max_edge=2048, actors=[{name, level?}], padding=16)`：
  - `force_redraw` 默认 true，先重绘并 flush，避免上一帧或黑屏。
  - `actors` 把图裁剪到这些演员的投影包围盒；`padding` 是额外像素。
  - `max_edge` 默认 2048，最大 4096；PNG 落盘，结果 `path` 是文件。
  - 结果里的 `cropped` / `crop{x,y,width,height}` 可核对裁剪区域。
- `level_get_viewport` / `level_set_viewport(location, rotation, fov, ortho_zoom, ortho)`：
  - 正交视口用 `ortho_zoom`，透视用 `fov`；`ortho=true` 切顶视正交，`false` 切透视。
- `level_focus_actors(actors, padding)`：
  - 正交下按所有演员的包围盒自动拟合缩放（`padding` 默认 1.25）；
  - 透视下用 `distance` / `yaw` / `pitch` / `fov` 围绕第一个演员。

## 步骤

1. `level_get_current` 确认当前地图，`level_get_viewport` 确认 `ortho`。
2. 需要框住特定对象时，先 `level_search_actors` 拿到 actor `name`，再 `level_focus_actors`。
3. `level_capture`：
   - 整帧：不传 `actors`；
   - 目标特写：传 `actors`，`padding` 用 8–24；
   - 需要更高分辨率时用 `max_edge=2048/4096`，注意 `ImageTooLarge`。
4. 打开返回的 `path`；不要自己拼落盘目录。

## 注意

- `level_capture` 读的是视口像素；`force_redraw=false` 可能拿到上一帧。
- 正交视口 `fov` 无效，必须调 `ortho_zoom`。`level_focus_actors` 已自动处理正交缩放。
- PIE 运行时视口是 play session；需要编辑器关卡图时先 `pie_stop`。
- 截图不改关卡、不保存，也不会把关卡标脏。
