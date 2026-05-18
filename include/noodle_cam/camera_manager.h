#pragma once

#include "noodle_cam/config.h"
#include "noodle_cam/types.h"

#include <atomic>
#include <chrono>
#include <memory>

namespace noodle_cam {

class CameraManager {
public:
    explicit CameraManager(CameraConfig config);
    ~CameraManager();

    void start();
    void stop();
    Frame capture();
    bool hardware_active() const;
    std::string mode() const;

private:
    struct Impl;

    CameraConfig config_;
    std::atomic<bool> running_{false};
    std::uint64_t next_frame_id_ = 1;
    std::chrono::steady_clock::time_point next_frame_time_;
    std::unique_ptr<Impl> impl_;
};

}  // namespace noodle_cam
