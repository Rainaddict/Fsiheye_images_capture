#pragma once

#include <cstdint>
#include <mutex>
#include <string>

#include "common_types.hpp"

namespace dualcam {

struct CameraConfig {
    std::string name;
    std::string device;
    int width = 1920;
    int height = 1536;
    std::string source_format = "UYVY";
    int framerate_num = 30;
    int framerate_den = 1;
    int appsink_max_buffers = 2;
    std::string io_mode = "mmap";
    bool do_timestamp = true;
};

struct CaptureConfig {
    std::string output_root = "./capture_img";
    std::string left_subdir = "left";
    std::string right_subdir = "right";
    std::string metadata_subdir = "meta";
    std::string left_prefix = "left";
    std::string right_prefix = "right";
    int continuous_jpeg_quality = 90;
    int manual_png_compression = 3;
    std::uint64_t initial_capture_id = 0;
    std::uint64_t last_capture_id = 0;
    bool persist_last_capture_id = true;
    bool save_metadata_json = true;
    int save_queue_max_size = 32;
};

struct SyncConfig {
    double max_delta_ms = 5.0;
    bool require_valid_pts = true;
    bool drop_unsynced_frames = true;
    bool log_all_matches = false;
    bool strict_monotonic_pts = true;
};

struct DisplayConfig {
    std::string window_name = "dual_cam_cap";
    int window_width = 1600;
    int window_height = 900;
    int frame_gap = 8;
    int status_bar_height = 74;
    bool show_status_bar = true;
    bool show_help_overlay = true;
};

struct PreviewConfig {
    bool enabled = true;
    int width = 960;
    int height = 768;
    bool use_cuda_if_available = true;
};

struct PlatformConfig {
    std::string pipeline_backend = "jetson_orin";
    bool enable_nvvidconv = true;
    int nvvidconv_flip_method = 0;
    bool use_bgrx_path = true;
};

struct RuntimeConfig {
    CaptureMode mode = CaptureMode::Manual;
    int queue_size = 8;
    int pull_timeout_ms = 100;
    int preview_fps_limit = 30;
    int stats_interval_sec = 2;
};

struct AppConfig {
    std::string config_path;
    CameraConfig left;
    CameraConfig right;
    CaptureConfig capture;
    SyncConfig sync;
    DisplayConfig display;
    PreviewConfig preview;
    PlatformConfig platform;
    RuntimeConfig runtime;
};

class ConfigManager {
public:
    explicit ConfigManager(std::string path);

    AppConfig load() const;
    void persist_last_capture_id(std::uint64_t capture_id);
    const std::string& path() const noexcept { return path_; }

private:
    std::string path_;
    mutable std::mutex file_mutex_;
};

}  // namespace dualcam
