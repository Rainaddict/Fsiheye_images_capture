#include "dual_camera_app.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <utility>

#include <opencv2/highgui.hpp>

#include "utils.hpp"

namespace dualcam {

DualCameraApp::DualCameraApp(std::string config_path)
    : config_manager_(std::move(config_path)) {}

void DualCameraApp::on_frame(CameraSide side, FramePacket frame) {
    std::lock_guard<std::mutex> lock(mutex_);

    if (!frame.pts_valid) {
        ++stats_.invalid_pts_frames;
    }
    if (frame.pts_monotonic_violation) {
        ++stats_.non_monotonic_pts_frames;
    }

    auto& queue = (side == CameraSide::Left) ? left_queue_ : right_queue_;
    auto& latest = (side == CameraSide::Left) ? latest_left_ : latest_right_;

    latest = frame;
    queue.push_back(std::move(frame));
    while (static_cast<int>(queue.size()) > config_.runtime.queue_size) {
        queue.pop_front();
        if (side == CameraSide::Left) {
            ++stats_.left_dropped;
        } else {
            ++stats_.right_dropped;
        }
    }

    process_pairs_locked();
}

void DualCameraApp::drop_front_locked(const CameraSide side, const std::string& reason) {
    auto& queue = (side == CameraSide::Left) ? left_queue_ : right_queue_;
    if (queue.empty()) {
        return;
    }

    const auto frame = queue.front();
    queue.pop_front();

    if (side == CameraSide::Left) {
        ++stats_.left_dropped;
    } else {
        ++stats_.right_dropped;
    }
    ++stats_.rejected_pairs;

    log_warn("drop unsynced frame side=" + std::string(side == CameraSide::Left ? "left" : "right") +
             ", seq=" + std::to_string(frame.seq) + ", reason=" + reason);
}

void DualCameraApp::handle_matched_pair_locked(const FramePacket& left,
                                               const FramePacket& right,
                                               const double delta_ms) {
    ++stats_.matched_pairs;
    stats_.last_delta_ms = delta_ms;
    stats_.max_delta_ms = std::max(stats_.max_delta_ms, delta_ms);

    if (config_.sync.log_all_matches) {
        log_info("matched frame pair left_seq=" + std::to_string(left.seq) +
                 ", right_seq=" + std::to_string(right.seq) +
                 ", delta_ms=" + std::to_string(delta_ms));
    }

    bool should_save = false;
    ImageFileFormat save_format = ImageFileFormat::Png;
    switch (config_.runtime.mode) {
        case CaptureMode::PreviewOnly:
            should_save = false;
            break;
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
        default:
            break;
    }

    if (!should_save) {
        return;
    }

    CapturePair pair;
    pair.capture_id = next_capture_id_++;
    pair.wallclock_timestamp = now_timestamp_string();
    pair.host_mono_ns = (left.host_mono_ns != 0 && right.host_mono_ns != 0)
                            ? ((left.host_mono_ns + right.host_mono_ns) / 2ULL)
                            : 0;
    pair.sync_delta_ms = delta_ms;
    pair.save_format = save_format;
    pair.left = left;
    pair.right = right;

    if (!saver_->enqueue(std::move(pair))) {
        ++stats_.save_queue_dropped;
        log_warn("image saver queue full; dropping capture request");
        return;
    }

    ++stats_.saved_pairs;
    capture_id_to_persist_ = next_capture_id_ - 1;
}

void DualCameraApp::process_pairs_locked() {
    while (!left_queue_.empty() && !right_queue_.empty()) {
        const FramePacket& left = left_queue_.front();
        const FramePacket& right = right_queue_.front();

        if (config_.sync.require_valid_pts && (!left.pts_valid || !right.pts_valid)) {
            if (!left.pts_valid) {
                drop_front_locked(CameraSide::Left, "left frame has no valid PTS");
            }
            if (!right.pts_valid) {
                drop_front_locked(CameraSide::Right, "right frame has no valid PTS");
            }
            continue;
        }

        if (config_.sync.strict_monotonic_pts && (left.pts_monotonic_violation || right.pts_monotonic_violation)) {
            if (left.pts_monotonic_violation) {
                drop_front_locked(CameraSide::Left, "left frame PTS is non-monotonic");
            }
            if (right.pts_monotonic_violation) {
                drop_front_locked(CameraSide::Right, "right frame PTS is non-monotonic");
            }
            continue;
        }

        const auto delta_ns = (left.pts_ns >= right.pts_ns) ? (left.pts_ns - right.pts_ns) : (right.pts_ns - left.pts_ns);
        const double delta_ms = ns_to_ms(delta_ns);
        if (delta_ms <= config_.sync.max_delta_ms) {
            const FramePacket left_copy = left;
            const FramePacket right_copy = right;
            left_queue_.pop_front();
            right_queue_.pop_front();
            handle_matched_pair_locked(left_copy, right_copy, delta_ms);
            continue;
        }

        if (left.pts_ns < right.pts_ns) {
            if (config_.sync.drop_unsynced_frames) {
                drop_front_locked(CameraSide::Left, "left is older than right by " + std::to_string(delta_ms) + " ms");
            } else {
                break;
            }
        } else {
            if (config_.sync.drop_unsynced_frames) {
                drop_front_locked(CameraSide::Right, "right is older than left by " + std::to_string(delta_ms) + " ms");
            } else {
                break;
            }
        }
    }
}

RenderState DualCameraApp::snapshot_render_state() const {
    std::lock_guard<std::mutex> lock(mutex_);
    RenderState state;
    state.left = latest_left_;
    state.right = latest_right_;
    state.stats = stats_;
    state.mode = config_.runtime.mode;
    state.next_capture_id = next_capture_id_;
    state.pending_manual_shots = pending_manual_shots_;
    state.left_fps = left_worker_.has_value() ? left_worker_->current_fps() : 0.0;
    state.right_fps = right_worker_.has_value() ? right_worker_->current_fps() : 0.0;
    state.saver_pending = saver_.has_value() ? saver_->pending_count() : 0U;
    state.backend_name = left_worker_.has_value() ? left_worker_->backend_name() : std::string("unknown");
    state.cuda_preview_enabled = left_worker_.has_value() && left_worker_->uses_cuda_preview();
    return state;
}

void DualCameraApp::print_periodic_stats() {
    const auto now = std::chrono::steady_clock::now();
    if (last_stats_print_tp_.time_since_epoch().count() == 0) {
        last_stats_print_tp_ = now;
        return;
    }

    const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - last_stats_print_tp_).count();
    if (elapsed < config_.runtime.stats_interval_sec) {
        return;
    }

    last_stats_print_tp_ = now;

    const auto state = snapshot_render_state();
    log_info("stats: matched=" + std::to_string(state.stats.matched_pairs) +
             ", rejected=" + std::to_string(state.stats.rejected_pairs) +
             ", saved=" + std::to_string(state.stats.saved_pairs) +
             ", saveQ=" + std::to_string(state.saver_pending) +
             ", last_sync_ms=" + std::to_string(state.stats.last_delta_ms) +
             ", fps(L/R)=" + std::to_string(state.left_fps) + "/" + std::to_string(state.right_fps));
}

int DualCameraApp::run() {
    config_ = config_manager_.load();

    ensure_directory(std::filesystem::path(config_.capture.output_root) / config_.capture.left_subdir);
    ensure_directory(std::filesystem::path(config_.capture.output_root) / config_.capture.right_subdir);
    if (config_.capture.save_metadata_json) {
        ensure_directory(std::filesystem::path(config_.capture.output_root) / config_.capture.metadata_subdir);
    }

    next_capture_id_ = config_.capture.persist_last_capture_id ? (config_.capture.last_capture_id + 1)
                                                               : config_.capture.initial_capture_id;
    last_persisted_capture_id_ = config_.capture.last_capture_id;

    saver_.emplace(config_.capture);
    renderer_.emplace(config_.display);

    left_worker_.emplace(CameraSide::Left,
                         config_.left,
                         config_.preview,
                         config_.platform,
                         config_.runtime.pull_timeout_ms,
                         [this](const CameraSide side, FramePacket frame) { on_frame(side, std::move(frame)); });
    right_worker_.emplace(CameraSide::Right,
                          config_.right,
                          config_.preview,
                          config_.platform,
                          config_.runtime.pull_timeout_ms,
                          [this](const CameraSide side, FramePacket frame) { on_frame(side, std::move(frame)); });

    if (!left_worker_->start()) {
        throw std::runtime_error("failed to start left camera worker: " + left_worker_->last_error());
    }
    if (!right_worker_->start()) {
        throw std::runtime_error("failed to start right camera worker: " + right_worker_->last_error());
    }

    cv::namedWindow(config_.display.window_name, cv::WINDOW_NORMAL | cv::WINDOW_KEEPRATIO);
    cv::resizeWindow(config_.display.window_name, config_.display.window_width, config_.display.window_height);

    log_info("controls: q or ESC to quit; Enter to trigger one capture in mode=2");
    log_info("capture mode=" + capture_mode_to_string(config_.runtime.mode));
    log_info("save policy: mode=1 => JPG continuous, mode=2 => PNG manual");
    log_info("backend=" + left_worker_->backend_name());

    const int preview_delay_ms = std::max(1, 1000 / std::max(1, config_.runtime.preview_fps_limit));

    while (true) {
        if (!left_worker_->healthy()) {
            throw std::runtime_error("left camera worker stopped: " + left_worker_->last_error());
        }
        if (!right_worker_->healthy()) {
            throw std::runtime_error("right camera worker stopped: " + right_worker_->last_error());
        }

        int window_w = config_.display.window_width;
        int window_h = config_.display.window_height;
#if CV_VERSION_MAJOR >= 4
        try {
            const cv::Rect rect = cv::getWindowImageRect(config_.display.window_name);
            if (rect.width > 0 && rect.height > 0) {
                window_w = rect.width;
                window_h = rect.height;
            }
        } catch (...) {
        }
#endif
        const auto state = snapshot_render_state();
        cv::Mat composed = renderer_->compose(state, window_w, window_h);
        cv::imshow(config_.display.window_name, composed);

        const int key = cv::waitKey(preview_delay_ms);
        if (key == 'q' || key == 'Q' || key == 27) {
            break;
        }
        if ((key == 13 || key == 10) && config_.runtime.mode == CaptureMode::Manual) {
            std::lock_guard<std::mutex> lock(mutex_);
            ++pending_manual_shots_;
            log_info("manual capture armed, pending shots=" + std::to_string(pending_manual_shots_));
        }

        std::uint64_t persist_id = 0;
        if (config_.capture.persist_last_capture_id) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (capture_id_to_persist_ > last_persisted_capture_id_) {
                    persist_id = capture_id_to_persist_;
                    last_persisted_capture_id_ = capture_id_to_persist_;
                }
            }
            if (persist_id > 0) {
                config_manager_.persist_last_capture_id(persist_id);
            }
        }

        print_periodic_stats();
    }

    left_worker_->stop();
    right_worker_->stop();
    saver_->stop();
    cv::destroyAllWindows();
    return 0;
}

}  // namespace dualcam
