#include "noodle_cam/detector.h"

namespace noodle_cam {

Detector::Detector(VisionConfig config) : config_(std::move(config)) {}

std::vector<Detection> Detector::detect(const Frame& frame) {
    // 首版先用确定性的仿真检测结果打通业务闭环；后续替换为 RGA + RKNN + YOLO 后处理。
    std::vector<Detection> detections;
    if ((frame.id / 90) % 2 == 0) {
        detections.push_back({"person", 0.86F, config_.customer_roi});
    }

    const auto bowl_index = static_cast<std::size_t>((frame.id / 120) % config_.bowl_rois.size());
    if ((frame.id / 45) % 3 != 0) {
        detections.push_back({"bowl", 0.91F, config_.bowl_rois[bowl_index]});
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
