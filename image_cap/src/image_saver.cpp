#include "image_saver.hpp"

#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>
#include <opencv2/imgcodecs.hpp>
#include <opencv2/imgproc.hpp>

#include "utils.hpp"

namespace dualcam {
namespace {
using json = nlohmann::json;

std::filesystem::path make_pair_filename(const std::string& prefix,
                                         const std::uint64_t capture_id,
                                         const std::string& ts,
                                         const ImageFileFormat format) {
    std::ostringstream oss;
    oss << prefix << '_' << std::setw(6) << std::setfill('0') << capture_id << '_' << ts << '.'
        << image_file_extension(format);
    return oss.str();
}

std::filesystem::path make_meta_filename(const std::uint64_t capture_id, const std::string& ts) {
    std::ostringstream oss;
    oss << "pair_" << std::setw(6) << std::setfill('0') << capture_id << '_' << ts << ".json";
    return oss.str();
}

cv::Mat ensure_bgr_image(const FramePacket& frame) {
    if (frame.image.empty()) {
        throw std::runtime_error("empty frame image");
    }
    if (frame.pixel_format == PixelFormat::BGR) {
        return frame.image;
    }
    cv::Mat converted;
    cv::cvtColor(frame.image, converted, cv::COLOR_BGRA2BGR);
    return converted;
}

std::vector<int> make_imwrite_params(const CaptureConfig& config, const ImageFileFormat format) {
    if (format == ImageFileFormat::Jpeg) {
        return {cv::IMWRITE_JPEG_QUALITY, config.continuous_jpeg_quality};
    }
    return {cv::IMWRITE_PNG_COMPRESSION, config.manual_png_compression};
}

}  // namespace

ImageSaver::ImageSaver(CaptureConfig config)
    : config_(std::move(config)),
      left_dir_(std::filesystem::path(config_.output_root) / config_.left_subdir),
      right_dir_(std::filesystem::path(config_.output_root) / config_.right_subdir),
      meta_dir_(std::filesystem::path(config_.output_root) / config_.metadata_subdir) {
    ensure_directory(left_dir_);
    ensure_directory(right_dir_);
    if (config_.save_metadata_json) {
        ensure_directory(meta_dir_);
    }
    worker_ = std::thread(&ImageSaver::worker_loop, this);
}

ImageSaver::~ImageSaver() {
    stop();
}

bool ImageSaver::enqueue(CapturePair pair) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (static_cast<int>(queue_.size()) >= config_.save_queue_max_size) {
            return false;
        }
        queue_.push(std::move(pair));
    }
    cv_.notify_one();
    return true;
}

std::size_t ImageSaver::pending_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
}

void ImageSaver::stop() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
    }
    cv_.notify_all();

    if (worker_.joinable()) {
        worker_.join();
    }
}

void ImageSaver::worker_loop() {
    while (true) {
        CapturePair pair;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]() { return stopping_ || !queue_.empty(); });
            if (stopping_ && queue_.empty()) {
                break;
            }
            pair = std::move(queue_.front());
            queue_.pop();
        }

        try {
            save_pair(pair);
        } catch (const std::exception& e) {
            log_error(std::string("failed to save capture pair: ") + e.what());
        }
    }
}

void ImageSaver::save_pair(const CapturePair& pair) const {
    const auto left_path = left_dir_ / make_pair_filename(config_.left_prefix, pair.capture_id, pair.wallclock_timestamp,
                                                          pair.save_format);
    const auto right_path = right_dir_ /
                            make_pair_filename(config_.right_prefix, pair.capture_id, pair.wallclock_timestamp,
                                               pair.save_format);

    const std::vector<int> imwrite_params = make_imwrite_params(config_, pair.save_format);

    const cv::Mat left_bgr = ensure_bgr_image(pair.left);
    const cv::Mat right_bgr = ensure_bgr_image(pair.right);

    if (!cv::imwrite(left_path.string(), left_bgr, imwrite_params)) {
        throw std::runtime_error("failed to write left image: " + left_path.string());
    }
    if (!cv::imwrite(right_path.string(), right_bgr, imwrite_params)) {
        throw std::runtime_error("failed to write right image: " + right_path.string());
    }

    if (config_.save_metadata_json) {
        json meta;
        meta["capture_id"] = pair.capture_id;
        meta["timestamp"] = pair.wallclock_timestamp;
        meta["host_mono_ns"] = pair.host_mono_ns;
        meta["sync_delta_ms"] = pair.sync_delta_ms;
        meta["save_format"] = image_file_format_to_string(pair.save_format);
        meta["left"] = {
            {"camera_name", pair.left.camera_name},
            {"device", pair.left.device},
            {"seq", pair.left.seq},
            {"pts_ns", pair.left.pts_ns},
            {"host_mono_ns", pair.left.host_mono_ns},
            {"pts_valid", pair.left.pts_valid},
            {"pts_monotonic_violation", pair.left.pts_monotonic_violation},
            {"width", pair.left.width},
            {"height", pair.left.height},
            {"pixel_format", pixel_format_to_string(pair.left.pixel_format)},
        };
        meta["right"] = {
            {"camera_name", pair.right.camera_name},
            {"device", pair.right.device},
            {"seq", pair.right.seq},
            {"pts_ns", pair.right.pts_ns},
            {"host_mono_ns", pair.right.host_mono_ns},
            {"pts_valid", pair.right.pts_valid},
            {"pts_monotonic_violation", pair.right.pts_monotonic_violation},
            {"width", pair.right.width},
            {"height", pair.right.height},
            {"pixel_format", pixel_format_to_string(pair.right.pixel_format)},
        };
        meta["paths"] = {
            {"left_image", left_path.string()},
            {"right_image", right_path.string()},
        };

        const auto meta_path = meta_dir_ / make_meta_filename(pair.capture_id, pair.wallclock_timestamp);
        std::ofstream ofs(meta_path);
        if (!ofs) {
            throw std::runtime_error("failed to write metadata json: " + meta_path.string());
        }
        ofs << meta.dump(4) << '\n';
    }

    log_info("saved capture pair id=" + std::to_string(pair.capture_id) +
             ", save_format=" + image_file_format_to_string(pair.save_format) +
             ", sync_delta_ms=" + std::to_string(pair.sync_delta_ms));
}

}  // namespace dualcam
