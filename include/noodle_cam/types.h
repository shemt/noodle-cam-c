#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace noodle_cam {

struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    bool contains_center(const Rect& other) const {
        const int cx = other.x + other.w / 2;
        const int cy = other.y + other.h / 2;
        return cx >= x && cx <= x + w && cy >= y && cy <= y + h;
    }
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
    std::string pixel_format = "NV12";
    std::vector<std::uint8_t> data;
    std::chrono::steady_clock::time_point timestamp;
};

struct BowlState {
    bool present = false;
    bool changed = false;
};

struct AppStatus {
    std::string device_name;
    bool running = false;
    std::string camera_mode = "simulation";
    std::uint64_t frame_id = 0;
    bool customer_present = false;
    std::array<bool, 5> bowls_present {false, false, false, false, false};
    bool any_bowl_present = false;
    bool recording_enabled = false;
    bool recording = false;
    std::string current_recording;
    std::vector<Detection> detections;
};

}  // namespace noodle_cam
