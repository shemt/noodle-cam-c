#include "noodle_cam/backend_client.h"

#include <iostream>
#include <utility>

namespace noodle_cam {

BackendClient::BackendClient(BackendConfig config) : config_(std::move(config)) {}

void BackendClient::send_bowl_status(bool present) {
    if (has_sent_ && last_sent_present_ == present) {
        return;
    }
    has_sent_ = true;
    last_sent_present_ = present;
    std::cout << "[backend] bowl_status=" << (present ? "present" : "absent")
              << " target=" << config_.url << '\n';
}

}  // namespace noodle_cam
