#pragma once

#include "noodle_cam/config.h"
#include "noodle_cam/types.h"

#include <array>
#include <chrono>
#include <deque>
#include <optional>
#include <vector>

namespace noodle_cam {

class CustomerLogic {
public:
    explicit CustomerLogic(VisionConfig config);

    bool update(const std::vector<Detection>& detections);
    bool should_prompt() const;
    void mark_prompted();

private:
    VisionConfig config_;
    bool present_ = false;
    std::chrono::steady_clock::time_point last_prompt_;
};

class BowlLogic {
public:
    explicit BowlLogic(VisionConfig config);

    std::array<BowlState, 5> update(const std::vector<Detection>& detections);
    void set_simulation(std::optional<bool> present);
    std::array<bool, 5> current() const;
    bool any_present() const;

private:
    VisionConfig config_;
    std::array<std::deque<bool>, 5> votes_;
    std::array<bool, 5> stable_ {false, false, false, false, false};
    std::array<std::chrono::steady_clock::time_point, 5> last_change_;
    std::optional<bool> simulation_;
};

}  // namespace noodle_cam
