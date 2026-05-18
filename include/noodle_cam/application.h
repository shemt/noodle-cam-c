#pragma once

#include "noodle_cam/backend_client.h"
#include "noodle_cam/business_logic.h"
#include "noodle_cam/camera_manager.h"
#include "noodle_cam/config.h"
#include "noodle_cam/detector.h"
#include "noodle_cam/recorder.h"
#include "noodle_cam/tts_player.h"

#include <atomic>
#include <filesystem>
#include <mutex>
#include <optional>
#include <thread>

namespace noodle_cam {

class Application {
public:
    Application(Config config, std::string config_path);
    ~Application();

    void start();
    void stop();
    AppStatus status() const;
    Config config() const;
    std::string config_json() const;
    void update_config_json(const std::string& json);
    void set_recording_enabled(bool enabled);
    void set_simulated_bowl(std::optional<bool> present);
    std::string recordings_json() const;
    bool delete_recording(const std::string& name) const;
    std::filesystem::path recording_file_path(const std::string& name) const;
    Frame latest_frame() const;

private:
    void run_loop();

    Config config_;
    std::string config_path_;
    CameraManager camera_;
    Detector detector_;
    CustomerLogic customer_logic_;
    BowlLogic bowl_logic_;
    Recorder recorder_;
    BackendClient backend_;
    TtsPlayer tts_;

    mutable std::mutex mutex_;
    AppStatus status_;
    Frame latest_frame_;
    std::atomic<bool> running_{false};
    std::thread worker_;
};

}  // namespace noodle_cam
