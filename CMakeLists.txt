cmake_minimum_required(VERSION 3.16)
project(noodle_cam VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(noodle_cam
    src/main.cpp
    src/ai/rknn_inference.cpp
    src/audio/tts_player.cpp
    src/backend/backend_client.cpp
    src/business/application.cpp
    src/business/bowl_logic.cpp
    src/business/config_manager.cpp
    src/business/customer_logic.cpp
    src/camera/camera_manager.cpp
    src/video/recorder.cpp
    src/web/http_server.cpp
)

target_include_directories(noodle_cam PRIVATE include)

find_package(Threads REQUIRED)
target_link_libraries(noodle_cam PRIVATE Threads::Threads)

if(UNIX AND NOT APPLE)
    target_compile_definitions(noodle_cam PRIVATE NOODLE_CAM_LINUX=1)
endif()
