# stream_gpu - GPU 加速层（需要 ReShade SDK）
# 注意：此库仅在构建 Addon 时可用，测试时使用 mock
if(RESHADE_SDK_PATH)
    add_library(stream_gpu STATIC
        gpu_frame_processor.cpp
        gpu_change_detector.cpp
        async_frame_copier.cpp
    )
    target_include_directories(stream_gpu PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_core
        ${RESHADE_SDK_PATH}
    )
    target_link_libraries(stream_gpu PUBLIC stream_core)
else()
    # 无 SDK 时创建空接口库
    add_library(stream_gpu INTERFACE)
    target_include_directories(stream_gpu INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
endif()
