#include "noodle_cam/application.h"

#include <chrono>
#include <iostream>
#include <utility>

namespace noodle_cam {

Application::Application(Config config)
    : config_(std::move(config)),
      camera_(config_.camera),
      inference_(config_.vision),
      bowl_logic_(config_.vision),
      recorder_(config_.video),
      backend_(config_.backend) {
    status_.device_name = config_.device_name;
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
    {
        std::lock_guard<std::mutex> lock(status_mutex_);
        status_.running = true;
    }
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
    recorder_.update(false);
    std::lock_guard<std::mutex> lock(status_mutex_);
    status_.running = false;
    status_.recording = recorder_.is_recording();
}

AppStatus Application::status() const {
    std::lock_guard<std::mutex> lock(status_mutex_);
    return status_;
}

void Application::set_simulated_bowl(std::optional<bool> present) {
    bowl_logic_.set_override(present);
}

void Application::run_loop() {
    bool previous_customer_present = false;
    bool previous_bowl_present = false;

    while (running_.load()) {
        const auto frame = camera_.capture();
        const auto detections = inference_.infer(frame);
        const bool customer_present = customer_logic_.update(detections);
        const bool bowl_present = bowl_logic_.update(detections);

        if (customer_present && !previous_customer_present) {
            tts_.play_customer_prompt();
        }
        previous_customer_present = customer_present;

        recorder_.update(bowl_present);
        if (bowl_present != previous_bowl_present) {
            backend_.send_bowl_status(bowl_present);
            previous_bowl_present = bowl_present;
        }

        {
            std::lock_guard<std::mutex> lock(status_mutex_);
            status_.running = true;
            status_.frame_id = frame.id;
            status_.detections = detections;
            status_.customer_present = customer_present;
            status_.bowl_present = bowl_present;
            status_.recording = recorder_.is_recording();
            status_.mode = camera_.is_hardware_active() ? "v4l2+simulation-ai" : "simulation";
        }
    }
}

}  // namespace noodle_cam
