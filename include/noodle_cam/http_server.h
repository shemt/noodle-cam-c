#pragma once

#include "noodle_cam/application.h"
#include "noodle_cam/config.h"

#include <atomic>
#include <string>
#include <thread>

namespace noodle_cam {

class HttpServer {
public:
    HttpServer(WebConfig config, Application& app);
    ~HttpServer();

    void start();
    void stop();

private:
    void serve();
    void handle_client(int client_fd);

    WebConfig config_;
    Application& app_;
    std::atomic<bool> running_{false};
    int server_fd_ = -1;
    std::thread thread_;
};

}  // namespace noodle_cam
