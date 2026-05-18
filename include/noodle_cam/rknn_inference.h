#pragma once

#include "noodle_cam/config.h"
#include "noodle_cam/types.h"

#include <vector>

namespace noodle_cam {

class RknnInference {
public:
    explicit RknnInference(VisionConfig config);

    std::vector<Detection> infer(const Frame& frame);

private:
    VisionConfig config_;
};

}  // namespace noodle_cam
