#include "noodle_cam/rknn_inference.h"

namespace noodle_cam {

RknnInference::RknnInference(VisionConfig config) : config_(config) {}

std::vector<Detection> RknnInference::infer(const Frame& frame) {
    std::vector<Detection> detections;
    if (config_.inference_interval > 1 && frame.id % static_cast<std::uint64_t>(config_.inference_interval) != 0) {
        return detections;
    }

    // 仿真输出：用于在没有 RKNN/RkMedia SDK 的开发机上验证业务闭环。
    if ((frame.id / 30) % 2 == 0) {
        detections.push_back({"person", 0.82F, {120.0F, 90.0F, 420.0F, 680.0F}});
    }
    if ((frame.id / 45) % 2 == 1) {
        detections.push_back({"bowl", 0.91F, {520.0F, 390.0F, 720.0F, 560.0F}});
    }

    std::vector<Detection> filtered;
    for (const auto& detection : detections) {
        if (detection.confidence >= config_.confidence_threshold) {
            filtered.push_back(detection);
        }
    }
    return filtered;
}

}  // namespace noodle_cam
