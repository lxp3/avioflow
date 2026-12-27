add_executable(audio-benchmark audio-benchmark.cpp)
target_link_libraries(audio-benchmark PRIVATE avioflow)
set_target_properties(audio-benchmark PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
