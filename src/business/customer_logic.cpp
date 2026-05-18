#include "noodle_cam/business_logic.h"

namespace noodle_cam {

bool CustomerLogic::update(const std::vector<Detection>& detections) const {
    for (const auto& detection : detections) {
        if (detection.label == "person") {
            return true;
        }
    }
    return false;
}

}  // namespace noodle_cam
