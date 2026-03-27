# Technical Logic Route

## 1. 目标拆解

本次改造有两个明确目标：

1. 连续采图模式改为保存 JPG，减小长期采集时的编码和磁盘压力。
2. 单张手动采图继续保存 PNG，保留更高质量，适合标定板/棋盘格采集。

这里的关键不是简单把扩展名从 `.png` 改成 `.jpg`，而是要把“**采图模式**”和“**保存格式**”这两个概念在工程结构里拆开，否则以后很容易出现：

- UI 显示一种模式，保存线程却按另一种格式落盘。
- 元数据记录不一致。
- 配置项越来越乱。

## 2. 设计决策

### 2.1 增加 `ImageFileFormat`

在 `common_types.hpp` 中新增：

```cpp
enum class ImageFileFormat : int {
    Png = 0,
    Jpeg = 1,
};
```

含义是：

- `CaptureMode` 决定“什么时候保存”。
- `ImageFileFormat` 决定“保存成什么文件”。

这是两个不同维度。

### 2.2 在 `CapturePair` 中显式携带保存格式

`CapturePair` 现在增加了：

```cpp
ImageFileFormat save_format = ImageFileFormat::Png;
```

这样数据流变成：

1. `DualCameraApp` 看到某一对左右帧匹配成功。
2. 根据当前 `runtime.mode` 决定这次是否要保存。
3. 如果要保存，就把 `save_format` 一起写进 `CapturePair`。
4. `ImageSaver` 只负责执行，不再重复判断业务逻辑。

这个设计比“ImageSaver 根据 mode 自己推断格式”更稳，因为保存线程就不会依赖全局运行状态。

## 3. 连续模式为什么用 JPG

连续模式下的瓶颈通常是：

- `cv::imwrite(PNG)` 的 CPU 压缩开销
- 大量无损图片造成的磁盘吞吐压力
- 保存线程堵住后，保存队列增长过快

把连续模式改成 JPG 的直接收益是：

- 单张文件更小
- 编码速度通常更快
- 保存队列更不容易爆

这不会改变左右配对逻辑，改变的只是“已经配好的帧用什么编码方式落盘”。

## 4. 手动模式为什么保留 PNG

手动模式一般用于：

- 双目标定板采图
- 棋盘格角点提取
- 需要高质量细节的稀疏抓拍

这类场景本来就不是高吞吐，PNG 更适合。于是策略定成：

- `mode = 1` -> 保存 JPG
- `mode = 2` -> 保存 PNG

## 5. 配置层怎么做兼容

原工程只有：

```json
"png_compression": 3
```

现在配置拆成：

```json
"continuous_jpeg_quality": 90,
"manual_png_compression": 3
```

但为了避免你旧配置直接失效，加载逻辑保留了兼容：

- 如果没有 `manual_png_compression`，就回退到旧的 `png_compression`

这样你手里的旧配置文件不用立刻全部重写。

## 6. `DualCameraApp` 的核心变动

真正决定保存格式的地方在：

```cpp
switch (config_.runtime.mode) {
    case CaptureMode::Continuous:
        should_save = true;
        save_format = ImageFileFormat::Jpeg;
        break;
    case CaptureMode::Manual:
        if (pending_manual_shots_ > 0) {
            should_save = true;
            save_format = ImageFileFormat::Png;
            --pending_manual_shots_;
        }
        break;
}
```

这段逻辑保证：

- 连续模式不需要按键，一旦同步成功就直接存 JPG。
- 手动模式必须先按 Enter 才挂起一次抓拍请求，然后保存 PNG。

## 7. `ImageSaver` 的核心变动

保存线程现在按 `pair.save_format` 选择：

- 扩展名
- `cv::imwrite()` 参数

对应规则：

```cpp
if (format == ImageFileFormat::Jpeg) {
    return {cv::IMWRITE_JPEG_QUALITY, config.continuous_jpeg_quality};
}
return {cv::IMWRITE_PNG_COMPRESSION, config.manual_png_compression};
```

这就把“文件名后缀”和“编码参数”一起切换了，而不是只改扩展名。

## 8. 为什么顺手加入 `host_mono_ns`

你后面明确要接 iKalibr 做 IMU 与双目相机的时间偏移和外参标定。为此，单靠图像的 `PTS` 不够；更稳的方式是让图像在采集时额外带一份主机统一时间基。

因此，这次顺手做了：

- 每帧在 `appsink` 拉到 sample 时立刻记录 `CLOCK_MONOTONIC_RAW`
- 保存到 `FramePacket.host_mono_ns`
- 配对后的图像对取左右时间中点，写入 `CapturePair.host_mono_ns`
- 最后写进 JSON

这不会影响当前使用，但能减少你后面转 rosbag 时的返工。

## 9. 为什么前一次会出语法错误

前一次给你的版本本质上不是业务逻辑错，而是代码生成时把：

```cpp
'\n'
```

写断成了两行字符字面量，导致：

- `missing terminating ' character`

这次我从原始工程重新生成，不沿用那份修改版，避免把污染继续往后带。

## 10. 这次交付物包含什么

本次交付的是一个完整工程目录，包含：

- `CMakeLists.txt`
- `include/*.hpp`
- `src/*.cpp`
- `cfg/config.json`
- `docs/*.md`

并且去掉了旧 `build/`、`build_test/` 之类容易误导的产物目录。你拿到以后直接在自己机器上重新 `cmake` 和 `make` 即可。
