#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include <opencv2/core.hpp>

namespace dualcam {

enum class CaptureMode : int {
    PreviewOnly = 0,
    Continuous = 1,
    Manual = 2,
};

enum class CameraSide : int {
    Left = 0,
    Right = 1,
};

enum class PixelFormat : int {
    BGR = 0,
    BGRX = 1,
};

enum class ImageFileFormat : int {
    Png = 0,
    Jpeg = 1,
};

struct FramePacket {
    std::uint64_t seq = 0;
    std::uint64_t pts_ns = 0;
    std::uint64_t host_mono_ns = 0;
    std::chrono::steady_clock::time_point arrival_tp{};
    cv::Mat image;
    cv::Mat preview_bgr;
    std::string camera_name;
    std::string device;
    int width = 0;
    int height = 0;
    bool pts_valid = false;
    bool pts_monotonic_violation = false;
    PixelFormat pixel_format = PixelFormat::BGR;
};

struct SyncStats {
    std::uint64_t matched_pairs = 0;
    std::uint64_t rejected_pairs = 0;
    std::uint64_t left_dropped = 0;
    std::uint64_t right_dropped = 0;
    std::uint64_t saved_pairs = 0;
    std::uint64_t save_queue_dropped = 0;
    std::uint64_t invalid_pts_frames = 0;
    std::uint64_t non_monotonic_pts_frames = 0;
    double last_delta_ms = 0.0;
    double max_delta_ms = 0.0;
};

struct CapturePair {
    std::uint64_t capture_id = 0;
    std::string wallclock_timestamp;
    std::uint64_t host_mono_ns = 0;
    double sync_delta_ms = 0.0;
    ImageFileFormat save_format = ImageFileFormat::Png;
    FramePacket left;
    FramePacket right;
};

}  // namespace dualcam
