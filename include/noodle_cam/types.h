#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace noodle_cam {

struct Rect {
    float x1 = 0.0F;
    float y1 = 0.0F;
    float x2 = 0.0F;
    float y2 = 0.0F;
};

struct Detection {
    std::string label;
    float confidence = 0.0F;
    Rect box;
};

struct Frame {
    std::uint64_t id = 0;
    int width = 0;
    int height = 0;
    std::chrono::steady_clock::time_point timestamp;
};

struct AppStatus {
    std::string device_name;
    bool running = false;
    std::uint64_t frame_id = 0;
    std::vector<Detection> detections;
    bool customer_present = false;
    bool bowl_present = false;
    bool recording = false;
    std::string mode = "simulation";
};

}  // namespace noodle_cam
