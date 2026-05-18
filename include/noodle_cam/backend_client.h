#pragma once

#include "noodle_cam/config.h"

namespace noodle_cam {

class BackendClient {
public:
    explicit BackendClient(BackendConfig config);

    void send_bowl_status(bool present);

private:
    BackendConfig config_;
    bool last_sent_present_ = false;
    bool has_sent_ = false;
};

}  // namespace noodle_cam
