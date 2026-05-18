#pragma once

#include "noodle_cam/config.h"

namespace noodle_cam {

class TtsPlayer {
public:
    explicit TtsPlayer(AudioConfig config);
    void play_customer_prompt();

private:
    AudioConfig config_;
};

}  // namespace noodle_cam
