# Config Reference

配置文件路径：`cfg/config.json`

## camera_left / camera_right

### name
相机名称，仅用于日志和元数据。

### device
设备路径，例如：

```json
"device": "/dev/video0"
```

### width / height
采图原始分辨率。

### source_format
输入像素格式，例如：

```json
"source_format": "UYVY"
```

### framerate_num / framerate_den
帧率分数形式，例如 `30/1`。

### appsink_max_buffers
`appsink` 最大缓冲帧数，建议保持较小。

### io_mode
常见可选：

- `mmap`
- `dmabuf`
- `userptr`

### do_timestamp
是否让 `v4l2src` 打时间戳。

## capture

### output_root
输出根目录。

### left_subdir / right_subdir / metadata_subdir
左右图和元数据的子目录名。

### left_prefix / right_prefix
输出文件名前缀。

### continuous_jpeg_quality
连续模式 JPG 质量，范围 `[1, 100]`。

### manual_png_compression
手动模式 PNG 压缩等级，范围 `[0, 9]`。

### png_compression
旧字段，仅用于向后兼容。如果没写 `manual_png_compression`，会把这个旧值当作手动 PNG 压缩等级。

### initial_capture_id
当不持久化编号时的起始编号。

### last_capture_id
最近一次保存的编号，程序运行时会自动更新。

### persist_last_capture_id
是否回写 `config.json`。

### save_metadata_json
是否保存配套元数据 JSON。

### save_queue_max_size
后台保存队列上限。

## sync

### max_delta_ms
左右两帧允许的最大时间差，单位毫秒。

### require_valid_pts
是否要求左右帧都带有效 `PTS`。

### drop_unsynced_frames
当两路不同步时，是否主动丢弃更旧的一帧。

### log_all_matches
是否打印所有同步成功日志。

### strict_monotonic_pts
是否要求每路 `PTS` 严格单调递增。

## display

### window_name
窗口名称。

### window_width / window_height
程序启动时初始窗口大小。

### frame_gap
左右图之间的间隔。

### status_bar_height
底部状态栏高度。

### show_status_bar
是否显示状态栏。

### show_help_overlay
是否显示快捷键帮助。

## preview

### enabled
是否启用预览图生成。

### width / height
单路预览图最大尺寸。

### use_cuda_if_available
若 OpenCV CUDA 模块可用，预览缩放优先走 CUDA。

## platform

### pipeline_backend
可选值：

- `jetson_orin`
- `generic`

### enable_nvvidconv
是否启用 `nvvidconv`。

### nvvidconv_flip_method
Jetson `nvvidconv` 的翻转参数。

### use_bgrx_path
Jetson 路径是否输出 `BGRx`。

## runtime

### mode
运行模式：

- `0`：只预览
- `1`：连续采图，保存 JPG
- `2`：按 Enter 抓一组，保存 PNG

### queue_size
左右待配对队列上限。

### pull_timeout_ms
采集线程从 `appsink` 拉帧的超时时间。

### preview_fps_limit
GUI 刷新上限。

### stats_interval_sec
终端统计打印间隔。
