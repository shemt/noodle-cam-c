#include "noodle_cam/config.h"

#include <fstream>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace noodle_cam {
namespace {

std::string read_file_or_throw(const std::string& path) {
    std::ifstream input(path);
    if (!input) {
        throw std::runtime_error("无法读取配置文件: " + path);
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

std::string object_for(const std::string& text, const std::string& key) {
    const auto key_pos = text.find("\"" + key + "\"");
    if (key_pos == std::string::npos) {
        return {};
    }
    const auto brace = text.find('{', key_pos);
    if (brace == std::string::npos) {
        return {};
    }
    int depth = 0;
    for (std::size_t i = brace; i < text.size(); ++i) {
        if (text[i] == '{') {
            ++depth;
        } else if (text[i] == '}') {
            --depth;
            if (depth == 0) {
                return text.substr(brace, i - brace + 1);
            }
        }
    }
    return {};
}

std::string array_for(const std::string& text, const std::string& key) {
    const auto key_pos = text.find("\"" + key + "\"");
    if (key_pos == std::string::npos) {
        return {};
    }
    const auto bracket = text.find('[', key_pos);
    if (bracket == std::string::npos) {
        return {};
    }
    int depth = 0;
    for (std::size_t i = bracket; i < text.size(); ++i) {
        if (text[i] == '[') {
            ++depth;
        } else if (text[i] == ']') {
            --depth;
            if (depth == 0) {
                return text.substr(bracket, i - bracket + 1);
            }
        }
    }
    return {};
}

std::string get_string(const std::string& text, const std::string& key, const std::string& fallback) {
    std::regex pattern("\"" + key + "\"\\s*:\\s*\"([^\"]*)\"");
    std::smatch match;
    return std::regex_search(text, match, pattern) ? match[1].str() : fallback;
}

int get_int(const std::string& text, const std::string& key, int fallback) {
    std::regex pattern("\"" + key + "\"\\s*:\\s*(-?\\d+)");
    std::smatch match;
    return std::regex_search(text, match, pattern) ? std::stoi(match[1].str()) : fallback;
}

std::uint64_t get_uint64(const std::string& text, const std::string& key, std::uint64_t fallback) {
    std::regex pattern("\"" + key + "\"\\s*:\\s*(\\d+)");
    std::smatch match;
    return std::regex_search(text, match, pattern) ? static_cast<std::uint64_t>(std::stoull(match[1].str())) : fallback;
}

double get_double(const std::string& text, const std::string& key, double fallback) {
    std::regex pattern("\"" + key + "\"\\s*:\\s*(-?\\d+(?:\\.\\d+)?)");
    std::smatch match;
    return std::regex_search(text, match, pattern) ? std::stod(match[1].str()) : fallback;
}

bool get_bool(const std::string& text, const std::string& key, bool fallback) {
    std::regex pattern("\"" + key + "\"\\s*:\\s*(true|false)");
    std::smatch match;
    if (!std::regex_search(text, match, pattern)) {
        return fallback;
    }
    return match[1].str() == "true";
}

Rect get_rect(const std::string& text, const std::string& key, Rect fallback) {
    const auto obj = object_for(text, key);
    if (obj.empty()) {
        return fallback;
    }
    return {
        get_int(obj, "x", fallback.x),
        get_int(obj, "y", fallback.y),
        get_int(obj, "w", fallback.w),
        get_int(obj, "h", fallback.h)
    };
}

std::array<Rect, 5> get_bowl_rois(const std::string& text, std::array<Rect, 5> fallback) {
    const auto array = array_for(text, "bowl_rois");
    if (array.empty()) {
        return fallback;
    }

    std::regex rect_pattern("\\{[^\\}]*\\}");
    auto begin = std::sregex_iterator(array.begin(), array.end(), rect_pattern);
    auto end = std::sregex_iterator();
    std::size_t index = 0;
    for (auto it = begin; it != end && index < fallback.size(); ++it, ++index) {
        const std::string obj = it->str();
        fallback[index] = {
            get_int(obj, "x", fallback[index].x),
            get_int(obj, "y", fallback[index].y),
            get_int(obj, "w", fallback[index].w),
            get_int(obj, "h", fallback[index].h)
        };
    }
    return fallback;
}

}  // namespace

ConfigManager::ConfigManager(std::string path) : path_(std::move(path)) {}

Config ConfigManager::load() const {
    Config config;
    const auto text = read_file_or_throw(path_);
    config.device_name = get_string(text, "device_name", config.device_name);

    const auto camera = object_for(text, "camera");
    config.camera.video_node = get_string(camera, "video_node", config.camera.video_node);
    config.camera.width = get_int(camera, "width", config.camera.width);
    config.camera.height = get_int(camera, "height", config.camera.height);
    config.camera.fps = get_int(camera, "fps", config.camera.fps);
    config.camera.pixel_format = get_string(camera, "pixel_format", config.camera.pixel_format);
    config.camera.iq_dir = get_string(camera, "iq_dir", config.camera.iq_dir);
    config.camera.use_v4l2 = get_bool(camera, "use_v4l2", config.camera.use_v4l2);

    const auto vision = object_for(text, "vision");
    config.vision.model_path = get_string(vision, "model_path", config.vision.model_path);
    config.vision.confidence_threshold = static_cast<float>(get_double(vision, "confidence_threshold", config.vision.confidence_threshold));
    config.vision.customer_roi = get_rect(vision, "customer_roi", config.vision.customer_roi);
    config.vision.bowl_rois = get_bowl_rois(vision, config.vision.bowl_rois);
    config.vision.show_customer_roi = get_bool(vision, "show_customer_roi", config.vision.show_customer_roi);
    config.vision.show_bowl_rois = get_bool(vision, "show_bowl_rois", config.vision.show_bowl_rois);
    config.vision.show_detection_boxes = get_bool(vision, "show_detection_boxes", config.vision.show_detection_boxes);
    config.vision.vote_frames = get_int(vision, "vote_frames", config.vision.vote_frames);
    config.vision.vote_threshold = get_int(vision, "vote_threshold", config.vision.vote_threshold);
    config.vision.debounce_seconds = get_double(vision, "debounce_seconds", config.vision.debounce_seconds);
    config.vision.customer_prompt_cooldown_seconds =
        get_int(vision, "customer_prompt_cooldown_seconds", config.vision.customer_prompt_cooldown_seconds);

    const auto audio = object_for(text, "audio");
    config.audio.enabled = get_bool(audio, "enabled", config.audio.enabled);
    config.audio.customer_prompt_wav = get_string(audio, "customer_prompt_wav", config.audio.customer_prompt_wav);

    const auto backend = object_for(text, "backend");
    config.backend.url = get_string(backend, "url", config.backend.url);
    config.backend.heartbeat_url = get_string(backend, "heartbeat_url", config.backend.heartbeat_url);

    const auto web = object_for(text, "web");
    config.web.host = get_string(web, "host", config.web.host);
    config.web.port = get_int(web, "port", config.web.port);
    config.web.preview_fps = get_int(web, "preview_fps", config.web.preview_fps);
    config.web.preview_width = get_int(web, "preview_width", config.web.preview_width);
    config.web.preview_height = get_int(web, "preview_height", config.web.preview_height);

    const auto recording = object_for(text, "recording");
    config.recording.enabled = get_bool(recording, "enabled", config.recording.enabled);
    config.recording.dir = get_string(recording, "dir", config.recording.dir);
    config.recording.max_storage_mb = get_uint64(recording, "max_storage_mb", config.recording.max_storage_mb);
    config.recording.segment_seconds = get_int(recording, "segment_seconds", config.recording.segment_seconds);
    config.recording.use_gstreamer = get_bool(recording, "use_gstreamer", config.recording.use_gstreamer);
    config.recording.source_node = get_string(recording, "source_node", config.recording.source_node);
    config.recording.width = get_int(recording, "width", config.recording.width);
    config.recording.height = get_int(recording, "height", config.recording.height);
    config.recording.fps = get_int(recording, "fps", config.recording.fps);

    const auto simulation = object_for(text, "simulation");
    config.simulation.enabled = get_bool(simulation, "enabled", config.simulation.enabled);
    config.simulation.bowl_present = get_bool(simulation, "bowl_present", config.simulation.bowl_present);
    return config;
}

void ConfigManager::save_raw(const std::string& json) const {
    std::ofstream output(path_, std::ios::trunc);
    if (!output) {
        throw std::runtime_error("无法写入配置文件: " + path_);
    }
    output << json;
}

std::string ConfigManager::read_raw() const {
    return read_file_or_throw(path_);
}

}  // namespace noodle_cam
