cmake_minimum_required(VERSION 3.20)
# Match the MSVC FFmpeg SDK's /MD runtime instead of cmake-js's /MT default.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
project(avioflow_node_build LANGUAGES C CXX)
set(AVIOFLOW_ENABLE_NODE_JS ON)
set(AVIOFLOW_BUILD_TESTS OFF)
add_subdirectory(.. avioflow)
