#include "noodle_cam/business_logic.h"

#include <utility>

namespace noodle_cam {

CustomerLogic::CustomerLogic(VisionConfig config)
    : config_(std::move(config)),
      last_prompt_(std::chrono::steady_clock::now() - std::chrono::hours(1)) {}

bool CustomerLogic::update(const std::vector<Detection>& detections) {
    present_ = false;
    for (const auto& detection : detections) {
        if (detection.label == "person" && config_.customer_roi.contains_center(detection.box)) {
            present_ = true;
            break;
        }
    }
    return present_;
}

bool CustomerLogic::should_prompt() const {
    if (!present_) {
        return false;
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::steady_clock::now() - last_prompt_);
    return elapsed.count() >= config_.customer_prompt_cooldown_seconds;
}

void CustomerLogic::mark_prompted() {
    last_prompt_ = std::chrono::steady_clock::now();
}

}  // namespace noodle_cam
