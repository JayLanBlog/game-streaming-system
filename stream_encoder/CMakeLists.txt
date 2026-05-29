# stream_encoder - 编码层 (需要 FFmpeg)
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(FFMPEG QUIET libavcodec libavutil)
endif()

if(FFMPEG_FOUND)
    add_library(stream_encoder STATIC
        hardware_encoder.cpp
        tile_encoder.cpp
    )
    target_include_directories(stream_encoder PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_core
    )
    target_include_directories(stream_encoder PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(stream_encoder ${FFMPEG_LIBRARIES})
    target_compile_definitions(stream_encoder PRIVATE HAS_FFMPEG)
    target_link_libraries(stream_encoder PUBLIC stream_core)
else()
    # No FFmpeg: create empty INTERFACE library with headers only
    add_library(stream_encoder INTERFACE)
    target_include_directories(stream_encoder INTERFACE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_core
    )
    message(STATUS "FFmpeg not found, stream_encoder will be header-only")
endif()
