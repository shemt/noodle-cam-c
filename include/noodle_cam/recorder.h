#pragma once

#include "noodle_cam/config.h"

#include <filesystem>
#include <string>

namespace noodle_cam {

class Recorder {
public:
    explicit Recorder(RecordingConfig config);

    void set_enabled(bool enabled);
    bool enabled() const { return enabled_; }
    void update(bool should_record, const std::string& device_name);
    bool is_recording() const { return recording_; }
    std::string current_file() const { return current_file_; }
    std::string list_json() const;
    bool remove_file(const std::string& name) const;
    std::filesystem::path file_path(const std::string& name) const;

private:
    void start(const std::string& device_name);
    void stop();
    bool start_gstreamer(const std::string& output_file);
    void start_placeholder(const std::string& device_name);
    void poll_recording_process();
    void enforce_storage_limit() const;
    std::filesystem::path safe_path(const std::string& name) const;

    RecordingConfig config_;
    bool enabled_ = true;
    bool recording_ = false;
    std::string current_file_;
    int recorder_pid_ = -1;
};

}  // namespace noodle_cam
