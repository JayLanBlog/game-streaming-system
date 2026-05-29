# addon - ReShade Addon 入口 (仅在有 SDK 时构建)
if(RESHADE_SDK_PATH)
    add_library(game_stream_mobile SHARED
        game_stream_mobile.cpp
    )
    target_include_directories(game_stream_mobile PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_core
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_gpu
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_encoder
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_transport
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_network
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_scheduler
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_predictive
        ${RESHADE_SDK_PATH}
    )
    target_link_libraries(game_stream_mobile PRIVATE
        stream_core stream_gpu stream_encoder stream_transport
        stream_network stream_scheduler stream_predictive
    )
    # 设置输出为 DLL
    set_target_properties(game_stream_mobile PROPERTIES
        PREFIX ""
        SUFFIX ".dll"
    )
endif()
