#include "config.hpp"

#include <filesystem>
#include <fstream>
#include <stdexcept>

#include <nlohmann/json.hpp>

namespace dualcam {
namespace {
using json = nlohmann::json;

CaptureMode parse_mode(const int mode_value) {
    switch (mode_value) {
        case 0:
            return CaptureMode::PreviewOnly;
        case 1:
            return CaptureMode::Continuous;
        case 2:
            return CaptureMode::Manual;
        default:
            throw std::runtime_error("runtime.mode must be 0, 1, or 2");
    }
}

template <typename T>
T require_number(const json& node, const char* key) {
    if (!node.contains(key)) {
        throw std::runtime_error(std::string("missing required key: ") + key);
    }
    return node.at(key).get<T>();
}

std::string require_string(const json& node, const char* key) {
    if (!node.contains(key)) {
        throw std::runtime_error(std::string("missing required key: ") + key);
    }
    return node.at(key).get<std::string>();
}

void validate_camera(const CameraConfig& camera, const std::string& tag) {
    if (camera.device.empty()) {
        throw std::runtime_error(tag + ".device must not be empty");
    }
    if (camera.width <= 0 || camera.height <= 0) {
        throw std::runtime_error(tag + ".width and .height must be > 0");
    }
    if (camera.appsink_max_buffers <= 0) {
        throw std::runtime_error(tag + ".appsink_max_buffers must be > 0");
    }
    if (camera.framerate_num <= 0 || camera.framerate_den <= 0) {
        throw std::runtime_error(tag + ".framerate_num and .framerate_den must be > 0");
    }
}

void validate_config(const AppConfig& cfg) {
    validate_camera(cfg.left, "camera_left");
    validate_camera(cfg.right, "camera_right");

    if (cfg.capture.output_root.empty()) {
        throw std::runtime_error("capture.output_root must not be empty");
    }
    if (cfg.capture.continuous_jpeg_quality < 1 || cfg.capture.continuous_jpeg_quality > 100) {
        throw std::runtime_error("capture.continuous_jpeg_quality must be in [1, 100]");
    }
    if (cfg.capture.manual_png_compression < 0 || cfg.capture.manual_png_compression > 9) {
        throw std::runtime_error("capture.manual_png_compression must be in [0, 9]");
    }
    if (cfg.capture.save_queue_max_size <= 0) {
        throw std::runtime_error("capture.save_queue_max_size must be > 0");
    }
    if (cfg.sync.max_delta_ms <= 0.0) {
        throw std::runtime_error("sync.max_delta_ms must be > 0");
    }
    if (cfg.runtime.queue_size < 2) {
        throw std::runtime_error("runtime.queue_size must be >= 2");
    }
    if (cfg.runtime.pull_timeout_ms <= 0) {
        throw std::runtime_error("runtime.pull_timeout_ms must be > 0");
    }
    if (cfg.runtime.preview_fps_limit <= 0) {
        throw std::runtime_error("runtime.preview_fps_limit must be > 0");
    }
    if (cfg.display.window_width <= 100 || cfg.display.window_height <= 100) {
        throw std::runtime_error("display.window_width and display.window_height are too small");
    }
    if (cfg.preview.enabled && (cfg.preview.width <= 0 || cfg.preview.height <= 0)) {
        throw std::runtime_error("preview.width and preview.height must be > 0 when preview.enabled=true");
    }
    if (cfg.platform.pipeline_backend != "jetson_orin" && cfg.platform.pipeline_backend != "generic") {
        throw std::runtime_error("platform.pipeline_backend must be 'jetson_orin' or 'generic'");
    }
}

}  // namespace

ConfigManager::ConfigManager(std::string path) : path_(std::move(path)) {}

AppConfig ConfigManager::load() const {
    std::lock_guard<std::mutex> lock(file_mutex_);

    std::ifstream ifs(path_);
    if (!ifs) {
        throw std::runtime_error("failed to open config file: " + path_);
    }

    json root;
    ifs >> root;

    AppConfig cfg;
    cfg.config_path = path_;

    const auto& left = root.at("camera_left");
    cfg.left.name = left.value("name", "left");
    cfg.left.device = require_string(left, "device");
    cfg.left.width = require_number<int>(left, "width");
    cfg.left.height = require_number<int>(left, "height");
    cfg.left.source_format = left.value("source_format", "UYVY");
    cfg.left.framerate_num = left.value("framerate_num", 30);
    cfg.left.framerate_den = left.value("framerate_den", 1);
    cfg.left.appsink_max_buffers = left.value("appsink_max_buffers", 2);
    cfg.left.io_mode = left.value("io_mode", "mmap");
    cfg.left.do_timestamp = left.value("do_timestamp", true);

    const auto& right = root.at("camera_right");
    cfg.right.name = right.value("name", "right");
    cfg.right.device = require_string(right, "device");
    cfg.right.width = require_number<int>(right, "width");
    cfg.right.height = require_number<int>(right, "height");
    cfg.right.source_format = right.value("source_format", "UYVY");
    cfg.right.framerate_num = right.value("framerate_num", 30);
    cfg.right.framerate_den = right.value("framerate_den", 1);
    cfg.right.appsink_max_buffers = right.value("appsink_max_buffers", 2);
    cfg.right.io_mode = right.value("io_mode", "mmap");
    cfg.right.do_timestamp = right.value("do_timestamp", true);

    const auto& capture = root.at("capture");
    cfg.capture.output_root = require_string(capture, "output_root");
    cfg.capture.left_subdir = capture.value("left_subdir", "left");
    cfg.capture.right_subdir = capture.value("right_subdir", "right");
    cfg.capture.metadata_subdir = capture.value("metadata_subdir", "meta");
    cfg.capture.left_prefix = capture.value("left_prefix", "left");
    cfg.capture.right_prefix = capture.value("right_prefix", "right");

    const int legacy_png_compression = capture.value("png_compression", 3);
    cfg.capture.continuous_jpeg_quality = capture.value("continuous_jpeg_quality", 90);
    cfg.capture.manual_png_compression = capture.value("manual_png_compression", legacy_png_compression);
    cfg.capture.initial_capture_id = capture.value("initial_capture_id", static_cast<std::uint64_t>(0));
    cfg.capture.last_capture_id = capture.value("last_capture_id", cfg.capture.initial_capture_id);
    cfg.capture.persist_last_capture_id = capture.value("persist_last_capture_id", true);
    cfg.capture.save_metadata_json = capture.value("save_metadata_json", true);
    cfg.capture.save_queue_max_size = capture.value("save_queue_max_size", 32);

    const auto& sync = root.at("sync");
    cfg.sync.max_delta_ms = sync.value("max_delta_ms", 5.0);
    cfg.sync.require_valid_pts = sync.value("require_valid_pts", true);
    cfg.sync.drop_unsynced_frames = sync.value("drop_unsynced_frames", true);
    cfg.sync.log_all_matches = sync.value("log_all_matches", false);
    cfg.sync.strict_monotonic_pts = sync.value("strict_monotonic_pts", true);

    const auto& display = root.at("display");
    cfg.display.window_name = display.value("window_name", "dual_cam_cap");
    cfg.display.window_width = display.value("window_width", 1600);
    cfg.display.window_height = display.value("window_height", 900);
    cfg.display.frame_gap = display.value("frame_gap", 8);
    cfg.display.status_bar_height = display.value("status_bar_height", 74);
    cfg.display.show_status_bar = display.value("show_status_bar", true);
    cfg.display.show_help_overlay = display.value("show_help_overlay", true);

    if (root.contains("preview")) {
        const auto& preview = root.at("preview");
        cfg.preview.enabled = preview.value("enabled", true);
        cfg.preview.width = preview.value("width", 960);
        cfg.preview.height = preview.value("height", 768);
        cfg.preview.use_cuda_if_available = preview.value("use_cuda_if_available", true);
    }

    if (root.contains("platform")) {
        const auto& platform = root.at("platform");
        cfg.platform.pipeline_backend = platform.value("pipeline_backend", "jetson_orin");
        cfg.platform.enable_nvvidconv = platform.value("enable_nvvidconv", true);
        cfg.platform.nvvidconv_flip_method = platform.value("nvvidconv_flip_method", 0);
        cfg.platform.use_bgrx_path = platform.value("use_bgrx_path", true);
    }

    const auto& runtime = root.at("runtime");
    cfg.runtime.mode = parse_mode(runtime.value("mode", 2));
    cfg.runtime.queue_size = runtime.value("queue_size", 8);
    cfg.runtime.pull_timeout_ms = runtime.value("pull_timeout_ms", 100);
    cfg.runtime.preview_fps_limit = runtime.value("preview_fps_limit", 30);
    cfg.runtime.stats_interval_sec = runtime.value("stats_interval_sec", 2);

    validate_config(cfg);
    return cfg;
}

void ConfigManager::persist_last_capture_id(const std::uint64_t capture_id) {
    std::lock_guard<std::mutex> lock(file_mutex_);

    std::ifstream ifs(path_);
    if (!ifs) {
        throw std::runtime_error("failed to open config file for update: " + path_);
    }

    json root;
    ifs >> root;
    ifs.close();

    root["capture"]["last_capture_id"] = capture_id;

    const auto tmp_path = path_ + ".tmp";
    {
        std::ofstream ofs(tmp_path, std::ios::trunc);
        if (!ofs) {
            throw std::runtime_error("failed to open temp config file for update: " + tmp_path);
        }
        ofs << root.dump(4) << '\n';
    }

    std::error_code ec;
    std::filesystem::rename(tmp_path, path_, ec);
    if (ec) {
        std::filesystem::remove(path_, ec);
        ec.clear();
        std::filesystem::rename(tmp_path, path_, ec);
        if (ec) {
            throw std::runtime_error("failed to replace config file: " + ec.message());
        }
    }
}

}  // namespace dualcam
