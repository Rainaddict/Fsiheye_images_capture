#include "utils.hpp"

#include <chrono>
#include <ctime>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include <time.h>

namespace dualcam {

std::string now_timestamp_string() {
    using namespace std::chrono;
    const auto tp = system_clock::now();
    const auto tt = system_clock::to_time_t(tp);
    const auto ms = duration_cast<milliseconds>(tp.time_since_epoch()) % 1000;

    std::tm tm{};
    localtime_r(&tt, &tm);

    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y%m%d_%H%M%S") << '_' << std::setw(3) << std::setfill('0') << ms.count();
    return oss.str();
}

double ns_to_ms(const std::uint64_t ns) {
    return static_cast<double>(ns) / 1e6;
}

std::uint64_t steady_time_ns(const std::chrono::steady_clock::time_point tp) {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(tp.time_since_epoch()).count());
}

std::uint64_t monotonic_raw_time_ns() {
    struct timespec ts {};
    if (clock_gettime(CLOCK_MONOTONIC_RAW, &ts) != 0) {
        return 0;
    }
    return static_cast<std::uint64_t>(ts.tv_sec) * 1000000000ULL +
           static_cast<std::uint64_t>(ts.tv_nsec);
}

std::string capture_mode_to_string(const CaptureMode mode) {
    switch (mode) {
        case CaptureMode::PreviewOnly:
            return "preview_only";
        case CaptureMode::Continuous:
            return "continuous_capture";
        case CaptureMode::Manual:
            return "manual_enter_capture";
        default:
            return "unknown";
    }
}

std::string pixel_format_to_string(const PixelFormat pixel_format) {
    switch (pixel_format) {
        case PixelFormat::BGR:
            return "BGR";
        case PixelFormat::BGRX:
            return "BGRX";
        default:
            return "unknown";
    }
}

std::string image_file_format_to_string(const ImageFileFormat format) {
    switch (format) {
        case ImageFileFormat::Png:
            return "png";
        case ImageFileFormat::Jpeg:
            return "jpg";
        default:
            return "unknown";
    }
}

std::string image_file_extension(const ImageFileFormat format) {
    return image_file_format_to_string(format);
}

void ensure_directory(const std::filesystem::path& dir) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec) {
        throw std::runtime_error("failed to create directory: " + dir.string() + ", error=" + ec.message());
    }
}

cv::Size fit_size_preserve_aspect(const int src_w, const int src_h, const int max_w, const int max_h) {
    if (src_w <= 0 || src_h <= 0 || max_w <= 0 || max_h <= 0) {
        return {0, 0};
    }
    const double scale = std::min(static_cast<double>(max_w) / static_cast<double>(src_w),
                                  static_cast<double>(max_h) / static_cast<double>(src_h));
    const int out_w = std::max(1, static_cast<int>(static_cast<double>(src_w) * scale));
    const int out_h = std::max(1, static_cast<int>(static_cast<double>(src_h) * scale));
    return {out_w, out_h};
}

void log_info(const std::string& msg) {
    std::cout << "[INFO] " << msg << std::endl;
}

void log_warn(const std::string& msg) {
    std::cerr << "[WARN] " << msg << std::endl;
}

void log_error(const std::string& msg) {
    std::cerr << "[ERROR] " << msg << std::endl;
}

}  // namespace dualcam
