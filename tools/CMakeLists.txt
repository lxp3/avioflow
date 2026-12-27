add_executable(avioflow-cli avioflow-cli.cpp)
target_link_libraries(avioflow-cli PRIVATE avioflow)
set_target_properties(avioflow-cli PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
install(TARGETS avioflow-cli RUNTIME DESTINATION bin)
