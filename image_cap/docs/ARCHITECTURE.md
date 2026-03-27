# Architecture

## 1. 总体结构

程序由 5 个核心模块组成：

- `ConfigManager`
  - 读取 `cfg/config.json`
  - 校验配置
  - 保存最新 `last_capture_id`

- `CameraWorker`
  - 每个相机一个独立线程
  - 创建 GStreamer pipeline
  - 从 `appsink` 拉帧
  - 保留原始图像 `FramePacket.image`
  - 生成预览图 `FramePacket.preview_bgr`
  - 记录 `PTS` 和 `host_mono_ns`

- `DualCameraApp`
  - 维护左右待配对队列
  - 依据 `PTS` 做同步配对
  - 根据运行模式决定是否保存
  - 决定本次保存格式：连续模式 `JPG`，手动模式 `PNG`

- `ImageSaver`
  - 后台线程异步落盘
  - 根据 `CapturePair.save_format` 选择编码器参数
  - 保存元数据 JSON

- `Renderer`
  - 拼接左右预览画面
  - 绘制状态栏和帮助信息

## 2. 数据流

```text
left camera  -> CameraWorker(left)  -> left queue  ->
                                              \
                                               -> DualCameraApp -> ImageSaver
                                              /
right camera -> CameraWorker(right) -> right queue ->

DualCameraApp -> Renderer -> one OpenCV window
```

## 3. 保存格式的决策逻辑

保存格式不再由 `ImageSaver` 自己猜，而是在 `DualCameraApp::handle_matched_pair_locked()` 中，在生成 `CapturePair` 时显式写入：

- `CaptureMode::Continuous` -> `ImageFileFormat::Jpeg`
- `CaptureMode::Manual` -> `ImageFileFormat::Png`

这样做的好处是：

1. 保存线程只负责执行，不参与业务判断。
2. 后面如果再加“定时抓拍”“外部触发抓拍”，可以继续扩展格式策略。
3. 元数据里能明确记录这一次采图到底是以什么格式落盘的。

## 4. 时间信息设计

每帧会同时保存两类时间：

- `pts_ns`
  - 来自 GStreamer buffer 的时间戳
  - 用于左右相机同步配对

- `host_mono_ns`
  - 在主机上刚拉到 sample 时记录的 `CLOCK_MONOTONIC_RAW`
  - 用于后续与 IMU 数据做共同时间基对齐

`CapturePair.host_mono_ns` 定义为左右帧主机时间戳的中点。

## 5. 为什么连续模式改成 JPG

连续模式主要瓶颈不是采集本身，而是编码和磁盘写入。

PNG 是无损压缩，但 CPU 和 IO 压力通常更大；JPG 是有损压缩，但连续采集时更有利于维持吞吐。对后续像 iKalibr 这类 targetless 标定流程，连续运动数据通常更关注时间连续性和纹理跟踪，适度 JPG 压缩一般比“系统因 PNG 写盘而掉帧”更划算。

## 6. 为什么手动模式保留 PNG

手动模式通常用于：

- 棋盘格标定
- 双目标定板采图
- 需要精细边缘和角点的离线处理

这类场景单次保存频率低，但更关心单张质量，所以继续保持 PNG 更合理。
