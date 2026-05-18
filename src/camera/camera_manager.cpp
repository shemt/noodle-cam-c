#include "noodle_cam/camera_manager.h"

#include <iostream>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <cerrno>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

#if defined(NOODLE_CAM_LINUX)
#include <fcntl.h>
#include <linux/videodev2.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/select.h>
#include <unistd.h>
#endif

namespace noodle_cam {
namespace {

#if defined(NOODLE_CAM_LINUX)
std::uint32_t fourcc_from_string(const std::string& value) {
    if (value == "NV12") {
        return V4L2_PIX_FMT_NV12;
    }
    if (value == "UYVY") {
        return V4L2_PIX_FMT_UYVY;
    }
    if (value == "NV16") {
        return V4L2_PIX_FMT_NV16;
    }
    if (value == "NV21") {
        return V4L2_PIX_FMT_NV21;
    }
    return V4L2_PIX_FMT_NV12;
}

int xioctl(int fd, unsigned long request, void* arg) {
    int ret = 0;
    do {
        ret = ioctl(fd, request, arg);
    } while (ret == -1 && errno == EINTR);
    return ret;
}
#endif

}  // namespace

struct CameraManager::Impl {
    bool hardware_active = false;

#if defined(NOODLE_CAM_LINUX)
    struct Buffer {
        void* start = nullptr;
        std::size_t length = 0;
    };

    int fd = -1;
    std::vector<Buffer> buffers;

    ~Impl() {
        stop();
    }

    void start(const CameraConfig& config) {
        fd = open(config.video_node.c_str(), O_RDWR | O_NONBLOCK, 0);
        if (fd < 0) {
            throw std::runtime_error("无法打开 V4L2 设备: " + config.video_node);
        }

        v4l2_format format {};
        format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        format.fmt.pix_mp.width = static_cast<std::uint32_t>(config.width);
        format.fmt.pix_mp.height = static_cast<std::uint32_t>(config.height);
        format.fmt.pix_mp.pixelformat = fourcc_from_string(config.pixel_format);
        format.fmt.pix_mp.field = V4L2_FIELD_NONE;
        format.fmt.pix_mp.num_planes = 1;
        if (xioctl(fd, VIDIOC_S_FMT, &format) < 0) {
            throw std::runtime_error("VIDIOC_S_FMT 失败");
        }

        v4l2_requestbuffers request {};
        request.count = 4;
        request.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        request.memory = V4L2_MEMORY_MMAP;
        if (xioctl(fd, VIDIOC_REQBUFS, &request) < 0 || request.count < 2) {
            throw std::runtime_error("VIDIOC_REQBUFS 失败");
        }

        buffers.resize(request.count);
        for (std::uint32_t i = 0; i < request.count; ++i) {
            v4l2_buffer buffer {};
            v4l2_plane planes[VIDEO_MAX_PLANES] {};
            buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            buffer.memory = V4L2_MEMORY_MMAP;
            buffer.index = i;
            buffer.length = VIDEO_MAX_PLANES;
            buffer.m.planes = planes;
            if (xioctl(fd, VIDIOC_QUERYBUF, &buffer) < 0) {
                throw std::runtime_error("VIDIOC_QUERYBUF 失败");
            }

            buffers[i].length = buffer.m.planes[0].length;
            buffers[i].start = mmap(nullptr, buffers[i].length, PROT_READ | PROT_WRITE, MAP_SHARED,
                                    fd, buffer.m.planes[0].m.mem_offset);
            if (buffers[i].start == MAP_FAILED) {
                buffers[i].start = nullptr;
                throw std::runtime_error("mmap V4L2 buffer 失败");
            }

            if (xioctl(fd, VIDIOC_QBUF, &buffer) < 0) {
                throw std::runtime_error("VIDIOC_QBUF 失败");
            }
        }

        v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        if (xioctl(fd, VIDIOC_STREAMON, &type) < 0) {
            throw std::runtime_error("VIDIOC_STREAMON 失败");
        }
        hardware_active = true;
    }

    void stop() {
        if (fd >= 0) {
            if (hardware_active) {
                v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
                xioctl(fd, VIDIOC_STREAMOFF, &type);
            }
            for (auto& buffer : buffers) {
                if (buffer.start) {
                    munmap(buffer.start, buffer.length);
                    buffer.start = nullptr;
                }
            }
            buffers.clear();
            close(fd);
            fd = -1;
        }
        hardware_active = false;
    }

    bool capture_once(int timeout_ms) {
        if (!hardware_active || fd < 0) {
            return false;
        }

        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        timeval timeout {};
        timeout.tv_sec = timeout_ms / 1000;
        timeout.tv_usec = (timeout_ms % 1000) * 1000;
        const int ready = select(fd + 1, &fds, nullptr, nullptr, &timeout);
        if (ready <= 0) {
            return false;
        }

        v4l2_buffer buffer {};
        v4l2_plane planes[VIDEO_MAX_PLANES] {};
        buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buffer.memory = V4L2_MEMORY_MMAP;
        buffer.length = VIDEO_MAX_PLANES;
        buffer.m.planes = planes;
        if (xioctl(fd, VIDIOC_DQBUF, &buffer) < 0) {
            return false;
        }

        const bool ok = buffer.index < buffers.size() && buffer.m.planes[0].bytesused > 0;
        xioctl(fd, VIDIOC_QBUF, &buffer);
        return ok;
    }
#else
    void start(const CameraConfig&) {}
    void stop() {}
    bool capture_once(int) { return false; }
#endif
};

CameraManager::CameraManager(CameraConfig config)
    : config_(std::move(config)), next_frame_time_(std::chrono::steady_clock::now()), impl_(std::make_unique<Impl>()) {}

CameraManager::~CameraManager() = default;

void CameraManager::start() {
    running_ = true;
    next_frame_time_ = std::chrono::steady_clock::now();
    if (config_.use_v4l2) {
        try {
            impl_->start(config_);
            std::cout << "[camera] V4L2 已启动: " << config_.video_node << " "
                      << config_.width << "x" << config_.height << " " << config_.pixel_format << '\n';
        } catch (const std::exception& ex) {
            impl_->stop();
            std::cerr << "[camera] V4L2 启动失败，退回仿真: " << ex.what() << '\n';
        }
    }
}

void CameraManager::stop() {
    running_ = false;
    impl_->stop();
}

bool CameraManager::is_hardware_active() const {
    return impl_->hardware_active;
}

Frame CameraManager::capture() {
    if (impl_->hardware_active) {
        impl_->capture_once(2000);
    } else {
        const auto fps = std::max(1, config_.fps);
        const auto frame_interval = std::chrono::milliseconds(1000 / fps);
        std::this_thread::sleep_until(next_frame_time_);
        next_frame_time_ += frame_interval;
    }

    Frame frame;
    frame.id = next_frame_id_++;
    frame.width = config_.width;
    frame.height = config_.height;
    frame.timestamp = std::chrono::steady_clock::now();
    return frame;
}

}  // namespace noodle_cam
