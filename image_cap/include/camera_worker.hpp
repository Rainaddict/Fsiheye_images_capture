#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

#include <gst/app/gstappsink.h>
#include <gst/gst.h>
#include <gst/video/video.h>

#include "common_types.hpp"
#include "config.hpp"

namespace dualcam {

class CameraWorker {
public:
    using FrameCallback = std::function<void(CameraSide, FramePacket)>;

    CameraWorker(CameraSide side,
                 CameraConfig camera_config,
                 PreviewConfig preview_config,
                 PlatformConfig platform_config,
                 int pull_timeout_ms,
                 FrameCallback callback);
    ~CameraWorker();

    CameraWorker(const CameraWorker&) = delete;
    CameraWorker& operator=(const CameraWorker&) = delete;

    bool start();
    void stop();

    bool healthy() const noexcept { return healthy_.load(); }
    double current_fps() const noexcept { return current_fps_.load(); }
    std::string last_error() const;
    std::string backend_name() const;
    bool uses_cuda_preview() const noexcept { return cuda_preview_active_.load(); }

private:
    std::string build_pipeline_description() const;
    void capture_loop();
    void poll_bus_messages();
    bool map_sample_to_frame(GstSample* sample, FramePacket& out_frame);
    void generate_preview(FramePacket& frame);
    void note_pts_health(FramePacket& frame);

    CameraSide side_;
    CameraConfig camera_config_;
    PreviewConfig preview_config_;
    PlatformConfig platform_config_;
    int pull_timeout_ms_;
    FrameCallback callback_;

    GstElement* pipeline_ = nullptr;
    GstAppSink* appsink_ = nullptr;
    GstBus* bus_ = nullptr;

    std::thread worker_;
    std::atomic<bool> running_{false};
    std::atomic<bool> healthy_{false};
    std::atomic<double> current_fps_{0.0};
    std::atomic<bool> cuda_preview_active_{false};

    mutable std::mutex error_mutex_;
    std::string last_error_;

    std::uint64_t seq_counter_ = 0;
    std::chrono::steady_clock::time_point last_frame_tp_{};
    bool has_last_pts_ = false;
    std::uint64_t last_pts_ns_ = 0;
};

}  // namespace dualcam
