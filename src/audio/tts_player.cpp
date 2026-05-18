#include "noodle_cam/tts_player.h"

#include <iostream>

namespace noodle_cam {

void TtsPlayer::play_customer_prompt() {
    std::cout << "[audio] 请拿碗放在碗托上\n";
}

}  // namespace noodle_cam
