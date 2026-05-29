# stream_transport - 传输层 (UDP + 可选 RIO)
add_library(stream_transport STATIC
    udp_transport.cpp
)
# rio_transport.cpp requires specific Windows SDK version, excluded for now
target_include_directories(stream_transport PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../stream_core
)
target_link_libraries(stream_transport PUBLIC stream_core ws2_32 mswsock)
if(WIN32)
    target_compile_definitions(stream_transport PRIVATE _WIN32_WINNT=0x0602)
endif()
