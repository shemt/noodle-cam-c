#pragma once

#include "noodle_cam/types.h"

#include <array>
#include <string>

namespace noodle_cam {

struct CameraConfig {
    std::string video_node = "/dev/video-camera0";
    int width = 1280;
    int height = 720;
    int fps = 25;
    std::string pixel_format = "NV12";
    std::string iq_dir = "/etc/iqfiles";
    bool use_v4l2 = true;
};

struct VisionConfig {
    std::string model_path = "models/noodle_yolo.rknn";
    float confidence_threshold = 0.5F;
    Rect customer_roi {80, 80, 520, 560};
    std::array<Rect, 5> bowl_rois {
        Rect{610, 310, 150, 130},
        Rect{780, 310, 150, 130},
        Rect{950, 310, 150, 130},
        Rect{690, 470, 150, 130},
        Rect{860, 470, 150, 130}
    };
    bool show_customer_roi = true;
    bool show_bowl_rois = true;
    bool show_detection_boxes = true;
    int vote_frames = 5;
    int vote_threshold = 3;
    double debounce_seconds = 1.5;
    int customer_prompt_cooldown_seconds = 15;
};

struct AudioConfig {
    bool enabled = true;
    std::string customer_prompt_wav = "audio_clips/customer_approach.wav";
};

struct BackendConfig {
    std::string url = "http://localhost:5000/device/bowl_status";
    std::string heartbeat_url = "http://localhost:5000/device/heartbeat";
};

struct WebConfig {
    std::string host = "0.0.0.0";
    int port = 8090;
    int preview_fps = 15;
    int preview_width = 480;
    int preview_height = 270;
};

struct RecordingConfig {
    bool enabled = true;
    std::string dir = "recordings";
    std::uint64_t max_storage_mb = 2048;
    int segment_seconds = 300;
    bool use_gstreamer = false;
    std::string source_node = "/dev/video22";
    int width = 1280;
    int height = 720;
    int fps = 8;
};

struct SimulationConfig {
    bool enabled = false;
    bool bowl_present = false;
};

struct Config {
    std::string device_name = "noodle-cam-001";
    CameraConfig camera;
    VisionConfig vision;
    AudioConfig audio;
    BackendConfig backend;
    WebConfig web;
    RecordingConfig recording;
    SimulationConfig simulation;
};

class ConfigManager {
public:
    explicit ConfigManager(std::string path);

    Config load() const;
    void save_raw(const std::string& json) const;
    std::string read_raw() const;
    const std::string& path() const { return path_; }

private:
    std::string path_;
};

}  // namespace noodle_cam
