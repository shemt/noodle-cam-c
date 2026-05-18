# NoodleCam C++ 重写方案 —— 基于 Rockchip RV1126B 硬件加速

交互和代码注释采用中文。

## 1. 目标与动机
原python项目在 /Users/a22211/code/noodle_cam.
将原 Python 版本的 NoodleCam 全面用 C++ 重写，深度利用 RV1126B 的硬件加速能力：

| 对比维度 | Python 现状 | C++ 目标 |
|----------|------------|----------|
| 视频捕获 | OpenCV VideoCapture (V4L2 用户态拷贝) | RkMedia VI (ISP ISPP 零拷贝) |
| 图像处理 | OpenCV + PIL (CPU) | RGA 硬件加速 (缩放/裁剪/颜色转换) |
| AI 推理 | ONNX Runtime (CPU, ~5 FPS) | RKNN NPU (硬件, ~30 FPS) |
| 视频编码 | ffmpeg libx264 (CPU 软编) | MPP VENC (硬件 H.264 编码) |
| RTSP 推流 | GStreamer appsrc pipeline | RkMedia 内置 RTSP / live555 |
| ISP 3A | 外部 rkaiq_3A_server | RkMedia 内置 AIQ 模块 |
| Web 服务 | Flask (Python) | C++ HTTP 库 (cpp-httplib / libmicrohttpd) |
| 帧率 | ~5-7 FPS | 25-30 FPS（实时） |
| CPU 占用 | 高（所有计算在 CPU） | 低（GPU/NPU/VPU 卸载） |
| 内存占用 | ~200MB (Python + ONNX) | ~60MB (C++ + RKNN) |

参照方案：**Rockchip 官方 IPC 参考设计** (`rkmedia_vi_rknn_venc_rtsp_test`)

---

## 2. 整体架构

### 2.1 模块架构图

```
┌─────────────────────────────────────────────────────────────────┐
│                        NoodleCam C++                              │
├─────────────────────────────────────────────────────────────────┤
│                                                                   │
│  ┌──────────┐   ┌──────────┐   ┌──────────┐   ┌──────────┐      │
│  │ Camera   │   │ AI Engine│   │ Overlay  │   │ Recorder │      │
│  │ Module   │   │ Module   │   │ Module   │   │ Module   │      │
│  │ (VI+ISP) │   │ (RKNN)   │   │ (RGA/OSD)│   │ (VENC+   │      │
│  │          │   │          │   │          │   │  Muxer)  │      │
│  └────┬─────┘   └────┬─────┘   └────┬─────┘   └────┬─────┘      │
│       │               │              │               │            │
│  ┌────┴───────────────┴──────────────┴───────────────┴────┐      │
│  │                   Media Pipeline Manager                │      │
│  │            (RkMedia Bind: VI→RGA→VENC / VI→RKNN)       │      │
│  └────────────────────────┬───────────────────────────────┘      │
│                           │                                       │
│  ┌──────────┐   ┌────────┴──┐   ┌──────────┐   ┌──────────┐     │
│  │ RTSP     │   │  Web/HTTP │   │ Business │   │ Audio    │     │
│  │ Server   │   │  Server   │   │ Logic    │   │ Module   │     │
│  │          │   │  (MJPEG,  │   │ (Customer│   │ (TTS)    │     │
│  │          │   │   API, UI)│   │  Detect, │   │          │     │
│  │          │   │          │   │  Bowl)   │   │          │     │
│  └──────────┘   └──────────┘   └──────────┘   └──────────┘      │
│                                                                   │
└─────────────────────────────────────────────────────────────────┘
```

### 2.2 数据流管线

```
                    ┌─────────────────────────┐
                    │     ISP (AIQ 3A)         │
                    │  imx415 → CSI → ISPP     │
                    └───────────┬─────────────┘
                                │ NV12 帧 (零拷贝)
                    ┌───────────┴─────────────┐
                    │    VI Channel 0          │
                    │    (rkispp_scale0)       │
                    └─────┬───────────┬───────┘
                          │           │
              ┌───────────┘           └───────────┐
              ▼                                   ▼
    ┌─────────────────┐                 ┌─────────────────┐
    │  RGA Channel 0  │                 │  RGA Channel 1  │
    │  缩放 640×640   │                 │  缩放 1280×720  │
    │  NV12→RGB       │                 │  NV12 直通      │
    └────────┬────────┘                 └────────┬────────┘
             │                                   │
             ▼                                   ▼
    ┌─────────────────┐   ┌──────────────────────────────────┐
    │  RKNN NPU       │   │  VENC H.264 (Main Stream)        │
    │  YOLOv26s 推理   │   │  + OSD (设备名+时间+碗状态)      │
    │  检测 person/   │   │  → RTSP 主码流                   │
    │  bowl           │   │  → MP4 录像                      │
    └────────┬────────┘   └──────────────┬───────────────────┘
             │                           │
             ▼                           ▼
    ┌─────────────────┐   ┌──────────────────────────────────┐
    │  Business Logic │   │  VENC MJPEG (Sub Stream)         │
    │  · 客户检测     │   │  + OSD (与主码流相同叠加层)      │
    │  · 碗位分析     │   │  → Web MJPEG 流                  │
    │  · 事件上报     │   └──────────────┬───────────────────┘
    └────────┬────────┘                  │
             │                    ┌──────┴──────┐
             ▼                    │             │
    ┌─────────────────┐    ┌──────────┐  ┌──────────┐
    │  Backend HTTP   │    │ RTSP     │  │ Web HTTP │
    │  POST 事件      │    │ Server   │  │ Server   │
    └─────────────────┘    │ :8554    │  │ :8090    │
                           └──────────┘  └──────────┘
```

---

## 3. 技术选型

### 3.1 核心库选择

| 功能域 | 库/框架 | 理由 |
|--------|---------|------|
| **媒体处理** | RkMedia (Rockchip SDK) | RV1126 官方多媒体框架，封装 VI/VENC/RGA/VP/AI/AO |
| **ISP 3A** | RkMedia AIQ 内建 | 替代外部 rkaiq_3A_server，零线程冲突 |
| **NPU 推理** | RKNN C API (`librknnrt.so`) | 硬件 NPU，2.0 TOPS，直接调用无需 Python 封装 |
| **HTTP 服务** | cpp-httplib (header-only) | 轻量、易集成、支持 multipart/MJPEG/WebSocket |
| **视频复用** | ffmpeg libavformat | MP4 容器封装（VENC 出 H.264 裸流 → MP4 muxing） |
| **JSON 处理** | nlohmann/json (header-only) | 配置读写、API 序列化 |
| **TTS 语音** | 系统调用 edge-tts + aplay | 预合成 WAV，C++ 侧仅负责播放 |
| **配置管理** | 自研 ConfigManager (JSON based) | 热重载、Web 同步 |
| **日志** | spdlog (header-only) | 高性能、线程安全、支持文件轮转 |
| **线程** | std::thread + std::mutex | C++11 标准库，零依赖 |

### 3.2 为什么不选

| 技术 | 放弃原因 |
|------|---------|
| OpenCV | CPU 密集、内存拷贝多、无硬件加速 |
| GStreamer | 与 RkMedia 功能重叠、Python 绑定不完整 |
| ONNX Runtime | RV1126 无 GPU 加速，CPU 推理慢 |
| Flask / Python | GIL 限制、内存占用大、解释执行慢 |
| Boost | 重量级，交叉编译复杂 |
| live555 | API 复杂，RkMedia 内置 RTSP 够用 |

---

## 4. 模块详细设计

### 4.1 Camera Module (`camera/`)

```
camera/
├── camera_manager.h/cpp       -- VI 通道管理、启停、参数配置
├── isp_controller.h/cpp       -- ISP AIQ 初始化、IQ 文件加载
└── sensor_config.h/cpp        -- Sensor 参数配置（曝光/增益/WB）
```

**核心 API 对照**：

| 当前 Python (OpenCV) | C++ 替代 (RkMedia) |
|----------------------|---------------------|
| `cv2.VideoCapture(index)` | `RK_MPI_VI_SetChnAttr()` + `RK_MPI_VI_EnableChn()` |
| `cap.read()` | `RK_MPI_SYS_GetMediaBuffer(RK_ID_VI, 0, timeout)` |
| `cv2.CAP_PROP_FRAME_WIDTH` | `VI_CHN_ATTR_S.u32Width` |
| 图像增强 `_enhance()` | ISP AIQ 自动 3A（无需软件处理） |
| 手动 sensor 控制 | V4L2 subdev 直接设置（保留兼容） |

**关键设计**：
- 使用 ISPP `rkispp_scale0` 作为 VI 输入节点（支持缩放，最大 3264 宽）
- NV12 格式零拷贝：ISP → VI → RGA 共享 dmabuf
- ISP AIQ 初始化时传入 IQ 文件路径 `/etc/iqfiles/imx415_default_default.json`
- 保留手动 sensor 控制接口（通过 V4L2 subdev），用于调试/特殊场景

### 4.2 AI Engine Module (`ai/`)

```
ai/
├── rknn_inference.h/cpp       -- RKNN 模型加载、推理、后处理
├── yolo_postprocess.h/cpp     -- YOLOv26 输出解析（3 尺度 + NMS）
├── customer_detector.h/cpp     -- 客户靠近检测（面积增长趋势）
└── bowl_detector.h/cpp         -- 碗位投票检测（多帧 + 防抖）
```

**RKNN 推理流程**：
```
NV12 帧 (640×640) → RKNN NPU 推理 → 3 尺度输出 (1,255,H,W)
    → sigmoid 解码 → xywh→xyxy → NMS 去重 → List<Detection>
```

**关键设计**：
- 使用 `rknn_query()` 获取输入/输出 tensor 信息
- 输入格式：NV12 (直接来自 RGA), 640×640 (无需额外颜色转换)
- 输出解析：复用现有 Python 版本的 YOLOv26 输出解码逻辑，改为 C++ 实现
- 每 N 帧推理一次（可配置），不阻塞主管线
- **检测后处理在 ARM CPU 上执行**（解码/NMS/过滤/客户/碗位逻辑），不占用 NPU

**RKNN C API 核心调用**：
```cpp
// 加载模型
rknn_context ctx;
rknn_init(&ctx, model_data, model_size, 0, nullptr);

// 查询输入输出信息
rknn_input_output_num io_num;
rknn_query(ctx, RKNN_QUERY_IN_OUT_NUM, &io_num, sizeof(io_num));

rknn_input inputs[1];
inputs[0].index = 0;
inputs[0].type = RKNN_TENSOR_NV12;     // NV12 直接输入！
inputs[0].fmt = RKNN_TENSOR_NCHW;
inputs[0].buf = nv12_frame_data;
inputs[0].size = 640 * 640 * 3 / 2;

// 推理
rknn_run(ctx, nullptr);

// 获取输出
rknn_output outputs[3];
for (int i = 0; i < 3; i++) {
    outputs[i].want_float = 1;
}
rknn_outputs_get(ctx, 3, outputs, nullptr);
```

### 4.3 Overlay Module (`overlay/`)

```
overlay/
├── osd_renderer.h/cpp          -- RGA/OSD 文字+图形叠加
└── font_manager.h/cpp          -- 中文字体加载（FreeType）
```

**OSD 叠加内容**：
- 检测框（矩形 + 类别 + 置信度）
- 客户检测区 ROI 框
- 碗位检测区 ROI 框
- 设备名称 + 时间戳（右上角，灰底白字）
- 碗状态文字（左下角）
- 仿真模式提示

**技术方案**：
- **方案 A（推荐）**: RkMedia OSD 模块 — 硬件叠加，零 CPU 开销
  - 使用 `RK_MPI_RGN_Create()` 创建叠加区域
  - 支持位图叠加，VO 输出时自动合成
  - 限制：OSD 格式为位图，文字需预渲染
- **方案 B**: RGA 软件叠加
  - 在 ARM 侧用 FreeType 渲染文字到位图
  - RGA 做位图与视频帧的合成（缩放/混合）
  - 更灵活但占用一定 CPU
- **方案 C**: 混合方案 — 框/ROI 用 OSD，文字用 RGA

**推荐方案 C**，分两步：
1. 静态元素（ROI 框、状态栏背景）→ RGA OSD 区域
2. 动态元素（检测框、时间戳、碗状态）→ FreeType 渲染 → RGA 合成

### 4.4 Video Encoder & Streamer Module (`video/`)

```
video/
├── encoder_manager.h/cpp       -- VENC 通道管理（H.264/MJPEG）
├── rtsp_server.h/cpp           -- RTSP 推流服务
├── mjpeg_streamer.h/cpp        -- Web MJPEG 流
├── recorder.h/cpp              -- MP4 录像（VENC + ffmpeg muxer）
└── storage_manager.h/cpp       -- 存储空间管理（2GB 循环清理）
```

**VENC 主码流 (H.264, 用于 RTSP + 录像)**：
```cpp
VENC_CHN_ATTR_S venc_attr;
venc_attr.stVencAttr.enType = RK_CODEC_TYPE_H264;
venc_attr.stVencAttr.u32PicWidth = 1280;
venc_attr.stVencAttr.u32PicHeight = 720;
venc_attr.stVencAttr.imageType = IMAGE_TYPE_NV12;
venc_attr.stRcAttr.enRcMode = VENC_RC_MODE_H264CBR;
venc_attr.stRcAttr.stH264Cbr.u32BitRate = 500;   // 500 kbps
venc_attr.stRcAttr.stH264Cbr.u32Gop = 30;
```

**VENC 子码流 (MJPEG, 用于 Web MJPEG 流)**：
```cpp
VENC_CHN_ATTR_S venc_mjpeg_attr;
venc_mjpeg_attr.stVencAttr.enType = RK_CODEC_TYPE_JPEG;
venc_mjpeg_attr.stVencAttr.u32PicWidth = 640;
venc_mjpeg_attr.stVencAttr.u32PicHeight = 360;
venc_mjpeg_attr.stVencAttr.imageType = IMAGE_TYPE_NV12;
```

**录像方案**：
- VENC H.264 裸流 → ffmpeg libavformat 封装为 MP4
- 按 5 分钟分段（或按文件大小 100MB）
- 独立线程从 VENC 取编码帧 → mux 到 MP4 → 写入磁盘
- 2GB 存储上限：std::filesystem 扫描目录，按时间排序删除旧文件

**RTSP 方案**：
- RkMedia 内置 RTSP server（通过 librtsp.a 静态库）
- 推流地址：`rtsp://<设备IP>:8554/live/main_stream`
- 如果需要子码流：第二路 VENC 绑定第二个 RTSP 端口
- 备选方案：live555（开源，API 更灵活但集成复杂）

### 4.5 Web Server Module (`web/`)

```
web/
├── http_server.h/cpp           -- HTTP 服务主入口
├── api_handlers.h/cpp          -- REST API 路由处理
├── mjpeg_handler.h/cpp         -- MJPEG 流 multipart 响应
├── static_pages.h/cpp          -- 内嵌 HTML 页面
└── ws_handler.h/cpp            -- WebSocket（实时推送检测结果，可选）
```

**技术选型**: cpp-httplib (MIT 协议, header-only)

**路由设计**：

| 方法 | 路径 | 功能 |
|------|------|------|
| GET | `/` | 配置管理页面 (HTML) |
| GET | `/monitor` | 监控页面 (HTML) |
| GET | `/recordings` | 录像管理页面 (HTML) |
| GET | `/video_feed` | MJPEG 视频流 (multipart/x-mixed-replace) |
| GET | `/api/status` | 系统状态 JSON |
| GET | `/api/config` | 获取配置 JSON |
| POST | `/api/config` | 更新配置 JSON |
| POST | `/api/recording` | 开关录像 |
| POST | `/api/simulate` | 碗状态仿真 |
| GET | `/api/recordings` | 录像文件列表 |
| GET | `/recordings/<name>` | 录像文件下载/播放 |
| DELETE | `/api/recordings/<name>` | 删除录像文件 |
| WS | `/ws/events` | 实时事件推送（检测结果、碗状态） |

**前端页面**：直接内嵌现有 HTML/JS/CSS（从 Python 版迁移），无需修改业务逻辑。

**MJPEG 实现**：
```cpp
// 从 VENC MJPEG 通道获取编码后的 JPEG 帧
MEDIA_BUFFER jpeg_buf = RK_MPI_SYS_GetMediaBuffer(RK_ID_VENC, MJPEG_CHN, timeout);
// 写入 HTTP multipart 响应
res.set_content_type("multipart/x-mixed-replace; boundary=frame");
res.body << "--frame\r\nContent-Type: image/jpeg\r\n\r\n";
res.body.write(jpeg_data, jpeg_size);
res.body << "\r\n";
```

### 4.6 Business Logic Module (`business/`)

```
business/
├── application.h/cpp           -- 应用主控（替代 NoodleCamApp）
├── customer_logic.h/cpp        -- 客户检测业务（面积趋势 + 冷却 + 语音触发）
├── bowl_logic.h/cpp            -- 碗位业务（多帧投票 + 防抖 + 录像联动 + 事件上报）
├── recorder_control.h/cpp      -- 录像控制（碗状态 → start/stop）
└── config_manager.h/cpp        -- 配置热重载（inotify 文件监控）
```

**主循环（替代 Python main loop）**：
```cpp
void Application::run() {
    while (running_) {
        // 1. 从 RkMedia 管线获取最新推理结果（异步，非阻塞）
        auto detections = ai_engine_->get_latest_results();

        // 2. 客户检测 → 语音触发
        bool customer_triggered = customer_logic_->update(detections);
        if (customer_triggered) {
            audio_->play("customer_approach");
        }

        // 3. 碗位检测 → 事件上报 + 录像控制
        auto events = bowl_logic_->update(detections);
        for (auto& ev : events) {
            backend_client_->send_bowl_status(ev);
        }

        // 4. 录像控制
        bool any_bowl = bowl_logic_->any_bowl_present();
        if (simulate_bowl_override_.has_value()) {
            any_bowl = simulate_bowl_override_.value();
        }
        if (recorder_->is_enabled() && any_bowl) {
            recorder_->start();
        } else if (!any_bowl) {
            recorder_->stop();
        }

        // 5. 更新共享状态（供 Web API 读取）
        update_app_state(detections, any_bowl);

        // 6. 配置热重载检查（inotify 事件驱动，非轮询）
        config_manager_->check_reload();

        // 7. 帧率控制（不需要！管线由硬件驱动）
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}
```

**关键改进**：
- 不再有主循环逐帧轮询 → 改为事件驱动 + 定时轮询结合
- 推理结果由 RKNN 管线异步填充
- 配置热重载用 `inotify` 替代 `stat()` 轮询（更高效）
- OSD 叠加由硬件 RGA/OSD 模块处理（不在主循环逐帧画）

### 4.7 Audio Module (`audio/`)

```
audio/
├── tts_player.h/cpp            -- TTS 语音播放（调用 edge-tts 预合成）
└── audio_clips/                -- WAV 音频文件目录
```

**简化方案**：
- 预合成 WAV 在部署时完成（Python 脚本或手动）
- C++ 侧仅负责播放：`system("aplay -q audio_clips/customer_approach.wav &")`
- 或使用 ALSA 库直接播放（避免 shell 调用开销）
- 后续可集成 Rockchip AENC 硬件音频编码用于双向语音

### 4.8 Backend Client (`backend/`)

```
backend/
└── http_client.h/cpp           -- HTTP POST 通信 + 重试队列
```

**功能**：
- HTTP POST `/device/bowl_status` — 碗状态变化事件
- HTTP POST `/device/heartbeat` — 周期性心跳
- 失败重试：std::queue 缓存，独立线程重试
- 复用 cpp-httplib 进行 HTTP 通信

---

## 5. 构建系统

### 5.1 推荐：CMake

```
noodle_cam_cpp/
├── CMakeLists.txt
├── cmake/
│   └── FindRKMedia.cmake       -- 查找 RkMedia 库
├── src/
│   ├── main.cpp
│   ├── camera/
│   ├── ai/
│   ├── overlay/
│   ├── video/
│   ├── web/
│   ├── audio/
│   ├── business/
│   └── backend/
├── include/
│   └── noodle_cam/
│       └── ... (头文件)
├── third_party/
│   ├── cpp-httplib/            -- git submodule
│   ├── nlohmann/               -- git submodule
│   └── spdlog/                 -- git submodule
├── web/                        -- 前端 HTML/JS/CSS (从 Python 版复制)
├── models/                     -- RKNN 模型文件
├── audio_clips/                -- WAV 语音文件
├── config/
│   └── default_config.json
├── test/                       -- Google Test 单元测试
└── docs/
    └── design.md
```

**CMakeLists.txt 核心**：
```cmake
cmake_minimum_required(VERSION 3.16)
project(noodle_cam VERSION 2.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 第三方 header-only 库
add_subdirectory(third_party)

# RkMedia 链接
find_package(RKMedia REQUIRED)

# 可执行文件
add_executable(noodle_cam
    src/main.cpp
    src/camera/camera_manager.cpp
    src/ai/rknn_inference.cpp
    src/ai/yolo_postprocess.cpp
    src/ai/customer_detector.cpp
    src/ai/bowl_detector.cpp
    src/overlay/osd_renderer.cpp
    src/video/encoder_manager.cpp
    src/video/rtsp_server.cpp
    src/video/recorder.cpp
    src/video/storage_manager.cpp
    src/web/http_server.cpp
    src/audio/tts_player.cpp
    src/business/application.cpp
    src/business/customer_logic.cpp
    src/business/bowl_logic.cpp
    src/business/config_manager.cpp
    src/backend/http_client.cpp
)

target_include_directories(noodle_cam PRIVATE include)
target_link_libraries(noodle_cam
    PRIVATE
    rkmedia
    rknnrt
    avformat avcodec avutil    # ffmpeg
    asound                     # ALSA
    pthread
    cpp-httplib
    nlohmann_json
    spdlog
)
```

### 5.2 交叉编译

```bash
# 使用 Rockchip SDK 工具链
source /path/to/rv1126_sdk/build.sh
export CC=aarch64-linux-gnu-gcc
export CXX=aarch64-linux-gnu-g++

mkdir build && cd build
cmake .. \
    -DCMAKE_TOOLCHAIN_FILE=../cmake/rv1126_toolchain.cmake \
    -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

---

## 6. 配置文件

沿用现有 `config.json` 格式，新增 RkMedia 相关参数：

```json
{
  "device_name": "NoodleCam-01",
  "camera": {
    "video_node": "rkispp_scale0",
    "width": 1280,
    "height": 720,
    "iq_file": "/etc/iqfiles/imx415_default_default.json",
    "sensor_exposure": null,
    "sensor_gain": null
  },
  "vision": {
    "model_path": "models/yolov26s_rv1126.rknn",
    "confidence_threshold": 0.5,
    "inference_interval": 1,
    "customer_roi": {"x1": 90, "y1": 112, "x2": 969, "y2": 679},
    "bowl_rois": [],
    "vote_frames": 5,
    "vote_threshold": 4,
    "debounce_seconds": 2.0,
    "show_customer_roi": true,
    "show_bowl_rois": true
  },
  "video": {
    "main_stream": {
      "width": 1280,
      "height": 720,
      "bitrate_kbps": 500,
      "fps": 15,
      "gop": 30
    },
    "sub_stream": {
      "width": 640,
      "height": 360,
      "quality": 85
    },
    "rtsp_enabled": true,
    "rtsp_port": 8554,
    "record_enabled": true,
    "record_dir": "recordings",
    "max_storage_gb": 2,
    "segment_minutes": 5
  },
  "audio": {
    "volume": 80,
    "audio_dir": "audio_clips",
    "messages": {
      "customer_approach": "请拿碗放在碗托上",
      "meal_ready": "您的餐已准备好，请取餐",
      "bowl_placed": "已检测到放碗",
      "bowl_removed": "碗已取走，请慢用"
    }
  },
  "backend": {
    "url": "http://localhost:5000",
    "heartbeat_interval": 30
  },
  "web": {
    "host": "0.0.0.0",
    "port": 8090
  }
}
```

---

## 7. RKNN 模型准备

### 7.1 模型转换流程

```
PyTorch YOLOv26s.pt
    → ONNX (opset=12, simplify)
    → RKNN Toolkit2 (PC 端)
    → yolov26s_rv1126.rknn (量化 INT8)
```

### 7.2 转换脚本 (PC 上运行)：

```python
from rknn.api import RKNN

rknn = RKNN()
rknn.config(
    mean_values=[[0, 0, 0]],
    std_values=[[255, 255, 255]],
    target_platform="rv1126",
    optimization_level=3,
    quantized_dtype="asymmetric_quantized-u8",
)

ret = rknn.load_onnx(model="yolov26s.onnx")
ret = rknn.build(do_quantization=True, dataset="dataset.txt")
ret = rknn.export_rknn("yolov26s_rv1126.rknn")

# 精度分析（可选）
ret = rknn.accuracy_analysis(inputs=["dataset.txt"], target="rv1126")
```

### 7.3 NPU 性能预估

| 模型 | 输入 | NPU 推理时间 | 帧率 |
|------|------|------------|------|
| YOLOv26s INT8 | 640×640 | ~35ms | ~28 FPS |
| YOLOv26n INT8 | 640×640 | ~15ms | ~60 FPS |
| YOLOv26s FP16 | 640×640 | ~70ms | ~14 FPS |

建议使用 **YOLOv26n INT8** 以获得最佳实时性，或 **YOLOv26s INT8** 以获得更好的精度。
注意：YOLOv26 转换为 RKNN 时需确保 ONNX 导出时结构已简化（算子融合），具体转换参数请参考对应 YOLOv26 的导出说明。

---

## 8. 性能对比与目标

| 指标 | Python (当前) | C++ (目标) | 改善倍数 |
|------|--------------|-----------|---------|
| AI 推理帧率 | ~5 FPS (ONNX CPU) | ~25 FPS (NPU) | **5×** |
| 视频编码 | CPU libx264 | 硬件 VENC | **10×** CPU 节省 |
| 内存占用 | ~200 MB | ~60 MB | **3.3×** 节省 |
| 启动时间 | ~5s (Python import) | ~1s | **5×** |
| 整体 CPU 占用 | 80%+ | 20-30% | **3×** 降低 |
| 视频延迟 | ~200ms | ~50ms | **4×** 降低 |
| MJPEG 输出帧率 | ~5 FPS | ~15 FPS | **3×** |

---

## 9. 实施计划

### 9.0 当前仓库落地实现计划（2026-05-18）

当前仓库仅包含本文档，还没有源码、构建系统或 Rockchip SDK 依赖。为了让迁移工作可持续推进，第一步不直接编写强依赖 RV1126B 的不可编译代码，而是先建立可在开发机编译运行的 C++ 应用骨架，并把硬件相关能力隔离在模块边界内。

**本次实现范围**：

- 创建 CMake 工程、`include/noodle_cam` 公共头文件和 `src/*` 模块目录。
- 实现 `Application` 主控、配置加载、共享运行状态、客户/碗检测业务逻辑的基础闭环。
- 实现仿真 `CameraManager` 与 `RknnInference`，周期性产生帧和检测结果，用于本机验证业务流程。
- 实现轻量 HTTP 服务，提供 `/`、`/api/status`、`/api/config`、`/api/simulate`，先满足状态观察和碗状态仿真。
- 实现 `Recorder`、`BackendClient`、`TtsPlayer` 的可替换占位实现，记录状态但不依赖硬件编码、外部后端或 ALSA。
- 保留后续 RV1126B 上板替换点：`camera_manager` 替换为 RkMedia VI/AIQ，`rknn_inference` 替换为 RKNN C API，`recorder` 替换为 VENC+MP4 muxer，`http_server` 可替换/增强为 cpp-httplib。

**验收标准**：

- `cmake -S . -B build && cmake --build build` 在开发机通过。
- 运行 `./build/noodle_cam --config config/default_config.json` 后，应用能启动仿真管线和 HTTP 服务。
- `GET /api/status` 返回设备名、运行状态、帧号、检测数量、碗状态、录像状态。
- `POST /api/simulate` 可用 `{"bowl_present":true}` 或 `{"bowl_present":false}` 覆盖碗状态，验证录像联动逻辑。

**后续增量顺序**：

1. 在 RV1126B 设备上接入 RkMedia VI→VENC，保持 `CameraManager` 对外 API 不变。
2. 接入 RKNN C API 并替换仿真推理，保持 `Detection` 数据结构不变。
3. 增加 VENC H.264/RTSP/MJPEG 真实输出。
4. 迁移 Python 版前端页面和录像管理 API。
5. 引入真实配置热重载、存储清理、TTS 播放与后端重试队列。

### Phase 1：基础管线（2-3 周）

- [ ] 搭建 CMake 构建系统 + 交叉编译环境
- [ ] 实现 Camera Module (VI + ISP AIQ)
- [ ] 实现 VENC + RTSP 推流 (验证视频通路)
- [ ] 实现基本 main 函数（启动/停止管线）
- [ ] **验证**: RTSP 拉流能看到画面

### Phase 2：AI 推理集成（1-2 周）

- [ ] 转换 YOLOv26s 模型为 RKNN
- [ ] 实现 RKNN Inference 模块
- [ ] 实现 YOLO 后处理（解码/NMS）
- [ ] 集成到管线（VI → RGA → RKNN）
- [ ] **验证**: 检测结果正确输出

### Phase 3：业务逻辑（1 周）

- [ ] 实现 Customer/Bowl 检测逻辑
- [ ] 实现 OSD 叠加（检测框 + ROI + 设备信息）
- [ ] 实现录像控制（碗状态 → start/stop）
- [ ] 实现 Backend HTTP Client
- [ ] **验证**: 完整业务流程通

### Phase 4：Web 服务（1 周）

- [ ] 实现 HTTP Server + REST API
- [ ] 实现 MJPEG 流（从 VENC MJPEG 通道）
- [ ] 迁移前端 HTML/JS 页面
- [ ] 实现录像管理 API
- [ ] **验证**: Web 全功能

### Phase 5：完善与优化（1 周）

- [ ] 实现 Audio TTS Player
- [ ] 实现 ConfigManager (inotify 热重载)
- [ ] 实现 StorageManager (2GB 循环清理)
- [ ] 单元测试
- [ ] 压力测试 / 长时间运行稳定性
- [ ] 文档

### Phase 6：部署（3 天）

- [ ] 交叉编译 + 打包
- [ ] 编写 systemd 服务文件
- [ ] 烧录测试
- [ ] 性能基准对比

---

## 10. 风险与缓解

| 风险 | 影响 | 缓解措施 |
|------|------|---------|
| RkMedia RTSP librtsp.a 闭源 | Buildroot 依赖 | 备选方案：live555 开源 RTSP |
| RKNN 模型转换精度损失 | 检测率下降 | 先量化评估，必要时用 FP16 |
| ISP AIQ 与外部 rkaiq 冲突 | 画面异常 | 停止外部 rkaiq，RkMedia 内置 AIQ |
| cpp-httplib 大文件性能 | MJPEG 卡顿 | 分块传输 + 零拷贝 buffer |
| NV12 格式不熟悉 | 开发效率下降 | Phase 1 专注验证 Video 通路 |
| Debian vs Buildroot | 库兼容性 | 目前设备是 Debian，librtsp 可能不可用，直接用 live555 |

---

## 11. 关键参考资料

| 资料 | 来源 |
|------|------|
| RkMedia 开发指南（中文） | `rkmedia/doc/zh_cn/Rockchip_Developer_Guide_Linux_RKMedia_CN.md` |
| 官方 IPC 示例 | `rkmedia/examples/rkmedia_vi_venc_rtsp_test.c` |
| AI+RTSP 示例 | `rkmedia/examples/rkmedia_vi_rknn_venc_rtsp_test.c` |
| OSD 叠加示例 | `rkmedia/examples/rkmedia_venc_osd_test.c` |
| RKNN C API 文档 | `rockchip-linux/rknn-toolkit2` doc/ 目录 |
| RV1126B 硬件手册 | `docs/小宇智联-RV1126B+IPC机芯硬件开发手册-260416.pdf` |
| MPP 开发指南 | Rockchip SDK `docs/` 目录 |
| live555 RTSP | https://github.com/xanview/live555 |
| cpp-httplib | https://github.com/yhirose/cpp-httplib |
