#pragma once

#include "noodle_cam/backend_client.h"
#include "noodle_cam/business_logic.h"
#include "noodle_cam/camera_manager.h"
#include "noodle_cam/config.h"
#include "noodle_cam/recorder.h"
#include "noodle_cam/rknn_inference.h"
#include "noodle_cam/tts_player.h"
#include "noodle_cam/types.h"

#include <atomic>
#include <mutex>
#include <optional>
#include <thread>

namespace noodle_cam {

class Application {
public:
    explicit Application(Config config);
    ~Application();

    void start();
    void stop();
    AppStatus status() const;
    void set_simulated_bowl(std::optional<bool> present);

private:
    void run_loop();

    Config config_;
    CameraManager camera_;
    RknnInference inference_;
    CustomerLogic customer_logic_;
    BowlLogic bowl_logic_;
    Recorder recorder_;
    BackendClient backend_;
    TtsPlayer tts_;

    mutable std::mutex status_mutex_;
    AppStatus status_;
    std::atomic<bool> running_{false};
    std::thread worker_;
};

}  // namespace noodle_cam
