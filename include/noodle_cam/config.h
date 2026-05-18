#pragma once

#include <string>

namespace noodle_cam {

struct CameraConfig {
    std::string video_node = "/dev/video-camera0";
    int width = 1280;
    int height = 720;
    int fps = 15;
    std::string pixel_format = "NV12";
    bool use_v4l2 = true;
};

struct VisionConfig {
    float confidence_threshold = 0.5F;
    int inference_interval = 1;
    int vote_frames = 5;
    int vote_threshold = 3;
    double debounce_seconds = 1.0;
};

struct VideoConfig {
    bool record_enabled = true;
    std::string record_dir = "recordings";
};

struct BackendConfig {
    std::string url = "http://localhost:5000";
    int heartbeat_interval = 30;
};

struct WebConfig {
    std::string host = "0.0.0.0";
    int port = 8090;
};

struct Config {
    std::string device_name = "NoodleCam-Dev";
    CameraConfig camera;
    VisionConfig vision;
    VideoConfig video;
    BackendConfig backend;
    WebConfig web;
};

class ConfigManager {
public:
    Config load(const std::string& path) const;

private:
    static std::string read_file(const std::string& path);
};

}  // namespace noodle_cam
