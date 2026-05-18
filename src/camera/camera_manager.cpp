#include "noodle_cam/camera_manager.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <iostream>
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
    if (value == "UYVY") return V4L2_PIX_FMT_UYVY;
    if (value == "NV16") return V4L2_PIX_FMT_NV16;
    if (value == "NV21") return V4L2_PIX_FMT_NV21;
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
    bool active = false;
    std::string mode = "simulation";

#if defined(NOODLE_CAM_LINUX)
    struct Buffer {
        void* start = nullptr;
        std::size_t length = 0;
    };

    int fd = -1;
    std::vector<Buffer> buffers;
    std::vector<std::uint8_t> latest_data;

    ~Impl() { stop(); }

    void start_v4l2(const CameraConfig& config) {
        fd = open(config.video_node.c_str(), O_RDWR | O_NONBLOCK, 0);
        if (fd < 0) {
            throw std::runtime_error("无法打开摄像头节点: " + config.video_node);
        }

        v4l2_format format {};
        format.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        format.fmt.pix_mp.width = static_cast<std::uint32_t>(config.width);
        format.fmt.pix_mp.height = static_cast<std::uint32_t>(config.height);
        format.fmt.pix_mp.pixelformat = fourcc_from_string(config.pixel_format);
        format.fmt.pix_mp.field = V4L2_FIELD_NONE;
        format.fmt.pix_mp.num_planes = 1;
        if (xioctl(fd, VIDIOC_S_FMT, &format) < 0) {
            throw std::runtime_error("设置摄像头格式失败");
        }

        v4l2_streamparm stream_param {};
        stream_param.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        stream_param.parm.capture.timeperframe.numerator = 1;
        stream_param.parm.capture.timeperframe.denominator = static_cast<std::uint32_t>(std::max(1, config.fps));
        if (xioctl(fd, VIDIOC_S_PARM, &stream_param) < 0) {
            std::cerr << "[相机] 摄像头帧率设置失败，继续使用驱动默认帧率\n";
        }

        v4l2_requestbuffers req {};
        req.count = 4;
        req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        req.memory = V4L2_MEMORY_MMAP;
        if (xioctl(fd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
            throw std::runtime_error("申请摄像头缓冲失败");
        }

        buffers.resize(req.count);
        for (std::uint32_t i = 0; i < req.count; ++i) {
            v4l2_buffer buffer {};
            v4l2_plane planes[VIDEO_MAX_PLANES] {};
            buffer.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            buffer.memory = V4L2_MEMORY_MMAP;
            buffer.index = i;
            buffer.length = VIDEO_MAX_PLANES;
            buffer.m.planes = planes;
            if (xioctl(fd, VIDIOC_QUERYBUF, &buffer) < 0) {
                throw std::runtime_error("查询摄像头缓冲失败");
            }
            buffers[i].length = buffer.m.planes[0].length;
            buffers[i].start = mmap(nullptr, buffers[i].length, PROT_READ | PROT_WRITE, MAP_SHARED, fd,
                                    buffer.m.planes[0].m.mem_offset);
            if (buffers[i].start == MAP_FAILED) {
                buffers[i].start = nullptr;
                throw std::runtime_error("映射摄像头缓冲失败");
            }
            if (xioctl(fd, VIDIOC_QBUF, &buffer) < 0) {
                throw std::runtime_error("摄像头缓冲入队失败");
            }
        }

        v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        if (xioctl(fd, VIDIOC_STREAMON, &type) < 0) {
            throw std::runtime_error("启动摄像头采集失败");
        }
        active = true;
        mode = "v4l2";
    }

    void stop() {
        if (fd >= 0) {
            if (active) {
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
        active = false;
        mode = "simulation";
    }

    bool capture_once(int timeout_ms) {
        if (!active || fd < 0) {
            return false;
        }
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        timeval timeout {};
        timeout.tv_sec = timeout_ms / 1000;
        timeout.tv_usec = (timeout_ms % 1000) * 1000;
        if (select(fd + 1, &fds, nullptr, nullptr, &timeout) <= 0) {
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
        if (ok) {
            const auto* begin = static_cast<const std::uint8_t*>(buffers[buffer.index].start);
            latest_data.assign(begin, begin + buffer.m.planes[0].bytesused);
        }
        xioctl(fd, VIDIOC_QBUF, &buffer);
        return ok;
    }
#else
    void start_v4l2(const CameraConfig&) {
        throw std::runtime_error("当前平台不支持 V4L2");
    }
    void stop() { active = false; mode = "simulation"; }
    std::vector<std::uint8_t> latest_data;
    bool capture_once(int) { return false; }
#endif
};

CameraManager::CameraManager(CameraConfig config)
    : config_(std::move(config)), next_frame_time_(std::chrono::steady_clock::now()), impl_(std::make_unique<Impl>()) {}

CameraManager::~CameraManager() = default;

void CameraManager::start() {
    running_ = true;
    if (config_.use_v4l2) {
        try {
            impl_->start_v4l2(config_);
            std::cout << "[相机] V4L2 已启动: " << config_.video_node << " " << config_.width << "x"
                      << config_.height << " " << config_.pixel_format << "\n";
        } catch (const std::exception& ex) {
            impl_->stop();
            std::cerr << "[相机] V4L2 启动失败，使用仿真帧: " << ex.what() << "\n";
        }
    }
    next_frame_time_ = std::chrono::steady_clock::now();
}

void CameraManager::stop() {
    running_ = false;
    impl_->stop();
}

Frame CameraManager::capture() {
    if (impl_->active) {
        impl_->capture_once(2000);
    } else {
        const auto interval = std::chrono::milliseconds(1000 / std::max(1, config_.fps));
        std::this_thread::sleep_until(next_frame_time_);
        next_frame_time_ += interval;
    }

    Frame frame;
    frame.id = next_frame_id_++;
    frame.width = config_.width;
    frame.height = config_.height;
    frame.pixel_format = impl_->active ? config_.pixel_format : "RGB24";
    frame.timestamp = std::chrono::steady_clock::now();
    if (impl_->active) {
        frame.data = impl_->latest_data;
    } else {
        // 仿真帧用于开发机和无摄像头场景，便于监控页验证图像刷新。
        frame.data.resize(static_cast<std::size_t>(frame.width) * static_cast<std::size_t>(frame.height) * 3U);
        for (int y = 0; y < frame.height; ++y) {
            for (int x = 0; x < frame.width; ++x) {
                const auto idx = (static_cast<std::size_t>(y) * frame.width + x) * 3U;
                frame.data[idx + 0] = static_cast<std::uint8_t>((x + frame.id) % 256);
                frame.data[idx + 1] = static_cast<std::uint8_t>((y + frame.id) % 256);
                frame.data[idx + 2] = static_cast<std::uint8_t>((x + y) % 256);
            }
        }
    }
    return frame;
}

bool CameraManager::hardware_active() const {
    return impl_->active;
}

std::string CameraManager::mode() const {
    return impl_->mode;
}

}  // namespace noodle_cam
