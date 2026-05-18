#include "noodle_cam/recorder.h"

#include <iostream>

namespace noodle_cam {

Recorder::Recorder(VideoConfig config) : config_(std::move(config)) {}

void Recorder::update(bool should_record) {
    const bool desired = config_.record_enabled && should_record;
    const bool previous = recording_.exchange(desired);
    if (previous == desired) {
        return;
    }

    std::cout << "[recorder] " << (desired ? "开始录像" : "停止录像") << '\n';
}

bool Recorder::is_recording() const {
    return recording_.load();
}

}  // namespace noodle_cam
