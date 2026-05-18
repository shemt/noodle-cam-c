#include "noodle_cam/application.h"
#include "noodle_cam/config.h"
#include "noodle_cam/http_server.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <iostream>
#include <string>
#include <thread>

namespace {

std::atomic<bool> g_running {true};

void on_signal(int) {
    g_running = false;
}

std::string config_path(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::string(argv[i]) == "--config") {
            return argv[i + 1];
        }
    }
    return "config/config.json";
}

}  // namespace

int main(int argc, char** argv) {
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);

    try {
        const auto path = config_path(argc, argv);
        noodle_cam::ConfigManager manager(path);
        auto config = manager.load();

        noodle_cam::Application app(config, path);
        noodle_cam::HttpServer server(config.web, app);

        app.start();
        server.start();

        std::cout << "[主程序] NoodleCam 已启动，配置文件: " << path << "\n";
        while (g_running.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }

        server.stop();
        app.stop();
        std::cout << "[主程序] NoodleCam 已退出\n";
    } catch (const std::exception& ex) {
        std::cerr << "[主程序] 启动失败: " << ex.what() << "\n";
        return 1;
    }
    return 0;
}
