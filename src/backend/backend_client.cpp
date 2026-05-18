#include "noodle_cam/backend_client.h"

#include <chrono>
#include <ctime>
#include <iostream>
#include <sstream>
#include <utility>

namespace noodle_cam {
namespace {

std::string now_iso_like() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    char buffer[64] {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%S%z", std::localtime(&time));
    return buffer;
}

}  // namespace

BackendClient::BackendClient(BackendConfig config) : config_(std::move(config)) {}

void BackendClient::send_bowl_event(const std::string& device_name, std::size_t bowl_index, bool present, float confidence) {
    std::ostringstream payload;
    payload << "{\"device_name\":\"" << device_name << "\","
            << "\"event\":\"bowl_changed\","
            << "\"timestamp\":\"" << now_iso_like() << "\","
            << "\"bowl_index\":" << bowl_index << ","
            << "\"present\":" << (present ? "true" : "false") << ","
            << "\"confidence\":" << confidence << "}";

    if (retry_queue_.size() > 100) {
        retry_queue_.pop();
    }
    retry_queue_.push(payload.str());
    std::cout << "[后台] 待上报: " << payload.str() << " -> " << config_.url << "\n";
}

}  // namespace noodle_cam
