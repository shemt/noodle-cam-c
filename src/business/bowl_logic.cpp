#include "noodle_cam/business_logic.h"

#include <algorithm>
#include <utility>

namespace noodle_cam {

BowlLogic::BowlLogic(VisionConfig config) : config_(std::move(config)) {
    const auto now = std::chrono::steady_clock::now() - std::chrono::hours(1);
    last_change_.fill(now);
}

std::array<BowlState, 5> BowlLogic::update(const std::vector<Detection>& detections) {
    std::array<BowlState, 5> result {};

    if (simulation_.has_value()) {
        for (std::size_t i = 0; i < stable_.size(); ++i) {
            const bool old = stable_[i];
            stable_[i] = simulation_.value();
            result[i] = {stable_[i], old != stable_[i]};
        }
        return result;
    }

    std::array<bool, 5> seen {false, false, false, false, false};
    for (const auto& detection : detections) {
        if (detection.label != "bowl") {
            continue;
        }
        for (std::size_t i = 0; i < config_.bowl_rois.size(); ++i) {
            if (config_.bowl_rois[i].contains_center(detection.box)) {
                seen[i] = true;
            }
        }
    }

    const auto now = std::chrono::steady_clock::now();
    for (std::size_t i = 0; i < seen.size(); ++i) {
        votes_[i].push_back(seen[i]);
        while (votes_[i].size() > static_cast<std::size_t>(std::max(1, config_.vote_frames))) {
            votes_[i].pop_front();
        }

        const int positive = static_cast<int>(std::count(votes_[i].begin(), votes_[i].end(), true));
        const bool voted_present = positive >= std::max(1, config_.vote_threshold);
        const auto elapsed = std::chrono::duration<double>(now - last_change_[i]).count();
        bool changed = false;
        if (voted_present != stable_[i] && elapsed >= config_.debounce_seconds) {
            stable_[i] = voted_present;
            last_change_[i] = now;
            changed = true;
        }
        result[i] = {stable_[i], changed};
    }
    return result;
}

void BowlLogic::set_simulation(std::optional<bool> present) {
    simulation_ = present;
}

std::array<bool, 5> BowlLogic::current() const {
    return stable_;
}

bool BowlLogic::any_present() const {
    return std::any_of(stable_.begin(), stable_.end(), [](bool value) { return value; });
}

}  // namespace noodle_cam
