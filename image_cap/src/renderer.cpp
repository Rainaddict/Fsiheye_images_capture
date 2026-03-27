#include "renderer.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>
#include <string>

#include <opencv2/imgproc.hpp>

#include "utils.hpp"

namespace dualcam {

Renderer::Renderer(DisplayConfig config) : config_(std::move(config)) {}

cv::Mat Renderer::make_placeholder(const std::string& title, const int width, const int height) const {
    cv::Mat image(height, width, CV_8UC3, cv::Scalar(24, 24, 24));
    cv::putText(image, title, cv::Point(40, height / 2), cv::FONT_HERSHEY_SIMPLEX, 1.0,
                cv::Scalar(220, 220, 220), 2, cv::LINE_AA);
    cv::putText(image, "waiting for frames...", cv::Point(40, height / 2 + 45),
                cv::FONT_HERSHEY_SIMPLEX, 0.8, cv::Scalar(160, 160, 160), 2, cv::LINE_AA);
    return image;
}

cv::Mat Renderer::fit_into_box(const cv::Mat& src, const int box_width, const int box_height) {
    if (src.empty()) {
        return {};
    }
    if (src.cols <= box_width && src.rows <= box_height) {
        return src;
    }
    const double scale = std::min(static_cast<double>(box_width) / static_cast<double>(src.cols),
                                  static_cast<double>(box_height) / static_cast<double>(src.rows));
    const int new_w = std::max(1, static_cast<int>(static_cast<double>(src.cols) * scale));
    const int new_h = std::max(1, static_cast<int>(static_cast<double>(src.rows) * scale));

    cv::Mat resized;
    cv::resize(src, resized, cv::Size(new_w, new_h), 0.0, 0.0, cv::INTER_AREA);
    return resized;
}

void Renderer::draw_status_bar(cv::Mat& canvas, const RenderState& state, const int y0) const {
    const cv::Rect bar_rect(0, y0, canvas.cols, canvas.rows - y0);
    cv::rectangle(canvas, bar_rect, cv::Scalar(35, 35, 35), cv::FILLED);

    std::ostringstream line1;
    line1 << "mode=" << capture_mode_to_string(state.mode)
          << "  next_capture_id=" << state.next_capture_id
          << "  pending_manual=" << state.pending_manual_shots
          << "  saved=" << state.stats.saved_pairs
          << "  saveQ=" << state.saver_pending;

    std::ostringstream line2;
    line2 << "sync: last=" << std::fixed << std::setprecision(3) << state.stats.last_delta_ms
          << " ms, max=" << state.stats.max_delta_ms
          << " ms, matched=" << state.stats.matched_pairs
          << ", rejected=" << state.stats.rejected_pairs
          << ", dropL=" << state.stats.left_dropped
          << ", dropR=" << state.stats.right_dropped;

    std::ostringstream line3;
    line3 << "fps(L/R)=" << std::fixed << std::setprecision(1) << state.left_fps << '/' << state.right_fps
          << "  backend=" << state.backend_name
          << "  cuda_preview=" << (state.cuda_preview_enabled ? "on" : "off")
          << "  bad_pts=" << state.stats.invalid_pts_frames
          << "  nonmono_pts=" << state.stats.non_monotonic_pts_frames
          << "  drop_save=" << state.stats.save_queue_dropped;

    cv::putText(canvas, line1.str(), cv::Point(18, y0 + 20), cv::FONT_HERSHEY_SIMPLEX, 0.55,
                cv::Scalar(240, 240, 240), 1, cv::LINE_AA);
    cv::putText(canvas, line2.str(), cv::Point(18, y0 + 42), cv::FONT_HERSHEY_SIMPLEX, 0.55,
                cv::Scalar(220, 220, 220), 1, cv::LINE_AA);
    cv::putText(canvas, line3.str(), cv::Point(18, y0 + 64), cv::FONT_HERSHEY_SIMPLEX, 0.55,
                cv::Scalar(200, 200, 200), 1, cv::LINE_AA);
}

cv::Mat Renderer::compose(const RenderState& state, int window_width, int window_height) const {
    window_width = std::max(window_width, 640);
    window_height = std::max(window_height, 360);

    const int status_h = config_.show_status_bar ? config_.status_bar_height : 0;
    const int content_h = std::max(120, window_height - status_h);
    const int gap = config_.frame_gap;
    const int frame_box_w = std::max(100, (window_width - gap) / 2);
    const int frame_box_h = content_h;

    const cv::Mat left_src = state.left.has_value() && !state.left->preview_bgr.empty()
                                 ? state.left->preview_bgr
                                 : (state.left.has_value() && state.left->pixel_format == PixelFormat::BGR
                                        ? state.left->image
                                        : make_placeholder("LEFT", frame_box_w, frame_box_h));

    const cv::Mat right_src = state.right.has_value() && !state.right->preview_bgr.empty()
                                  ? state.right->preview_bgr
                                  : (state.right.has_value() && state.right->pixel_format == PixelFormat::BGR
                                         ? state.right->image
                                         : make_placeholder("RIGHT", frame_box_w, frame_box_h));

    const cv::Mat left_fit = fit_into_box(left_src, frame_box_w, frame_box_h);
    const cv::Mat right_fit = fit_into_box(right_src, frame_box_w, frame_box_h);

    cv::Mat canvas(window_height, window_width, CV_8UC3, cv::Scalar(12, 12, 12));

    if (!left_fit.empty()) {
        const int left_x = std::max(0, (frame_box_w - left_fit.cols) / 2);
        const int left_y = std::max(0, (content_h - left_fit.rows) / 2);
        left_fit.copyTo(canvas(cv::Rect(left_x, left_y, left_fit.cols, left_fit.rows)));
    }

    const int right_origin_x = frame_box_w + gap;
    if (!right_fit.empty()) {
        const int right_x = right_origin_x + std::max(0, (frame_box_w - right_fit.cols) / 2);
        const int right_y = std::max(0, (content_h - right_fit.rows) / 2);
        right_fit.copyTo(canvas(cv::Rect(right_x, right_y, right_fit.cols, right_fit.rows)));
    }

    cv::putText(canvas, "LEFT", cv::Point(12, 28), cv::FONT_HERSHEY_SIMPLEX, 0.9,
                cv::Scalar(255, 255, 255), 2, cv::LINE_AA);
    cv::putText(canvas, "RIGHT", cv::Point(right_origin_x + 12, 28), cv::FONT_HERSHEY_SIMPLEX, 0.9,
                cv::Scalar(255, 255, 255), 2, cv::LINE_AA);

    if (config_.show_help_overlay) {
        cv::putText(canvas,
                    "Enter: capture one pair in mode=2   q/Esc: quit   mode=1 saves JPG continuously",
                    cv::Point(18, content_h - 12),
                    cv::FONT_HERSHEY_SIMPLEX,
                    0.55,
                    cv::Scalar(235, 235, 0),
                    1,
                    cv::LINE_AA);
    }

    if (status_h > 0) {
        draw_status_bar(canvas, state, content_h);
    }

    return canvas;
}

}  // namespace dualcam
