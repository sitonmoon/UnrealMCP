---
name: unrealmcp-perf-profile
description: Runs an end-to-end performance profiling pass with UnrealMCP perf tools - baseline capture under PIE, marker phases, hitch and CSV column drill-down, memreport/world/asset/level memory, report save/compare with regression thresholds, optional .utrace/.ue4stats captures, and HTML reports. Use when asked to 性能剖析 / profile the game / find hitches or memory growth / compare performance before and after a change. Do not use for general asset inspection.
---

# 性能剖析工作流

范围：用 `perf` 命名空间的 UnrealMCP 工具完成一次可复现的剖析与前后对比。只覆盖编辑器/PIE；`perf_*` 采集不到独立打包运行的真机/设备数据。工具参数与调用契约以 `unrealmcp-usage` 为准。

## 1. 准备

- 编辑器需运行；游戏数值要在 PIE 下采集，编辑器空闲帧只用于连通性检查。
- 不确定 PIE 状态时用 `pie_get_status`；需要自动起停时直接用 `perf_pie_profile`（只在它自己启动 PIE 时才停止）。
- 采集前先 `asset_list_dirty` 记录基线，结束后再确认不增加。

## 2. 基线

快速看现场：`perf_snapshot`（mode/timing/memory/uobject_count）。

一次拿到完整基线：

```
perf_pie_profile(
  duration_seconds=10, warmup_seconds=2,
  settle_mode="auto", settle_max_seconds=15,
  include_csv=True, include_memreport=True,
  include_world_stats=True, include_asset_memory=True,
  include_series=True, series_points=200,
  save_as="baseline_<tag>"
)
```

- 要剖析指定地图时传 `map="/Game/Maps/..."`：会先检查当前地图无脏包、打开目标图、剖析后恢复原图；PIE 已在其它图运行时拒绝切图。
- `settle_mode="auto"` 会等帧时间连续 3 个样本稳定（2ms 或 15%）再开始；`settle_seconds` 只在 fixed 模式生效。
- 需要深挖时再加 `include_trace=True, trace_channels="cpu,gpu,frame,bookmark"` 与/或 `include_stat_file=True`；这两类文件较大，默认关闭。
- 报告包含 snapshot/capture/csv/memreport/world/assets，并落盘到 `Saved/Profiling/Reports/<name>.json`（`Saved` 指工程目录下的 `Saved`）。
- `perf_world_stats(max_actors, max_seconds, refresh=false)` 有 5 秒快照：翻页复用快照（`snapshot_cached`/`snapshot_age_ms`），要新数据传 `refresh=true`。
- `stats_summary(include_editor=true)` 的编辑器日志读取也受 `max_seconds` 约束；结果带 `editor_stopped_reason`，为 `time` 时本次统计不完整。
- CSV 采集链路：需要与采样同窗口时用 `perf_capture(csv=true)` 或 `perf_pie_profile(include_csv=true)`；独立 CSV 用 `perf_csv_start`（`capturing=true` 只表示命令被接受，`start_pending=true` 时尚未生效）→ 用 `perf_capture_status` 的 `csv.capturing` 确认已开始 → `perf_csv_stop` → 等 `csv.writing=false` 再读文件或比较。

## 3. 阶段归因

采集期间在关键节点调用 `perf_marker(name)`（只允许字母数字下划线）：

1. `perf_capture_start(...)` → 若干 `perf_marker` → `perf_capture_stop`。
2. `perf_capture_phases(max_phases=20, stop=false)`：每阶段帧分位、fps、hitch、线程 p95；采集仍在运行时返回 `CaptureRunning`，需显式传 `stop=true`。
3. 同时开了 CSV 时用 `perf_csv_phases(csv_file, frame_offset=...)`：阶段 × 渲染列归因（该工具要求采样采集已停止；仍在运行时返回 `CaptureRunning`，需显式 `stop=true`）。
   - CSV 与采样器帧计数可能差几帧；先默认 0，必要时用 `perf_hitch_columns` 的自动对齐观察 `align_delta`，再回填 `frame_offset`。

## 4. 卡顿定位

- `perf_hitch_context(max_hitches=5, radius_frames=5)`：hitch 前后原始帧与线程耗时。
- `perf_hitch_columns(csv_file, align_radius=8)`：把 hitch 帧对齐到 CSV，按 `value/p50` 排出异常列。
- `perf_capture_series(offset, limit, fields=[...])`：需要逐帧看时再分页读取，不要一次拉全量。
- `perf_log_summary(severity="warning", last_minutes=...)` 或 `log_search(time_from=window.start_local)`：把卡顿窗口和引擎日志对齐。

## 5. 内存

- `perf_memreport_capture(full=True)` + `perf_memreport_summary`：进程/对象/RHI/纹理组与额外分段；文件在引擎释放前不可读，`writing=true` 时重试。CSV 同理：`csv.writing=false` 之前不读、不删；`stat_file.recording` 未转 false 前不要动 `.ue4stats`。
- `perf_asset_memory(class_filter="", max_assets=50000, max_seconds=15)`：按资产/类/目录的内存与磁盘占用；大工程务必给预算。结果有 5 秒快照（键含 `class_filter|max_assets|max_seconds`），翻页复用并返回 `snapshot_cached`/`snapshot_age_ms`；要新数据改预算参数。
- `perf_level_memory(max_depth=1, max_dependencies=5000, max_scan_seconds=3)`：先按关卡依赖求并集，再只统计可达包（`scan_scope=level_dependencies`、`sized_packages`）；`max_objects`/`max_scan_seconds`/`max_seconds` 是三个独立预算；共享资产会在多个关卡重复计数。
- `perf_memory_watch(duration_seconds=30, interval_ms=500)`：看内存与 UObject 是否持续增长（泄漏趋势）。

## 6. 改动后对比

1. 保存改动后的报告：`perf_pie_profile(..., save_as="opt_<tag>")`。
2. 阈值判定：

```
perf_report_compare(
  baseline_prefix="baseline_", current="",
  max_p95_regression_pct=5, max_hitch_increase=0, max_memory_increase_mb=10
)
```

`current` 为空取最新报告，`baseline` 为空取最新匹配前缀且非 current 的报告；结果给 `verdict`、`violations` 与逐项 delta。

- 单次噪声大时先用 `perf_profile_repeat(repeat=3, duration_seconds=5)` 看中位数与 trend。
- 想直接比较原始文件时用 `perf_memreport_compare` / `perf_csv_compare`。
- `perf_report_insights(name)` 给出规则化结论（主因线程、hitch 阶段、内存 Top 等），只作线索，需用下钻工具确认。
- 需要人工查看时用 `perf_report_html(name)` 生成静态 HTML；报告含 `series` 时会画帧时间 SVG（含 p95、marker、hitch 标记）。
- 报告积累后用 `perf_reports_prune(keep=N, prefix="baseline_", dry_run=true)` 先预览再删除；`perf_report_list(include_metadata=false)` 可只列文件、不解析报告体。
- 新报告会在同目录写 `<name>.meta.json` sidecar；旧报告首次被 `perf_report_list` 列出时解析一次并回填（结果里的 `indexed` 计数）。自定义扫描 `Saved/Profiling/Reports/*.json` 时必须排除 `.meta.json`，否则会把 sidecar 当报告。
- `perf_report_compare` / `perf_report_html` / `perf_report_insights` 找不到报告时返回 `ReportUnavailable`；`details.requested` 是请求名，`details.candidates` 给最多 5 个现有报告名。

## 7. 深挖与清理

- `.utrace` 用 Unreal Insights 打开（`UnrealInsights.exe` 通常位于引擎 `Binaries/Win64`，不存在时需由用户按所用引擎版本自行构建），`.ue4stats` 用编辑器 Profiler 打开；MCP 不解析两者。
- Trace 生命周期（4.27）：每个编辑器进程只能产生一个 trace 文件；已连接时 `Trace.Start` 失败但命令仍返回 handled，工具以“是否出现新文件”判定，失败返回 `TraceAlreadyRunning`。`Trace.Stop` 只停用通道，文件到编辑器退出才 finalize，`writing` 保持 true；删除/分析前先经 `editor_quit` 优雅关闭编辑器，再由用户自行重新启动，不要强删。
- 切图剖析：切图前确认无脏包且 PIE 非 active；PIE 结束后等 `pie_get_status` 非 active（`fully_stopped`）再还原地图。临时图的删除与 GC 等待顺序以 `unrealmcp-level-edit` 为准。
- 测试产生的 CSV/memreport/utrace/report 都在 `Saved/Profiling`，属本机临时产物；不要提交到版本库。

## 常见误判

- `gpu_available=false` 在当前编辑器/RHI 下是常态；`include_gpu` 只保证尝试采样，不保证有数据。
- `perf_stat_group` / `include_gpu` 会改变编辑器 stat 显示；探查用 `restore_previous=true`，按 `previous_enabled`/`restored` 恢复，不要反向覆盖用户中途的改动。PIE 与编辑器使用不同 viewport client。
- `perf_csv_phases` 不会停止采集：它要求采样采集已停止，仍在运行时返回 `CaptureRunning`，需显式 `stop=true`。`perf_capture_stop` 只停止采样采集，不影响已启动的 CSV；CSV 仍需 `perf_csv_stop`。
- PIE 结束后的地图/资产清理顺序见 `unrealmcp-level-edit`。`perf_pie_profile` 已等待 `fully_stopped` 再还原地图，但测试脚本删资产前仍应遵守该技能的等待规则。
- 报告对比里的资产与类只覆盖各自保存的 Top 行，不代表全量差异。
- 编辑器空闲帧的 p95 不能当作游戏帧时间；务必在 PIE 下取数。
