cmake_minimum_required(VERSION 3.20)
project(game_stream_tests CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 查找 FFmpeg
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(FFMPEG QUIET libavcodec libavutil libavformat)
endif()

# 测试源文件 (无需 FFmpeg 的核心测试)
set(TEST_SOURCES
    test_main.cpp
    test_change_detection.cpp
    test_fec.cpp
    test_bandwidth_adapter.cpp
    test_ptp_sync.cpp
    test_udp_transport.cpp
    test_selective_retransmit.cpp
    test_motion_predictor.cpp
    test_time_warp.cpp
    test_gaze_tracker.cpp
    mock_reshade_api.cpp
)

# 有 FFmpeg 时才编译编码器和集成测试
if(FFMPEG_FOUND)
    list(APPEND TEST_SOURCES
        test_encoder.cpp
        test_tile_encoder.cpp
        test_integration.cpp
    )
    message(STATUS "FFmpeg found, encoder & integration tests enabled")
else()
    message(STATUS "FFmpeg not found, encoder & integration tests skipped")
endif()

add_executable(game_stream_tests ${TEST_SOURCES})

# 包含路径
target_include_directories(game_stream_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/stream_core
    ${CMAKE_SOURCE_DIR}/stream_encoder
    ${CMAKE_SOURCE_DIR}/stream_gpu
    ${CMAKE_SOURCE_DIR}/stream_transport
    ${CMAKE_SOURCE_DIR}/stream_network
    ${CMAKE_SOURCE_DIR}/stream_scheduler
    ${CMAKE_SOURCE_DIR}/stream_predictive
    ${CMAKE_SOURCE_DIR}/tests
)

# FFmpeg 链接
if(FFMPEG_FOUND)
    target_include_directories(game_stream_tests PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(game_stream_tests ${FFMPEG_LIBRARIES})
    target_compile_definitions(game_stream_tests PRIVATE HAS_FFMPEG)
endif()

# Winsock
target_link_libraries(game_stream_tests ws2_32 mswsock)

# 链接静态库 (测试需要实现代码)
target_link_libraries(game_stream_tests
    stream_core
    stream_transport
    stream_network
    stream_predictive
)

# Windows
if(WIN32)
    target_compile_definitions(game_stream_tests PRIVATE _WIN32_WINNT=0x0602)
endif()

enable_testing()
add_test(NAME GameStreamTests COMMAND game_stream_tests)
