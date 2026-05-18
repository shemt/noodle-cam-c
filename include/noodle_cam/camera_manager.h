#pragma once

#include "noodle_cam/config.h"
#include "noodle_cam/types.h"

#include <atomic>
#include <chrono>

namespace noodle_cam {

class CameraManager {
public:
    explicit CameraManager(CameraConfig config);

    void start();
    void stop();
    Frame capture();

private:
    CameraConfig config_;
    std::atomic<bool> running_{false};
    std::uint64_t next_frame_id_ = 1;
    std::chrono::steady_clock::time_point next_frame_time_;
};

}  // namespace noodle_cam
