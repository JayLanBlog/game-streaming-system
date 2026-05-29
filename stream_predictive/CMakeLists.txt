# stream_predictive - 预测渲染层
add_library(stream_predictive STATIC
    motion_predictor.cpp
    time_warp.cpp
    gaze_tracker.cpp
    ai_super_resolution.cpp
)
target_include_directories(stream_predictive PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/../stream_core
)
target_link_libraries(stream_predictive PUBLIC stream_core)
