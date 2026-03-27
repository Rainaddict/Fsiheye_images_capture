#pragma once

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <string>

#include <opencv2/core.hpp>

#include "common_types.hpp"

namespace dualcam {

std::string now_timestamp_string();
double ns_to_ms(std::uint64_t ns);
std::uint64_t steady_time_ns(std::chrono::steady_clock::time_point tp);
std::uint64_t monotonic_raw_time_ns();
std::string capture_mode_to_string(CaptureMode mode);
std::string pixel_format_to_string(PixelFormat pixel_format);
std::string image_file_format_to_string(ImageFileFormat format);
std::string image_file_extension(ImageFileFormat format);
void ensure_directory(const std::filesystem::path& dir);
cv::Size fit_size_preserve_aspect(int src_w, int src_h, int max_w, int max_h);
void log_info(const std::string& msg);
void log_warn(const std::string& msg);
void log_error(const std::string& msg);

}  // namespace dualcam
