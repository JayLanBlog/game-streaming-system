cmake_minimum_required(VERSION 3.20)
project(GameStreamMobile CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# MSVC: 强制 UTF-8 编码, 抑制编码警告
if(MSVC)
    add_compile_options(/utf-8 /wd4819)
endif()

# 选项
option(BUILD_TESTS "构建测试" ON)
option(BUILD_ADDON "构建 ReShade Addon" OFF)

# ReShade SDK 路径 (仅在构建 Addon 时需要)
if(BUILD_ADDON)
    set(RESHADE_SDK_PATH "" CACHE PATH "ReShade SDK include 路径")
    if(NOT RESHADE_SDK_PATH)
        message(STATUS "RESHADE_SDK_PATH 未设置, Addon 构建将跳过")
        set(BUILD_ADDON OFF)
    endif()
endif()

# 子目录
add_subdirectory(stream_core)
add_subdirectory(stream_encoder)
add_subdirectory(stream_gpu)
add_subdirectory(stream_transport)
add_subdirectory(stream_network)
add_subdirectory(stream_scheduler)
add_subdirectory(stream_predictive)

# Addon (可选)
if(BUILD_ADDON)
    add_subdirectory(addon)
endif()

# 测试
if(BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

message(STATUS "")
message(STATUS "=== Game Stream Mobile 构建配置 ===")
message(STATUS "  BUILD_TESTS:  ${BUILD_TESTS}")
message(STATUS "  BUILD_ADDON:  ${BUILD_ADDON}")
message(STATUS "  CMAKE_BUILD_TYPE: ${CMAKE_BUILD_TYPE}")
message(STATUS "")
