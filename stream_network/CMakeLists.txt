# stream_network - 网络可靠性层
add_library(stream_network STATIC
    fec.cpp
    selective_retransmit.cpp
    ptp_sync.cpp
    bandwidth_adapter.cpp
)
target_include_directories(stream_network PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../stream_core
)
target_link_libraries(stream_network PUBLIC stream_core)
