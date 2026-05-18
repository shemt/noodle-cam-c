#pragma once

#include "noodle_cam/config.h"

#include <atomic>
#include <string>

namespace noodle_cam {

class Recorder {
public:
    explicit Recorder(VideoConfig config);

    void update(bool should_record);
    bool is_recording() const;

private:
    VideoConfig config_;
    std::atomic<bool> recording_{false};
};

}  // namespace noodle_cam
