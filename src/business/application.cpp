#include "noodle_cam/application.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <utility>

namespace noodle_cam {

Application::Application(Config config, std::string config_path)
    : config_(std::move(config)),
      config_path_(std::move(config_path)),
      camera_(config_.camera),
      detector_(config_.vision),
      customer_logic_(config_.vision),
      bowl_logic_(config_.vision),
      recorder_(config_.recording),
      backend_(config_.backend),
      tts_(config_.audio) {
    status_.device_name = config_.device_name;
    status_.recording_enabled = config_.recording.enabled;
    if (config_.simulation.enabled) {
        bowl_logic_.set_simulation(config_.simulation.bowl_present);
    }
}

Application::~Application() {
    stop();
}

void Application::start() {
    bool expected = false;
    if (!running_.compare_exchange_strong(expected, true)) {
        return;
    }
    camera_.start();
    worker_ = std::thread(&Application::run_loop, this);
}

void Application::stop() {
    bool expected = true;
    if (!running_.compare_exchange_strong(expected, false)) {
        return;
    }
    camera_.stop();
    if (worker_.joinable()) {
        worker_.join();
    }
    recorder_.update(false, config_.device_name);
}

AppStatus Application::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return status_;
}

Config Application::config() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return config_;
}

std::string Application::config_json() const {
    ConfigManager manager(config_path_);
    return manager.read_raw();
}

void Application::update_config_json(const std::string& json) {
    ConfigManager manager(config_path_);
    manager.save_raw(json);
    std::lock_guard<std::mutex> lock(mutex_);
    status_.device_name = config_.device_name;
}

void Application::set_recording_enabled(bool enabled) {
    recorder_.set_enabled(enabled);
    std::lock_guard<std::mutex> lock(mutex_);
    status_.recording_enabled = recorder_.enabled();
}

void Application::set_simulated_bowl(std::optional<bool> present) {
    bowl_logic_.set_simulation(present);
}

std::string Application::recordings_json() const {
    return recorder_.list_json();
}

bool Application::delete_recording(const std::string& name) const {
    return recorder_.remove_file(name);
}

std::filesystem::path Application::recording_file_path(const std::string& name) const {
    return recorder_.file_path(name);
}

Frame Application::latest_frame() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return latest_frame_;
}

void Application::run_loop() {
    while (running_.load()) {
        const auto frame = camera_.capture();
        const auto detections = detector_.detect(frame);

        const bool customer_present = customer_logic_.update(detections);
        if (customer_logic_.should_prompt()) {
            tts_.play_customer_prompt();
            customer_logic_.mark_prompted();
        }

        const auto bowl_states = bowl_logic_.update(detections);
        for (std::size_t i = 0; i < bowl_states.size(); ++i) {
            if (bowl_states[i].changed) {
                backend_.send_bowl_event(config_.device_name, i, bowl_states[i].present, 1.0F);
            }
        }

        const auto bowls = bowl_logic_.current();
        const bool any_bowl = std::any_of(bowls.begin(), bowls.end(), [](bool present) { return present; });
        recorder_.update(any_bowl, config_.device_name);

        std::lock_guard<std::mutex> lock(mutex_);
        status_.running = true;
        status_.camera_mode = camera_.mode() + "+" + detector_.mode();
        status_.frame_id = frame.id;
        status_.customer_present = customer_present;
        status_.bowls_present = bowls;
        status_.any_bowl_present = any_bowl;
        status_.recording_enabled = recorder_.enabled();
        status_.recording = recorder_.is_recording();
        status_.current_recording = recorder_.current_file();
        status_.detections = detections;
        latest_frame_ = frame;
    }
}

}  // namespace noodle_cam
