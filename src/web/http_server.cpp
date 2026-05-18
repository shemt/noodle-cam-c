#include "noodle_cam/http_server.h"

#include <algorithm>
#include <cerrno>
#include <array>
#include <cctype>
#include <ctime>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

namespace noodle_cam {
namespace {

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

std::string bool_json(bool value) {
    return value ? "true" : "false";
}

std::string status_json(const AppStatus& status) {
    std::ostringstream out;
    out << "{\"device_name\":\"" << json_escape(status.device_name) << "\",";
    out << "\"running\":" << bool_json(status.running) << ",";
    out << "\"camera_mode\":\"" << json_escape(status.camera_mode) << "\",";
    out << "\"frame_id\":" << status.frame_id << ",";
    out << "\"customer_present\":" << bool_json(status.customer_present) << ",";
    out << "\"any_bowl_present\":" << bool_json(status.any_bowl_present) << ",";
    out << "\"recording_enabled\":" << bool_json(status.recording_enabled) << ",";
    out << "\"recording\":" << bool_json(status.recording) << ",";
    out << "\"current_recording\":\"" << json_escape(status.current_recording) << "\",";
    out << "\"bowls\":[";
    for (std::size_t i = 0; i < status.bowls_present.size(); ++i) {
        if (i) out << ",";
        out << bool_json(status.bowls_present[i]);
    }
    out << "],\"detections\":[";
    for (std::size_t i = 0; i < status.detections.size(); ++i) {
        const auto& detection = status.detections[i];
        if (i) out << ",";
        out << "{\"label\":\"" << json_escape(detection.label) << "\","
            << "\"confidence\":" << detection.confidence << ","
            << "\"box\":{\"x\":" << detection.box.x << ",\"y\":" << detection.box.y
            << ",\"w\":" << detection.box.w << ",\"h\":" << detection.box.h << "}}";
    }
    out << "]}";
    return out.str();
}

std::string http_response(int code, const std::string& type, const std::string& body) {
    std::string reason = "OK";
    if (code == 400) reason = "Bad Request";
    if (code == 404) reason = "Not Found";
    if (code == 500) reason = "Internal Server Error";

    std::ostringstream out;
    out << "HTTP/1.1 " << code << " " << reason << "\r\n";
    out << "Content-Type: " << type << "\r\n";
    out << "Content-Length: " << body.size() << "\r\n";
    out << "Connection: close\r\n\r\n";
    out << body;
    return out.str();
}

std::string http_file_response(const std::string& type, const std::string& body, const std::string& filename) {
    std::ostringstream out;
    out << "HTTP/1.1 200 OK\r\n";
    out << "Content-Type: " << type << "\r\n";
    out << "Content-Length: " << body.size() << "\r\n";
    out << "Content-Disposition: inline; filename=\"" << json_escape(filename) << "\"\r\n";
    out << "Accept-Ranges: none\r\n";
    out << "Connection: close\r\n\r\n";
    out << body;
    return out.str();
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

std::string url_decode(const std::string& value) {
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size()) {
            const int hi = hex_value(value[i + 1]);
            const int lo = hex_value(value[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(value[i] == '+' ? ' ' : value[i]);
    }
    return out;
}

std::string mime_for_recording(const std::string& name) {
    if (name.size() >= 4 && name.substr(name.size() - 4) == ".mp4") {
        return "video/mp4";
    }
    if (name.size() >= 5 && name.substr(name.size() - 5) == ".h264") {
        return "video/h264";
    }
    return "application/octet-stream";
}

std::optional<std::string> read_binary_file(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        return std::nullopt;
    }
    std::ostringstream buffer;
    buffer << input.rdbuf();
    return buffer.str();
}

std::uint8_t clamp_u8(int value) {
    if (value < 0) return 0;
    if (value > 255) return 255;
    return static_cast<std::uint8_t>(value);
}

void put_le16(std::string& out, std::uint16_t value) {
    out.push_back(static_cast<char>(value & 0xff));
    out.push_back(static_cast<char>((value >> 8) & 0xff));
}

void put_le32(std::string& out, std::uint32_t value) {
    out.push_back(static_cast<char>(value & 0xff));
    out.push_back(static_cast<char>((value >> 8) & 0xff));
    out.push_back(static_cast<char>((value >> 16) & 0xff));
    out.push_back(static_cast<char>((value >> 24) & 0xff));
}

struct Rgb {
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;
};

void set_pixel(std::vector<std::uint8_t>& rgb, int width, int height, int x, int y, Rgb color) {
    if (x < 0 || y < 0 || x >= width || y >= height) {
        return;
    }
    const auto idx = (static_cast<std::size_t>(y) * width + x) * 3U;
    if (idx + 2 >= rgb.size()) {
        return;
    }
    rgb[idx + 0] = color.r;
    rgb[idx + 1] = color.g;
    rgb[idx + 2] = color.b;
}

void fill_rect(std::vector<std::uint8_t>& rgb, int width, int height, Rect rect, Rgb color) {
    const int x0 = std::max(0, rect.x);
    const int y0 = std::max(0, rect.y);
    const int x1 = std::min(width, rect.x + rect.w);
    const int y1 = std::min(height, rect.y + rect.h);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            set_pixel(rgb, width, height, x, y, color);
        }
    }
}

void draw_rect(std::vector<std::uint8_t>& rgb, int width, int height, Rect rect, Rgb color, int thickness = 3) {
    for (int t = 0; t < thickness; ++t) {
        for (int x = rect.x; x < rect.x + rect.w; ++x) {
            set_pixel(rgb, width, height, x, rect.y + t, color);
            set_pixel(rgb, width, height, x, rect.y + rect.h - 1 - t, color);
        }
        for (int y = rect.y; y < rect.y + rect.h; ++y) {
            set_pixel(rgb, width, height, rect.x + t, y, color);
            set_pixel(rgb, width, height, rect.x + rect.w - 1 - t, y, color);
        }
    }
}

std::array<std::uint8_t, 7> glyph(char ch) {
    switch (static_cast<char>(std::toupper(static_cast<unsigned char>(ch)))) {
        case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
        case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
        case '2': return {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F};
        case '3': return {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
        case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
        case '5': return {0x1F, 0x10, 0x10, 0x1E, 0x01, 0x01, 0x1E};
        case '6': return {0x0E, 0x10, 0x10, 0x1E, 0x11, 0x11, 0x0E};
        case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
        case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
        case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x0E};
        case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
        case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
        case 'D': return {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E};
        case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
        case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
        case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
        case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
        case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
        case 'J': return {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
        case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
        case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
        case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
        case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
        case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
        case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
        case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
        case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
        case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
        case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
        case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
        case 'V': return {0x11, 0x11, 0x11, 0x11, 0x0A, 0x0A, 0x04};
        case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
        case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
        case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
        case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
        case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
        case ':': return {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
        case '/': return {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10};
        case ' ': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
        default: return {0x1F, 0x11, 0x15, 0x15, 0x15, 0x11, 0x1F};
    }
}

void draw_text(std::vector<std::uint8_t>& rgb, int width, int height, int x, int y, const std::string& text, Rgb color, int scale) {
    int cursor = x;
    for (const char ch : text) {
        const auto bits = glyph(ch);
        for (int row = 0; row < 7; ++row) {
            for (int col = 0; col < 5; ++col) {
                if ((bits[row] >> (4 - col)) & 1U) {
                    fill_rect(rgb, width, height, {cursor + col * scale, y + row * scale, scale, scale}, color);
                }
            }
        }
        cursor += 6 * scale;
    }
}

std::string current_time_text() {
    const auto now = std::chrono::system_clock::now();
    const auto t = std::chrono::system_clock::to_time_t(now);
    char buffer[32] {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", std::localtime(&t));
    return buffer;
}

Rect scale_rect(Rect rect, double scale_x, double scale_y) {
    return {
        static_cast<int>(rect.x * scale_x),
        static_cast<int>(rect.y * scale_y),
        std::max(1, static_cast<int>(rect.w * scale_x)),
        std::max(1, static_cast<int>(rect.h * scale_y))
    };
}

std::vector<std::uint8_t> frame_to_rgb(const Frame& frame, int width, int height) {
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(width) * height * 3U, 0);

    for (int y = 0; y < height; ++y) {
        const int src_y = std::min(frame.height - 1, y * frame.height / height);
        for (int x = 0; x < width; ++x) {
            const int src_x = std::min(frame.width - 1, x * frame.width / width);
            std::uint8_t r = 0;
            std::uint8_t g = 0;
            std::uint8_t b = 0;

            if (frame.pixel_format == "RGB24") {
                const auto idx = (static_cast<std::size_t>(src_y) * frame.width + src_x) * 3U;
                if (idx + 2 < frame.data.size()) {
                    r = frame.data[idx + 0];
                    g = frame.data[idx + 1];
                    b = frame.data[idx + 2];
                }
            } else if (frame.pixel_format == "UYVY") {
                const auto pair = (static_cast<std::size_t>(src_y) * frame.width + (src_x & ~1)) * 2U;
                if (pair + 3 < frame.data.size()) {
                    const int u = frame.data[pair + 0] - 128;
                    const int yy = frame.data[pair + (src_x % 2 == 0 ? 1 : 3)];
                    const int v = frame.data[pair + 2] - 128;
                    r = clamp_u8(yy + ((359 * v) >> 8));
                    g = clamp_u8(yy - ((88 * u + 183 * v) >> 8));
                    b = clamp_u8(yy + ((454 * u) >> 8));
                }
            } else {
                const auto y_index = static_cast<std::size_t>(src_y) * frame.width + src_x;
                const auto uv_index = static_cast<std::size_t>(frame.width) * frame.height +
                                      static_cast<std::size_t>(src_y / 2) * frame.width + (src_x & ~1);
                if (y_index < frame.data.size() && uv_index + 1 < frame.data.size()) {
                    const int yy = frame.data[y_index];
                    const int u = frame.data[uv_index] - 128;
                    const int v = frame.data[uv_index + 1] - 128;
                    r = clamp_u8(yy + ((359 * v) >> 8));
                    g = clamp_u8(yy - ((88 * u + 183 * v) >> 8));
                    b = clamp_u8(yy + ((454 * u) >> 8));
                }
            }

            const auto dst = (static_cast<std::size_t>(y) * width + x) * 3U;
            rgb[dst + 0] = r;
            rgb[dst + 1] = g;
            rgb[dst + 2] = b;
        }
    }
    return rgb;
}

std::string frame_to_bmp(const Frame& frame, const AppStatus& status, const Config& config) {
    if (frame.width <= 0 || frame.height <= 0 || frame.data.empty()) {
        return {};
    }

    const int width = std::max(1, std::min(std::max(160, config.web.preview_width), frame.width));
    const int height = std::max(1, std::min(std::max(90, config.web.preview_height), frame.height));
    const double scale_x = static_cast<double>(width) / static_cast<double>(frame.width);
    const double scale_y = static_cast<double>(height) / static_cast<double>(frame.height);
    auto rgb = frame_to_rgb(frame, width, height);

    if (config.vision.show_customer_roi) {
        draw_rect(rgb, width, height, scale_rect(config.vision.customer_roi, scale_x, scale_y), {255, 210, 0}, 2);
    }
    if (config.vision.show_bowl_rois) {
        for (std::size_t i = 0; i < config.vision.bowl_rois.size(); ++i) {
            draw_rect(rgb, width, height, scale_rect(config.vision.bowl_rois[i], scale_x, scale_y), status.bowls_present[i] ? Rgb{0, 220, 90} : Rgb{0, 150, 255}, 2);
        }
    }
    if (config.vision.show_detection_boxes) {
        for (const auto& detection : status.detections) {
            const auto color = detection.label == "person" ? Rgb{255, 80, 80} : Rgb{80, 255, 120};
            const auto box = scale_rect(detection.box, scale_x, scale_y);
            draw_rect(rgb, width, height, box, color, 2);
            draw_text(rgb, width, height, box.x, std::max(0, box.y - 18), detection.label, color, 2);
        }
    }

    const std::string osd = status.device_name + " " + current_time_text();
    const int scale = width >= 960 ? 3 : 2;
    const int text_w = static_cast<int>(osd.size()) * 6 * scale;
    const int text_h = 7 * scale;
    const int osd_x = std::max(0, width - text_w - 24);
    fill_rect(rgb, width, height, {osd_x - 8, 12, text_w + 16, text_h + 16}, {20, 20, 20});
    draw_text(rgb, width, height, osd_x, 20, osd, {255, 255, 255}, scale);

    const int row_stride = ((width * 3 + 3) / 4) * 4;
    const std::uint32_t pixel_bytes = static_cast<std::uint32_t>(row_stride * height);
    const std::uint32_t file_size = 54U + pixel_bytes;

    std::string out;
    out.reserve(file_size);
    out.push_back('B');
    out.push_back('M');
    put_le32(out, file_size);
    put_le16(out, 0);
    put_le16(out, 0);
    put_le32(out, 54);
    put_le32(out, 40);
    put_le32(out, static_cast<std::uint32_t>(width));
    put_le32(out, static_cast<std::uint32_t>(height));
    put_le16(out, 1);
    put_le16(out, 24);
    put_le32(out, 0);
    put_le32(out, pixel_bytes);
    put_le32(out, 2835);
    put_le32(out, 2835);
    put_le32(out, 0);
    put_le32(out, 0);

    std::vector<std::uint8_t> row(static_cast<std::size_t>(row_stride), 0);
    for (int y = height - 1; y >= 0; --y) {
        std::fill(row.begin(), row.end(), 0);
        for (int x = 0; x < width; ++x) {
            const auto src = (static_cast<std::size_t>(y) * width + x) * 3U;
            const auto dst = static_cast<std::size_t>(x) * 3U;
            row[dst + 0] = rgb[src + 2];
            row[dst + 1] = rgb[src + 1];
            row[dst + 2] = rgb[src + 0];
        }
        out.append(reinterpret_cast<const char*>(row.data()), row.size());
    }
    return out;
}

std::string monitor_page(const WebConfig& config) {
    const int preview_fps = std::clamp(config.preview_fps, 1, 30);
    const int preview_interval_ms = 1000 / preview_fps;
    std::ostringstream out;
    out << R"HTML(<!doctype html><html lang="zh-CN"><meta charset="utf-8">
<title>NoodleCam 监控</title>
<style>
body{margin:0;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",sans-serif;background:#101418;color:#eef2f6}
header{display:flex;gap:16px;align-items:center;padding:14px 18px;background:#1b232c}
a{color:#80c7ff}.layout{display:grid;grid-template-columns:1fr 360px;gap:16px;padding:16px}
.video{position:relative;background:#202a34;border:1px solid #334455;aspect-ratio:16/9;overflow:hidden}
.video img{width:100%;height:100%;object-fit:contain;display:block}
.osd{position:absolute;right:16px;top:16px;background:rgba(0,0,0,.66);padding:8px 12px;border-radius:4px}
.panel{background:#18212a;border:1px solid #334455;padding:14px;border-radius:6px}
button{margin:4px 4px 4px 0;padding:8px 10px}
pre{white-space:pre-wrap}
</style>
<header><strong>NoodleCam 监控页</strong><a href="/config">配置页</a><a href="/recordings">录像管理</a></header>
<main class="layout"><section class="video"><img id="frame" src="/api/frame.bmp"><div class="osd" id="osd">加载中</div></section>
<aside class="panel"><h3>检测状态</h3><pre id="status"></pre>
<button onclick="post('/api/recording','{\"enabled\":true}')">开启录像</button>
<button onclick="post('/api/recording','{\"enabled\":false}')">关闭录像</button>
<button onclick="post('/api/simulate_bowl','{\"enabled\":true,\"present\":true}')">仿真有碗</button>
<button onclick="post('/api/simulate_bowl','{\"enabled\":true,\"present\":false}')">仿真无碗</button>
<button onclick="post('/api/simulate_bowl','{\"enabled\":false}')">关闭仿真</button></aside></main>
<script>
const previewIntervalMs=)HTML" << preview_interval_ms << R"HTML(;
let frameTimer=0;
async function refreshStatus(){const s=await (await fetch('/api/status')).json();status.textContent=JSON.stringify(s,null,2);osd.textContent=s.device_name+' '+new Date().toLocaleString();}
function queueFrame(delay){clearTimeout(frameTimer);frameTimer=setTimeout(loadFrame,delay);}
function loadFrame(){frame.onload=()=>queueFrame(previewIntervalMs);frame.onerror=()=>queueFrame(1000);frame.src='/api/frame.bmp?t='+Date.now();}
async function post(url,body){await fetch(url,{method:'POST',headers:{'Content-Type':'application/json'},body});refreshStatus();}
setInterval(refreshStatus,1000);refreshStatus();loadFrame();
</script></html>)HTML";
    return out.str();
}

std::string config_page(const std::string& config_json) {
    return "<!doctype html><html lang=\"zh-CN\"><meta charset=\"utf-8\"><title>NoodleCam 配置</title>"
           "<style>body{font-family:-apple-system,BlinkMacSystemFont,\"Segoe UI\",sans-serif;margin:20px}"
           "textarea{width:100%;height:70vh;font-family:monospace}button{padding:8px 12px}</style>"
           "<h1 style=\"color:#0969da\">NoodleCam 配置页</h1><p><a href=\"/\">返回监控</a></p>"
           "<textarea id=\"cfg\">" + config_json + "</textarea><br>"
           "<button onclick=\"save()\">保存配置</button><pre id=\"msg\"></pre>"
           "<script>async function save(){let r=await fetch('/api/config',{method:'POST',headers:{'Content-Type':'application/json'},body:cfg.value});msg.textContent=await r.text();}</script></html>";
}

std::string recordings_page() {
    return R"HTML(<!doctype html><html lang="zh-CN"><meta charset="utf-8"><title>录像管理</title>
<style>body{font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",sans-serif;margin:20px}button{padding:6px 10px}</style>
<h1>录像管理页</h1><p><a href="/">返回监控</a></p><table border="1" cellspacing="0" cellpadding="8"><tbody id="list"></tbody></table>
<script>
async function load(){const files=await (await fetch('/api/recordings')).json();list.innerHTML='<tr><th>文件</th><th>大小</th><th>操作</th></tr>'+files.map(f=>`<tr><td><a href="/recordings/${encodeURIComponent(f.name)}">${f.name}</a></td><td>${f.size}</td><td><button onclick="del('${f.name}')">删除</button></td></tr>`).join('');}
async function del(n){await fetch('/api/recordings/'+encodeURIComponent(n),{method:'DELETE'});load();}
load();
</script></html>)HTML";
}

bool body_bool(const std::string& body, const std::string& key, bool fallback) {
    const auto pos = body.find("\"" + key + "\"");
    if (pos == std::string::npos) return fallback;
    const auto rest = body.substr(pos);
    if (rest.find("true") != std::string::npos) return true;
    if (rest.find("false") != std::string::npos) return false;
    return fallback;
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
    thread_ = std::thread(&HttpServer::serve, this);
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
    if (thread_.joinable()) {
        thread_.join();
    }
}

void HttpServer::serve() {
    server_fd_ = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd_ < 0) {
        std::cerr << "[Web] 创建 socket 失败\n";
        return;
    }
    int enabled = 1;
    setsockopt(server_fd_, SOL_SOCKET, SO_REUSEADDR, &enabled, sizeof(enabled));

    sockaddr_in address {};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(config_.port));
    address.sin_addr.s_addr = INADDR_ANY;
    if (config_.host != "0.0.0.0") {
        inet_pton(AF_INET, config_.host.c_str(), &address.sin_addr);
    }
    if (bind(server_fd_, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        std::cerr << "[Web] 绑定端口失败: " << std::strerror(errno) << "\n";
        return;
    }
    if (listen(server_fd_, 16) < 0) {
        std::cerr << "[Web] listen 失败\n";
        return;
    }
    std::cout << "[Web] http://" << config_.host << ":" << config_.port << "\n";

    while (running_.load()) {
        const int client = accept(server_fd_, nullptr, nullptr);
        if (client < 0) {
            continue;
        }
        handle_client(client);
        close(client);
    }
}

void HttpServer::handle_client(int client_fd) {
    std::string request(16384, '\0');
    const auto n = recv(client_fd, request.data(), request.size(), 0);
    if (n <= 0) return;
    request.resize(static_cast<std::size_t>(n));

    const auto line_end = request.find("\r\n");
    std::istringstream line(request.substr(0, line_end));
    std::string method;
    std::string path;
    line >> method >> path;
    const auto body_pos = request.find("\r\n\r\n");
    const std::string body = body_pos == std::string::npos ? "" : request.substr(body_pos + 4);

    std::string payload;
    if (method == "GET" && (path == "/" || path == "/monitor")) {
        payload = http_response(200, "text/html; charset=utf-8", monitor_page(config_));
    } else if (method == "GET" && path == "/config") {
        payload = http_response(200, "text/html; charset=utf-8", config_page(app_.config_json()));
    } else if (method == "GET" && path == "/recordings") {
        payload = http_response(200, "text/html; charset=utf-8", recordings_page());
    } else if (method == "GET" && path == "/api/status") {
        payload = http_response(200, "application/json", status_json(app_.status()));
    } else if (method == "GET" && path.rfind("/api/frame.bmp", 0) == 0) {
        const auto status = app_.status();
        const auto bmp = frame_to_bmp(app_.latest_frame(), status, app_.config());
        if (bmp.empty()) {
            payload = http_response(404, "application/json", "{\"error\":\"frame not ready\"}");
        } else {
            payload = http_file_response("image/bmp", bmp, "frame.bmp");
        }
    } else if (method == "GET" && path == "/api/config") {
        payload = http_response(200, "application/json", app_.config_json());
    } else if (method == "POST" && path == "/api/config") {
        app_.update_config_json(body);
        payload = http_response(200, "application/json", "{\"ok\":true,\"message\":\"配置已保存，部分参数重启后生效\"}");
    } else if (method == "POST" && path == "/api/recording") {
        app_.set_recording_enabled(body_bool(body, "enabled", true));
        payload = http_response(200, "application/json", "{\"ok\":true}");
    } else if (method == "POST" && path == "/api/simulate_bowl") {
        const bool enabled = body_bool(body, "enabled", true);
        app_.set_simulated_bowl(enabled ? std::optional<bool>(body_bool(body, "present", false)) : std::nullopt);
        payload = http_response(200, "application/json", "{\"ok\":true}");
    } else if (method == "GET" && path == "/api/recordings") {
        payload = http_response(200, "application/json", app_.recordings_json());
    } else if (method == "GET" && path.rfind("/recordings/", 0) == 0) {
        const auto name = url_decode(path.substr(std::string("/recordings/").size()));
        const auto file_path = app_.recording_file_path(name);
        const auto data = file_path.empty() ? std::optional<std::string>() : read_binary_file(file_path);
        if (data.has_value()) {
            payload = http_file_response(mime_for_recording(name), data.value(), name);
        } else {
            payload = http_response(404, "application/json", "{\"error\":\"recording not found\"}");
        }
    } else if (method == "DELETE" && path.rfind("/api/recordings/", 0) == 0) {
        const auto name = url_decode(path.substr(std::string("/api/recordings/").size()));
        payload = http_response(app_.delete_recording(name) ? 200 : 404, "application/json", "{\"ok\":true}");
    } else {
        payload = http_response(404, "application/json", "{\"error\":\"not found\"}");
    }
    send(client_fd, payload.data(), payload.size(), 0);
}

}  // namespace noodle_cam
