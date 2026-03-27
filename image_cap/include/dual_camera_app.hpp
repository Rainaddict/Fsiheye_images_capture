#pragma once

#include <deque>
#include <mutex>
#include <optional>

#include "camera_worker.hpp"
#include "config.hpp"
#include "image_saver.hpp"
#include "renderer.hpp"

namespace dualcam {

class DualCameraApp {
public:
    explicit DualCameraApp(std::string config_path);
    int run();

private:
    void on_frame(CameraSide side, FramePacket frame);
    void process_pairs_locked();
    void handle_matched_pair_locked(const FramePacket& left, const FramePacket& right, double delta_ms);
    void drop_front_locked(CameraSide side, const std::string& reason);
    RenderState snapshot_render_state() const;
    void print_periodic_stats();

    ConfigManager config_manager_;
    AppConfig config_{};

    mutable std::mutex mutex_;
    std::deque<FramePacket> left_queue_;
    std::deque<FramePacket> right_queue_;
    std::optional<FramePacket> latest_left_;
    std::optional<FramePacket> latest_right_;
    SyncStats stats_{};
    std::uint64_t pending_manual_shots_ = 0;
    std::uint64_t next_capture_id_ = 0;
    std::uint64_t capture_id_to_persist_ = 0;
    std::uint64_t last_persisted_capture_id_ = 0;

    std::optional<CameraWorker> left_worker_;
    std::optional<CameraWorker> right_worker_;
    std::optional<ImageSaver> saver_;
    std::optional<Renderer> renderer_;

    std::chrono::steady_clock::time_point last_stats_print_tp_{};
};

}  // namespace dualcam
