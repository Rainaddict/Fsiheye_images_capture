#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <queue>
#include <thread>

#include "common_types.hpp"
#include "config.hpp"

namespace dualcam {

class ImageSaver {
public:
    explicit ImageSaver(CaptureConfig config);
    ~ImageSaver();

    ImageSaver(const ImageSaver&) = delete;
    ImageSaver& operator=(const ImageSaver&) = delete;

    bool enqueue(CapturePair pair);
    void stop();
    std::size_t pending_count() const;

private:
    void worker_loop();
    void save_pair(const CapturePair& pair) const;

    CaptureConfig config_;
    std::filesystem::path left_dir_;
    std::filesystem::path right_dir_;
    std::filesystem::path meta_dir_;

    std::thread worker_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::queue<CapturePair> queue_;
    bool stopping_ = false;
};

}  // namespace dualcam
