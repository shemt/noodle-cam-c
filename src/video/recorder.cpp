#include "noodle_cam/recorder.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <thread>
#include <utility>
#include <vector>

#if defined(NOODLE_CAM_LINUX)
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace noodle_cam {
namespace {

std::string timestamp_for_file() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::ostringstream out;
    out << std::put_time(std::localtime(&time), "%Y%m%d_%H%M%S");
    return out.str();
}

std::string json_escape(const std::string& value) {
    std::string out;
    for (const char ch : value) {
        if (ch == '"' || ch == '\\') {
            out.push_back('\\');
        }
        out.push_back(ch);
    }
    return out;
}

}  // namespace

Recorder::Recorder(RecordingConfig config) : config_(std::move(config)), enabled_(config_.enabled) {
    std::filesystem::create_directories(config_.dir);
}

void Recorder::set_enabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled_) {
        stop();
    }
}

void Recorder::update(bool should_record, const std::string& device_name) {
    poll_recording_process();
    if (enabled_ && should_record && !recording_) {
        start(device_name);
    } else if ((!enabled_ || !should_record) && recording_) {
        stop();
    }
}

std::string Recorder::list_json() const {
    std::ostringstream out;
    out << "[";
    bool first = true;
    if (std::filesystem::exists(config_.dir)) {
        for (const auto& entry : std::filesystem::directory_iterator(config_.dir)) {
            if (!entry.is_regular_file()) {
                continue;
            }
            if (!first) {
                out << ",";
            }
            first = false;
            out << "{\"name\":\"" << json_escape(entry.path().filename().string()) << "\","
                << "\"size\":" << entry.file_size() << "}";
        }
    }
    out << "]";
    return out.str();
}

bool Recorder::remove_file(const std::string& name) const {
    const auto path = safe_path(name);
    if (path.empty() || !std::filesystem::exists(path)) {
        return false;
    }
    return std::filesystem::remove(path);
}

std::filesystem::path Recorder::file_path(const std::string& name) const {
    const auto path = safe_path(name);
    if (path.empty() || !std::filesystem::exists(path) || !std::filesystem::is_regular_file(path)) {
        return {};
    }
    return path;
}

void Recorder::start(const std::string& device_name) {
    std::filesystem::create_directories(config_.dir);
    current_file_ = (std::filesystem::path(config_.dir) / (device_name + "_" + timestamp_for_file() + ".mp4")).string();

    if (config_.use_gstreamer && start_gstreamer(current_file_)) {
        recording_ = true;
        enforce_storage_limit();
        std::cout << "[录像] GStreamer 录像已启动: " << current_file_ << "\n";
        return;
    }

    start_placeholder(device_name);
}

void Recorder::stop() {
    if (!recording_) {
        return;
    }

#if defined(NOODLE_CAM_LINUX)
    if (recorder_pid_ > 0) {
        // 给 gst-launch 发送 SIGINT，让 mp4mux 有机会写入文件尾。
        kill(recorder_pid_, SIGINT);
        for (int i = 0; i < 20; ++i) {
            int status = 0;
            const auto ret = waitpid(recorder_pid_, &status, WNOHANG);
            if (ret == recorder_pid_) {
                recorder_pid_ = -1;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (recorder_pid_ > 0) {
            kill(recorder_pid_, SIGTERM);
            waitpid(recorder_pid_, nullptr, 0);
            recorder_pid_ = -1;
        }
    }
#endif

    std::cout << "[录像] 停止录像: " << current_file_ << "\n";
    recording_ = false;
}

bool Recorder::start_gstreamer(const std::string& output_file) {
#if defined(NOODLE_CAM_LINUX)
    const auto caps = "video/x-raw,format=NV12,width=" + std::to_string(config_.width) +
                      ",height=" + std::to_string(config_.height) +
                      ",framerate=" + std::to_string(config_.fps) + "/1";
    const auto location = "location=" + output_file;

    const pid_t pid = fork();
    if (pid < 0) {
        std::cerr << "[录像] fork GStreamer 失败\n";
        return false;
    }
    if (pid == 0) {
        execlp("gst-launch-1.0",
               "gst-launch-1.0",
               "-e",
               "-q",
               "v4l2src", ("device=" + config_.source_node).c_str(), "io-mode=mmap",
               "!", caps.c_str(),
               "!", "mpph264enc",
               "!", "h264parse",
               "!", "mp4mux", "faststart=true",
               "!", "filesink", location.c_str(),
               static_cast<char*>(nullptr));
        _exit(127);
    }

    recorder_pid_ = static_cast<int>(pid);
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    int status = 0;
    const auto ret = waitpid(pid, &status, WNOHANG);
    if (ret == pid) {
        recorder_pid_ = -1;
        std::cerr << "[录像] GStreamer 启动后立即退出，退回占位录像\n";
        return false;
    }
    return true;
#else
    (void)output_file;
    return false;
#endif
}

void Recorder::start_placeholder(const std::string& device_name) {
    // GStreamer 不可用时保留占位文件，保证 Web 管理页和业务联动仍可测试。
    std::ofstream output(current_file_, std::ios::binary);
    output << "NoodleCam recording placeholder\n";
    output << "device=" << device_name << "\n";
    output << "osd=设备名称和时间标记位于右上角，带底色\n";
    recording_ = true;
    enforce_storage_limit();
    std::cout << "[录像] 开始录像: " << current_file_ << "\n";
}

void Recorder::poll_recording_process() {
#if defined(NOODLE_CAM_LINUX)
    if (recorder_pid_ <= 0) {
        return;
    }
    int status = 0;
    const auto ret = waitpid(recorder_pid_, &status, WNOHANG);
    if (ret == recorder_pid_) {
        std::cerr << "[录像] GStreamer 进程已退出，状态码: " << status << "\n";
        recorder_pid_ = -1;
        recording_ = false;
    }
#endif
}

void Recorder::enforce_storage_limit() const {
    if (!std::filesystem::exists(config_.dir)) {
        return;
    }

    struct FileInfo {
        std::filesystem::path path;
        std::uintmax_t size = 0;
        std::filesystem::file_time_type time;
    };

    std::vector<FileInfo> files;
    std::uintmax_t total = 0;
    for (const auto& entry : std::filesystem::directory_iterator(config_.dir)) {
        if (entry.is_regular_file()) {
            const auto size = entry.file_size();
            total += size;
            files.push_back({entry.path(), size, entry.last_write_time()});
        }
    }

    const auto limit = static_cast<std::uintmax_t>(config_.max_storage_mb) * 1024U * 1024U;
    std::sort(files.begin(), files.end(), [](const FileInfo& a, const FileInfo& b) {
        return a.time < b.time;
    });
    for (const auto& file : files) {
        if (total <= limit) {
            break;
        }
        std::filesystem::remove(file.path);
        total -= file.size;
    }
}

std::filesystem::path Recorder::safe_path(const std::string& name) const {
    if (name.find('/') != std::string::npos || name.find("..") != std::string::npos) {
        return {};
    }
    return std::filesystem::path(config_.dir) / name;
}

}  // namespace noodle_cam
