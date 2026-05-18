#include "noodle_cam/config.h"

#include <fstream>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace noodle_cam {
namespace {

std::string extract_object(const std::string& text, const std::string& key) {
    const std::string marker = "\"" + key + "\"";
    const auto key_pos = text.find(marker);
    if (key_pos == std::string::npos) {
        return {};
    }

    const auto brace_pos = text.find('{', key_pos + marker.size());
    if (brace_pos == std::string::npos) {
        return {};
    }

    int depth = 0;
    for (std::size_t i = brace_pos; i < text.size(); ++i) {
        if (text[i] == '{') {
            ++depth;
        } else if (text[i] == '}') {
            --depth;
            if (depth == 0) {
                return text.substr(brace_pos, i - brace_pos + 1);
            }
        }
    }
    return {};
}

std::string get_string(const std::string& text, const std::string& key, const std::string& fallback) {
    const std::regex pattern("\"" + key + "\"\\s*:\\s*\"([^\"]*)\"");
    std::smatch match;
    return std::regex_search(text, match, pattern) ? match[1].str() : fallback;
}

int get_int(const std::string& text, const std::string& key, int fallback) {
    const std::regex pattern("\"" + key + "\"\\s*:\\s*(-?\\d+)");
    std::smatch match;
    return std::regex_search(text, match, pattern) ? std::stoi(match[1].str()) : fallback;
}

double get_double(const std::string& text, const std::string& key, double fallback) {
    const std::regex pattern("\"" + key + "\"\\s*:\\s*(-?\\d+(?:\\.\\d+)?)");
    std::smatch match;
    return std::regex_search(text, match, pattern) ? std::stod(match[1].str()) : fallback;
}

bool get_bool(const std::string& text, const std::string& key, bool fallback) {
    const std::regex pattern("\"" + key + "\"\\s*:\\s*(true|false)");
    std::smatch match;
    if (!std::regex_search(text, match, pattern)) {
        return fallback;
    }
    return match[1].str() == "true";
}

}  // namespace

Config ConfigManager::load(const std::string& path) const {
    Config config;
    const auto text = read_file(path);
    if (text.empty()) {
        return config;
    }

    config.device_name = get_string(text, "device_name", config.device_name);

    const auto camera = extract_object(text, "camera");
    config.camera.video_node = get_string(camera, "video_node", config.camera.video_node);
    config.camera.width = get_int(camera, "width", config.camera.width);
    config.camera.height = get_int(camera, "height", config.camera.height);
    config.camera.fps = get_int(camera, "fps", config.camera.fps);
    config.camera.pixel_format = get_string(camera, "pixel_format", config.camera.pixel_format);
    config.camera.use_v4l2 = get_bool(camera, "use_v4l2", config.camera.use_v4l2);

    const auto vision = extract_object(text, "vision");
    config.vision.confidence_threshold =
        static_cast<float>(get_double(vision, "confidence_threshold", config.vision.confidence_threshold));
    config.vision.inference_interval = get_int(vision, "inference_interval", config.vision.inference_interval);
    config.vision.vote_frames = get_int(vision, "vote_frames", config.vision.vote_frames);
    config.vision.vote_threshold = get_int(vision, "vote_threshold", config.vision.vote_threshold);
    config.vision.debounce_seconds = get_double(vision, "debounce_seconds", config.vision.debounce_seconds);

    const auto video = extract_object(text, "video");
    config.video.record_enabled = get_bool(video, "record_enabled", config.video.record_enabled);
    config.video.record_dir = get_string(video, "record_dir", config.video.record_dir);

    const auto backend = extract_object(text, "backend");
    config.backend.url = get_string(backend, "url", config.backend.url);
    config.backend.heartbeat_interval = get_int(backend, "heartbeat_interval", config.backend.heartbeat_interval);

    const auto web = extract_object(text, "web");
    config.web.host = get_string(web, "host", config.web.host);
    config.web.port = get_int(web, "port", config.web.port);

    return config;
}

std::string ConfigManager::read_file(const std::string& path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("无法读取配置文件: " + path);
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

}  // namespace noodle_cam
