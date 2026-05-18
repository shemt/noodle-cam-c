#include "noodle_cam/http_server.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace noodle_cam {
namespace {

std::string json_escape(const std::string& value) {
    std::string escaped;
    for (const char ch : value) {
        if (ch == '"' || ch == '\\') {
            escaped.push_back('\\');
        }
        escaped.push_back(ch);
    }
    return escaped;
}

std::string bool_json(bool value) {
    return value ? "true" : "false";
}

std::string status_to_json(const AppStatus& status) {
    std::ostringstream out;
    out << "{";
    out << "\"device_name\":\"" << json_escape(status.device_name) << "\",";
    out << "\"running\":" << bool_json(status.running) << ",";
    out << "\"frame_id\":" << status.frame_id << ",";
    out << "\"customer_present\":" << bool_json(status.customer_present) << ",";
    out << "\"bowl_present\":" << bool_json(status.bowl_present) << ",";
    out << "\"recording\":" << bool_json(status.recording) << ",";
    out << "\"mode\":\"" << json_escape(status.mode) << "\",";
    out << "\"detections\":[";
    for (std::size_t i = 0; i < status.detections.size(); ++i) {
        const auto& detection = status.detections[i];
        if (i > 0) {
            out << ",";
        }
        out << "{";
        out << "\"label\":\"" << json_escape(detection.label) << "\",";
        out << "\"confidence\":" << detection.confidence << ",";
        out << "\"box\":{";
        out << "\"x1\":" << detection.box.x1 << ",";
        out << "\"y1\":" << detection.box.y1 << ",";
        out << "\"x2\":" << detection.box.x2 << ",";
        out << "\"y2\":" << detection.box.y2;
        out << "}}";
    }
    out << "]}";
    return out.str();
}

std::string config_to_json(const WebConfig& web) {
    std::ostringstream out;
    out << "{\"web\":{\"host\":\"" << json_escape(web.host) << "\",\"port\":" << web.port << "}}";
    return out.str();
}

std::string response(int code, const std::string& content_type, const std::string& body) {
    std::string reason = "OK";
    if (code == 404) {
        reason = "Not Found";
    } else if (code == 400) {
        reason = "Bad Request";
    } else if (code == 500) {
        reason = "Internal Server Error";
    }

    std::ostringstream out;
    out << "HTTP/1.1 " << code << " " << reason << "\r\n";
    out << "Content-Type: " << content_type << "\r\n";
    out << "Content-Length: " << body.size() << "\r\n";
    out << "Connection: close\r\n";
    out << "\r\n";
    out << body;
    return out.str();
}

std::optional<bool> parse_bowl_present(const std::string& body) {
    if (body.find("\"bowl_present\"") == std::string::npos) {
        return std::nullopt;
    }
    const auto key = body.find("\"bowl_present\"");
    const auto value_start = body.find(':', key);
    if (value_start == std::string::npos) {
        return std::nullopt;
    }
    const auto rest = body.substr(value_start + 1);
    if (rest.find("true") != std::string::npos) {
        return true;
    }
    if (rest.find("false") != std::string::npos) {
        return false;
    }
    return std::nullopt;
}

}  // namespace

HttpServer::HttpServer(WebConfig config, Application& app) : config_(std::move(config)), app_(app) {}

HttpServer::~HttpServer() {
    stop();
}

void HttpServer::start() {
    bool expected = false;
    if (!running_.compare_exchange_strong(expected, true)) {
        return;
    }
    server_thread_ = std::thread(&HttpServer::serve, this);
}

void HttpServer::stop() {
    bool expected = true;
    if (!running_.compare_exchange_strong(expected, false)) {
        return;
    }
    if (server_fd_ >= 0) {
        shutdown(server_fd_, SHUT_RDWR);
        close(server_fd_);
        server_fd_ = -1;
    }
    if (server_thread_.joinable()) {
        server_thread_.join();
    }
}

void HttpServer::serve() {
    try {
        server_fd_ = socket(AF_INET, SOCK_STREAM, 0);
        if (server_fd_ < 0) {
            throw std::runtime_error("无法创建 HTTP socket");
        }

        int enabled = 1;
        setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled));

        sockaddr_in address {};
        address.sin_family = AF_INET;
        address.sin_port = htons(static_cast<std::uint16_t>(config_.port));
        if (config_.host == "0.0.0.0") {
            address.sin_addr.s_addr = INADDR_ANY;
        } else if (inet_pton(AF_INET, config_.host.c_str(), &address.sin_addr) != 1) {
            throw std::runtime_error("HTTP host 不是有效 IPv4 地址: " + config_.host);
        }

        if (bind(server_fd_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
            throw std::runtime_error("HTTP bind 失败: " + std::string(std::strerror(errno)));
        }
        if (listen(server_fd_, 16) < 0) {
            throw std::runtime_error("HTTP listen 失败");
        }

        std::cout << "[web] http://" << config_.host << ":" << config_.port << '\n';

        while (running_.load()) {
            const int client_fd = accept(server_fd_, nullptr, nullptr);
            if (client_fd < 0) {
                if (running_.load()) {
                    std::cerr << "[web] accept 失败: " << std::strerror(errno) << '\n';
                }
                continue;
            }
            handle_client(client_fd);
            close(client_fd);
        }
    } catch (const std::exception& ex) {
        running_ = false;
        std::cerr << "[web] 启动失败: " << ex.what() << '\n';
    }
}

void HttpServer::handle_client(int client_fd) {
    std::string request(8192, '\0');
    const auto read_size = recv(client_fd, request.data(), request.size(), 0);
    if (read_size <= 0) {
        return;
    }
    request.resize(static_cast<std::size_t>(read_size));

    const auto first_line_end = request.find("\r\n");
    const auto first_line = request.substr(0, first_line_end);
    std::istringstream line(first_line);
    std::string method;
    std::string path;
    line >> method >> path;

    std::string body;
    const auto body_pos = request.find("\r\n\r\n");
    if (body_pos != std::string::npos) {
        body = request.substr(body_pos + 4);
    }

    std::string payload;
    if (method == "GET" && path == "/") {
        payload = "<!doctype html><html><head><meta charset=\"utf-8\"><title>NoodleCam</title></head>"
                  "<body><h1>NoodleCam C++</h1><p>Use /api/status for runtime state.</p></body></html>";
        payload = response(200, "text/html; charset=utf-8", payload);
    } else if (method == "GET" && path == "/api/status") {
        payload = response(200, "application/json", status_to_json(app_.status()));
    } else if (method == "GET" && path == "/api/config") {
        payload = response(200, "application/json", config_to_json(config_));
    } else if (method == "POST" && path == "/api/simulate") {
        const auto bowl_present = parse_bowl_present(body);
        if (!bowl_present.has_value()) {
            payload = response(400, "application/json", "{\"error\":\"missing bowl_present boolean\"}");
        } else {
            app_.set_simulated_bowl(bowl_present);
            payload = response(200, "application/json", "{\"ok\":true}");
        }
    } else {
        payload = response(404, "application/json", "{\"error\":\"not found\"}");
    }

    send(client_fd, payload.data(), payload.size(), 0);
}

}  // namespace noodle_cam
