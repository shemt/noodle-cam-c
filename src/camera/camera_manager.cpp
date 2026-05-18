#include "noodle_cam/camera_manager.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace noodle_cam {

CameraManager::CameraManager(CameraConfig config)
    : config_(config), next_frame_time_(std::chrono::steady_clock::now()) {}

void CameraManager::start() {
    running_ = true;
    next_frame_time_ = std::chrono::steady_clock::now();
}

void CameraManager::stop() {
    running_ = false;
}

Frame CameraManager::capture() {
    const auto fps = std::max(1, config_.fps);
    const auto frame_interval = std::chrono::milliseconds(1000 / fps);
    std::this_thread::sleep_until(next_frame_time_);
    next_frame_time_ += frame_interval;

    Frame frame;
    frame.id = next_frame_id_++;
    frame.width = config_.width;
    frame.height = config_.height;
    frame.timestamp = std::chrono::steady_clock::now();
    return frame;
}

}  // namespace noodle_cam
