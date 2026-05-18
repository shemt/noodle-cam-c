#include "noodle_cam/tts_player.h"

#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <utility>

namespace noodle_cam {

TtsPlayer::TtsPlayer(AudioConfig config) : config_(std::move(config)) {}

void TtsPlayer::play_customer_prompt() {
    if (!config_.enabled) {
        return;
    }

    if (std::filesystem::exists(config_.customer_prompt_wav)) {
        const std::string command = "aplay -q '" + config_.customer_prompt_wav + "' >/dev/null 2>&1 &";
        std::system(command.c_str());
    } else {
        std::cout << "[语音] 请拿碗放在碗托上\n";
    }
}

}  // namespace noodle_cam
