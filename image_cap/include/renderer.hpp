#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include <opencv2/core.hpp>

#include "common_types.hpp"
#include "config.hpp"

namespace dualcam {

struct RenderState {
    std::optional<FramePacket> left;
    std::optional<FramePacket> right;
    SyncStats stats;
    CaptureMode mode = CaptureMode::PreviewOnly;
    std::uint64_t next_capture_id = 0;
    std::uint64_t pending_manual_shots = 0;
    double left_fps = 0.0;
    double right_fps = 0.0;
    std::size_t saver_pending = 0;
    std::string backend_name;
    bool cuda_preview_enabled = false;
};

class Renderer {
public:
    explicit Renderer(DisplayConfig config);

    cv::Mat compose(const RenderState& state, int window_width, int window_height) const;

private:
    cv::Mat make_placeholder(const std::string& title, int width, int height) const;
    void draw_status_bar(cv::Mat& canvas, const RenderState& state, int y0) const;
    static cv::Mat fit_into_box(const cv::Mat& src, int box_width, int box_height);

    DisplayConfig config_;
};

}  // namespace dualcam
