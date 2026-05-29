# stream_scheduler - 调度协调层
if(RESHADE_SDK_PATH)
    add_library(stream_scheduler STATIC
        stream_scheduler.cpp
    )
    target_include_directories(stream_scheduler PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_core
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_gpu
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_encoder
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_transport
        ${CMAKE_CURRENT_SOURCE_DIR}/../stream_network
        ${RESHADE_SDK_PATH}
    )
    target_link_libraries(stream_scheduler PUBLIC
        stream_core stream_gpu stream_encoder stream_transport stream_network
    )
else()
    add_library(stream_scheduler INTERFACE)
    target_include_directories(stream_scheduler INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
endif()
