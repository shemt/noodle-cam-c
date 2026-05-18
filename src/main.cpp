#include "noodle_cam/application.h"
#include "noodle_cam/config.h"
#include "noodle_cam/http_server.h"

#include <atomic>
#include <csignal>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

namespace {

std::atomic<bool> g_running{true};

void handle_signal(int) {
    g_running = false;
}

std::string config_path_from_args(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--config" && i + 1 < argc) {
            return argv[i + 1];
        }
    }
    return "config/default_config.json";
}

}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGINT, handle_signal);
    std::signal(SIGTERM, handle_signal);

    try {
        const auto config_path = config_path_from_args(argc, argv);
        noodle_cam::ConfigManager config_manager;
        auto config = config_manager.load(config_path);

        noodle_cam::Application app(config);
        noodle_cam::HttpServer http(config.web, app);

        app.start();
        http.start();

        std::cout << "[main] NoodleCam 已启动，按 Ctrl+C 退出\n";
        while (g_running.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }

        http.stop();
        app.stop();
        std::cout << "[main] NoodleCam 已退出\n";
    } catch (const std::exception& ex) {
        std::cerr << "[main] 启动失败: " << ex.what() << '\n';
        return 1;
    }

    return 0;
}
