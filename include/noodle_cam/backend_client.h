#pragma once

#include "noodle_cam/config.h"

#include <cstddef>
#include <queue>
#include <string>

namespace noodle_cam {

class BackendClient {
public:
    explicit BackendClient(BackendConfig config);

    void send_bowl_event(const std::string& device_name, std::size_t bowl_index, bool present, float confidence);
    std::size_t pending_count() const { return retry_queue_.size(); }

private:
    BackendConfig config_;
    std::queue<std::string> retry_queue_;
};

}  // namespace noodle_cam
