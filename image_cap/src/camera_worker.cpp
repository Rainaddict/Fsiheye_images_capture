#include "camera_worker.hpp"

#include <cstring>
#include <sstream>
#include <stdexcept>
#include <utility>

#include <opencv2/core.hpp>
#include <opencv2/imgproc.hpp>

#if defined(DUALCAM_HAS_OPENCV_CUDA)
#include <opencv2/core/cuda.hpp>
#include <opencv2/cudaarithm.hpp>
#include <opencv2/cudaimgproc.hpp>
#include <opencv2/cudawarping.hpp>
#endif

#include "utils.hpp"

namespace dualcam {
namespace {

std::string gst_caps_string(const CameraConfig& config) {
    std::ostringstream oss;
    oss << "video/x-raw,format=" << config.source_format
        << ",width=" << config.width
        << ",height=" << config.height
        << ",framerate=" << config.framerate_num << '/' << config.framerate_den;
    return oss.str();
}

std::string gst_io_mode_string(const std::string& io_mode) {
    if (io_mode == "mmap") {
        return "mmap";
    }
    if (io_mode == "dmabuf") {
        return "dmabuf";
    }
    if (io_mode == "userptr") {
        return "userptr";
    }
    return "auto";
}

cv::Size compute_preview_size(const cv::Mat& src, const PreviewConfig& preview_config) {
    if (!preview_config.enabled || src.empty()) {
        return {0, 0};
    }
    return fit_size_preserve_aspect(src.cols, src.rows, preview_config.width, preview_config.height);
}

}  // namespace

CameraWorker::CameraWorker(CameraSide side,
                           CameraConfig camera_config,
                           PreviewConfig preview_config,
                           PlatformConfig platform_config,
                           const int pull_timeout_ms,
                           FrameCallback callback)
    : side_(side),
      camera_config_(std::move(camera_config)),
      preview_config_(std::move(preview_config)),
      platform_config_(std::move(platform_config)),
      pull_timeout_ms_(pull_timeout_ms),
      callback_(std::move(callback)) {
#if defined(DUALCAM_HAS_OPENCV_CUDA)
    try {
        const int device_count = cv::cuda::getCudaEnabledDeviceCount();
        cuda_preview_active_.store(preview_config_.enabled && preview_config_.use_cuda_if_available && device_count > 0);
    } catch (...) {
        cuda_preview_active_.store(false);
    }
#else
    cuda_preview_active_.store(false);
#endif
}

CameraWorker::~CameraWorker() {
    stop();
}

bool CameraWorker::start() {
    if (running_.load()) {
        return true;
    }

    GError* error = nullptr;
    const std::string desc = build_pipeline_description();
    log_info(camera_config_.name + ": pipeline=" + desc);
    pipeline_ = gst_parse_launch(desc.c_str(), &error);
    if (pipeline_ == nullptr) {
        const std::string err = error != nullptr ? error->message : "unknown parse error";
        if (error != nullptr) {
            g_error_free(error);
        }
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_ = err;
        healthy_.store(false);
        log_error(camera_config_.name + ": failed to create pipeline: " + err);
        return false;
    }

    auto* sink_element = gst_bin_get_by_name(GST_BIN(pipeline_), "sink");
    if (sink_element == nullptr || !GST_IS_APP_SINK(sink_element)) {
        if (sink_element != nullptr) {
            gst_object_unref(sink_element);
        }
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_ = "appsink named 'sink' not found";
        healthy_.store(false);
        gst_object_unref(pipeline_);
        pipeline_ = nullptr;
        return false;
    }

    appsink_ = GST_APP_SINK(sink_element);
    g_object_set(G_OBJECT(appsink_),
                 "emit-signals", FALSE,
                 "sync", FALSE,
                 "drop", TRUE,
                 "max-buffers", camera_config_.appsink_max_buffers,
                 "wait-on-eos", FALSE,
                 nullptr);

    bus_ = gst_element_get_bus(pipeline_);

    const GstStateChangeReturn ret = gst_element_set_state(pipeline_, GST_STATE_PLAYING);
    if (ret == GST_STATE_CHANGE_FAILURE) {
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_ = "failed to set pipeline to PLAYING";
        healthy_.store(false);
        gst_object_unref(bus_);
        bus_ = nullptr;
        gst_object_unref(appsink_);
        appsink_ = nullptr;
        gst_object_unref(pipeline_);
        pipeline_ = nullptr;
        return false;
    }

    running_.store(true);
    healthy_.store(true);
    worker_ = std::thread(&CameraWorker::capture_loop, this);
    log_info(camera_config_.name + ": started on " + camera_config_.device);
    return true;
}

void CameraWorker::stop() {
    running_.store(false);

    if (worker_.joinable()) {
        worker_.join();
    }

    if (pipeline_ != nullptr) {
        gst_element_set_state(pipeline_, GST_STATE_NULL);
    }

    if (bus_ != nullptr) {
        gst_object_unref(bus_);
        bus_ = nullptr;
    }
    if (appsink_ != nullptr) {
        gst_object_unref(appsink_);
        appsink_ = nullptr;
    }
    if (pipeline_ != nullptr) {
        gst_object_unref(pipeline_);
        pipeline_ = nullptr;
    }
}

std::string CameraWorker::last_error() const {
    std::lock_guard<std::mutex> lock(error_mutex_);
    return last_error_;
}

std::string CameraWorker::backend_name() const {
    if (platform_config_.pipeline_backend == "jetson_orin" && platform_config_.enable_nvvidconv) {
        return cuda_preview_active_.load() ? "jetson_orin+nvvidconv+cuda_preview" : "jetson_orin+nvvidconv";
    }
    return cuda_preview_active_.load() ? "generic+cuda_preview" : "generic";
}

std::string CameraWorker::build_pipeline_description() const {
    std::ostringstream oss;
    oss << "v4l2src device=" << camera_config_.device
        << " io-mode=" << gst_io_mode_string(camera_config_.io_mode)
        << " do-timestamp=" << (camera_config_.do_timestamp ? "true" : "false")
        << " ! " << gst_caps_string(camera_config_)
        << " ! queue leaky=downstream max-size-buffers=" << camera_config_.appsink_max_buffers
        << " max-size-bytes=0 max-size-time=0 ! ";

    if (platform_config_.pipeline_backend == "jetson_orin" && platform_config_.enable_nvvidconv) {
        oss << "nvvidconv flip-method=" << platform_config_.nvvidconv_flip_method << " ! "
            << "video/x-raw,format=BGRx"
            << ",width=" << camera_config_.width
            << ",height=" << camera_config_.height << " ! ";
        if (platform_config_.use_bgrx_path) {
            oss << "appsink name=sink";
        } else {
            oss << "videoconvert ! video/x-raw,format=BGR ! appsink name=sink";
        }
    } else {
        oss << "videoconvert n-threads=2 ! video/x-raw,format=BGR ! appsink name=sink";
    }

    return oss.str();
}

void CameraWorker::poll_bus_messages() {
    if (bus_ == nullptr) {
        return;
    }

    while (true) {
        GstMessage* msg = gst_bus_pop_filtered(
            bus_, static_cast<GstMessageType>(GST_MESSAGE_ERROR | GST_MESSAGE_EOS | GST_MESSAGE_WARNING));
        if (msg == nullptr) {
            break;
        }

        switch (GST_MESSAGE_TYPE(msg)) {
            case GST_MESSAGE_ERROR: {
                GError* err = nullptr;
                gchar* dbg = nullptr;
                gst_message_parse_error(msg, &err, &dbg);
                {
                    std::lock_guard<std::mutex> lock(error_mutex_);
                    last_error_ = err != nullptr ? err->message : "unknown GStreamer error";
                }
                log_error(camera_config_.name + ": " + last_error());
                if (dbg != nullptr) {
                    log_warn(camera_config_.name + ": debug details: " + std::string(dbg));
                }
                if (err != nullptr) {
                    g_error_free(err);
                }
                if (dbg != nullptr) {
                    g_free(dbg);
                }
                healthy_.store(false);
                running_.store(false);
                break;
            }
            case GST_MESSAGE_WARNING: {
                GError* err = nullptr;
                gchar* dbg = nullptr;
                gst_message_parse_warning(msg, &err, &dbg);
                const std::string warn = err != nullptr ? err->message : "unknown warning";
                log_warn(camera_config_.name + ": " + warn);
                if (err != nullptr) {
                    g_error_free(err);
                }
                if (dbg != nullptr) {
                    g_free(dbg);
                }
                break;
            }
            case GST_MESSAGE_EOS:
                log_warn(camera_config_.name + ": EOS received");
                healthy_.store(false);
                running_.store(false);
                break;
            default:
                break;
        }

        gst_message_unref(msg);
    }
}

bool CameraWorker::map_sample_to_frame(GstSample* sample, FramePacket& out_frame) {
    if (sample == nullptr) {
        return false;
    }

    GstCaps* caps = gst_sample_get_caps(sample);
    GstBuffer* buffer = gst_sample_get_buffer(sample);
    if (caps == nullptr || buffer == nullptr) {
        log_error(camera_config_.name + ": sample missing caps or buffer");
        return false;
    }

    GstVideoInfo info;
    if (!gst_video_info_from_caps(&info, caps)) {
        log_error(camera_config_.name + ": failed to parse video info from caps");
        return false;
    }

    const auto format = GST_VIDEO_INFO_FORMAT(&info);
    int cv_type = -1;
    PixelFormat pixel_format = PixelFormat::BGR;
    if (format == GST_VIDEO_FORMAT_BGR) {
        cv_type = CV_8UC3;
        pixel_format = PixelFormat::BGR;
    } else if (format == GST_VIDEO_FORMAT_BGRx || format == GST_VIDEO_FORMAT_BGRA) {
        cv_type = CV_8UC4;
        pixel_format = PixelFormat::BGRX;
    } else {
        std::lock_guard<std::mutex> lock(error_mutex_);
        last_error_ = "unsupported output format from appsink";
        log_error(camera_config_.name + ": unsupported appsink format");
        return false;
    }

    GstVideoFrame frame;
    if (!gst_video_frame_map(&frame, &info, buffer, GST_MAP_READ)) {
        log_error(camera_config_.name + ": failed to map video frame");
        return false;
    }

    const int width = static_cast<int>(GST_VIDEO_INFO_WIDTH(&info));
    const int height = static_cast<int>(GST_VIDEO_INFO_HEIGHT(&info));
    const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&frame, 0);
    const auto* src_ptr = static_cast<const std::uint8_t*>(GST_VIDEO_FRAME_PLANE_DATA(&frame, 0));

    cv::Mat wrapped(height, width, cv_type, const_cast<std::uint8_t*>(src_ptr), stride);
    out_frame.image = wrapped.clone();
    gst_video_frame_unmap(&frame);

    out_frame.width = width;
    out_frame.height = height;
    out_frame.pixel_format = pixel_format;
    out_frame.pts_valid = GST_BUFFER_PTS_IS_VALID(buffer);
    out_frame.pts_ns = out_frame.pts_valid ? static_cast<std::uint64_t>(GST_BUFFER_PTS(buffer)) : 0;
    return true;
}

void CameraWorker::note_pts_health(FramePacket& frame) {
    frame.pts_monotonic_violation = false;
    if (!frame.pts_valid) {
        return;
    }
    if (has_last_pts_ && frame.pts_ns < last_pts_ns_) {
        frame.pts_monotonic_violation = true;
    }
    has_last_pts_ = true;
    last_pts_ns_ = frame.pts_ns;
}

void CameraWorker::generate_preview(FramePacket& frame) {
    if (!preview_config_.enabled || frame.image.empty()) {
        return;
    }

    const cv::Size preview_size = compute_preview_size(frame.image, preview_config_);
    if (preview_size.width <= 0 || preview_size.height <= 0) {
        return;
    }

#if defined(DUALCAM_HAS_OPENCV_CUDA)
    if (cuda_preview_active_.load()) {
        try {
            cv::cuda::GpuMat gpu_src;
            gpu_src.upload(frame.image);
            cv::cuda::GpuMat gpu_small;
            cv::cuda::resize(gpu_src, gpu_small, preview_size, 0.0, 0.0, cv::INTER_AREA);
            if (frame.pixel_format == PixelFormat::BGRX) {
                cv::cuda::GpuMat gpu_bgr;
                cv::cuda::cvtColor(gpu_small, gpu_bgr, cv::COLOR_BGRA2BGR);
                gpu_bgr.download(frame.preview_bgr);
            } else {
                gpu_small.download(frame.preview_bgr);
            }
            return;
        } catch (const cv::Exception& e) {
            cuda_preview_active_.store(false);
            log_warn(camera_config_.name + ": disabling CUDA preview path after exception: " + std::string(e.what()));
        }
    }
#endif

    cv::Mat resized;
    cv::resize(frame.image, resized, preview_size, 0.0, 0.0, cv::INTER_AREA);
    if (frame.pixel_format == PixelFormat::BGRX) {
        cv::cvtColor(resized, frame.preview_bgr, cv::COLOR_BGRA2BGR);
    } else {
        frame.preview_bgr = std::move(resized);
    }
}

void CameraWorker::capture_loop() {
    while (running_.load()) {
        poll_bus_messages();
        if (!running_.load()) {
            break;
        }

        GstSample* sample = gst_app_sink_try_pull_sample(
            appsink_, static_cast<GstClockTime>(pull_timeout_ms_) * GST_MSECOND);
        if (sample == nullptr) {
            continue;
        }

        const std::uint64_t host_mono_ns = monotonic_raw_time_ns();

        FramePacket frame;
        if (!map_sample_to_frame(sample, frame)) {
            gst_sample_unref(sample);
            healthy_.store(false);
            running_.store(false);
            break;
        }
        gst_sample_unref(sample);

        frame.seq = ++seq_counter_;
        frame.host_mono_ns = host_mono_ns;
        frame.arrival_tp = std::chrono::steady_clock::now();
        frame.camera_name = camera_config_.name;
        frame.device = camera_config_.device;
        note_pts_health(frame);
        generate_preview(frame);

        if (last_frame_tp_.time_since_epoch().count() != 0) {
            const auto dt_ms =
                std::chrono::duration_cast<std::chrono::milliseconds>(frame.arrival_tp - last_frame_tp_).count();
            if (dt_ms > 0) {
                current_fps_.store(1000.0 / static_cast<double>(dt_ms));
            }
        }
        last_frame_tp_ = frame.arrival_tp;

        callback_(side_, std::move(frame));
    }
}

}  // namespace dualcam
