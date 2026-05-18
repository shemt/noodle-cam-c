#pragma once

#include "noodle_cam/config.h"
#include "noodle_cam/types.h"

#include <vector>

namespace noodle_cam {

class Detector {
public:
    explicit Detector(VisionConfig config);

    std::vector<Detection> detect(const Frame& frame);
    std::string mode() const { return "simulation-yolo"; }

private:
    VisionConfig config_;
};

}  // namespace noodle_cam
