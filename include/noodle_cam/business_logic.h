#pragma once

#include "noodle_cam/config.h"
#include "noodle_cam/types.h"

#include <chrono>
#include <deque>
#include <optional>
#include <vector>

namespace noodle_cam {

class CustomerLogic {
public:
    bool update(const std::vector<Detection>& detections) const;
};

class BowlLogic {
public:
    explicit BowlLogic(VisionConfig config);

    bool update(const std::vector<Detection>& detections);
    void set_override(std::optional<bool> value);
    bool current() const;

private:
    VisionConfig config_;
    std::deque<bool> votes_;
    bool stable_bowl_present_ = false;
    std::optional<bool> override_;
    std::chrono::steady_clock::time_point last_change_;
};

}  // namespace noodle_cam
