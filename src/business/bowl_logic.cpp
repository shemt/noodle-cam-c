#include "noodle_cam/business_logic.h"

#include <algorithm>

namespace noodle_cam {

BowlLogic::BowlLogic(VisionConfig config)
    : config_(config), last_change_(std::chrono::steady_clock::now()) {}

bool BowlLogic::update(const std::vector<Detection>& detections) {
    if (override_.has_value()) {
        stable_bowl_present_ = override_.value();
        return stable_bowl_present_;
    }

    bool seen = false;
    for (const auto& detection : detections) {
        if (detection.label == "bowl") {
            seen = true;
            break;
        }
    }

    votes_.push_back(seen);
    while (votes_.size() > static_cast<std::size_t>(std::max(1, config_.vote_frames))) {
        votes_.pop_front();
    }

    const auto positive_votes = std::count(votes_.begin(), votes_.end(), true);
    const bool voted_present = positive_votes >= std::max(1, config_.vote_threshold);
    const auto now = std::chrono::steady_clock::now();
    const auto elapsed = std::chrono::duration<double>(now - last_change_).count();

    if (voted_present != stable_bowl_present_ && elapsed >= config_.debounce_seconds) {
        stable_bowl_present_ = voted_present;
        last_change_ = now;
    }
    return stable_bowl_present_;
}

void BowlLogic::set_override(std::optional<bool> value) {
    override_ = value;
}

bool BowlLogic::current() const {
    return override_.value_or(stable_bowl_present_);
}

}  // namespace noodle_cam
