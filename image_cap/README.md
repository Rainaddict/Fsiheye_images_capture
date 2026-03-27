# dual_cam_cap

这是一个面向 **Jetson Orin 双目标定采图** 的工程化版本，当前版本重点解决三件事：

- 左右图像继续按 `PTS` 严格配对。
- `runtime.mode = 1` 时，连续保存为 **JPG**，降低持续采图的 IO 和编码压力。
- `runtime.mode = 2` 时，按一次 Enter 保存一组，仍保持 **PNG**，适合高质量标定采图。

此外，这个版本额外把每帧的 `host_mono_ns`（主机单调时间）写入元数据，便于后续做 IMU / 相机时间对齐和 rosbag 转换。

## 1. 工作模式

由 `cfg/config.json` 里的 `runtime.mode` 控制：

- `0`：只预览，不保存。
- `1`：连续采图，保存为 JPG。
- `2`：手动采图，按 Enter 保存一组 PNG。

推荐：

- 做大量连续数据采集、希望减轻磁盘压力：`mode = 1`
- 做棋盘格/标定板这种高质量稀疏采图：`mode = 2`

## 2. 保存策略

### 连续模式

连续模式下，每组通过同步检查的左右图保存为：

```text
left_xxxxxx_timestamp.jpg
right_xxxxxx_timestamp.jpg
```

JPG 质量由下面参数控制：

```json
"capture": {
    "continuous_jpeg_quality": 90
}
```

### 手动模式

手动模式下，按一次 Enter 只挂起一次保存请求，等下一组同步合格帧到来时保存为：

```text
left_xxxxxx_timestamp.png
right_xxxxxx_timestamp.png
```

PNG 压缩等级由下面参数控制：

```json
"capture": {
    "manual_png_compression": 3
}
```

## 3. 输出目录结构

```text
capture_img/
├── left/
│   ├── left_000001_20260322_142530_123.jpg   # 连续模式
│   └── left_000002_20260322_142540_567.png   # 手动模式
├── right/
│   ├── right_000001_20260322_142530_123.jpg
│   └── right_000002_20260322_142540_567.png
└── meta/
    ├── pair_000001_20260322_142530_123.json
    └── pair_000002_20260322_142540_567.json
```

元数据 JSON 中会保存：

- `capture_id`
- `timestamp`
- `host_mono_ns`
- `sync_delta_ms`
- `save_format`
- 左右相机的 `seq`、`pts_ns`、`host_mono_ns`
- 实际文件路径

## 4. 构建依赖

```bash
sudo apt-get update
sudo apt-get install -y \
    build-essential \
    cmake \
    pkg-config \
    libopencv-dev \
    nlohmann-json3-dev \
    libgstreamer1.0-dev \
    libgstreamer-plugins-base1.0-dev \
    libglib2.0-dev
```

## 5. 编译

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

## 6. 运行

默认读取 `cfg/config.json`：

```bash
./build/dual_cam_cap
```

或者指定自定义配置：

```bash
./build/dual_cam_cap /path/to/config.json
```

## 7. 关键配置示例

```json
"runtime": {
    "mode": 1
},
"capture": {
    "continuous_jpeg_quality": 90,
    "manual_png_compression": 3
}
```

- `mode = 1`：连续采图，写 JPG。
- `mode = 2`：手动采图，写 PNG。

## 8. 兼容性说明

为了兼容你之前的配置文件，这个版本仍然会读取旧字段：

```json
"png_compression": 3
```

如果配置里没有 `manual_png_compression`，程序会自动把旧字段当作手动 PNG 压缩等级使用。
