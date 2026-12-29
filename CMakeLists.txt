cmake_minimum_required(VERSION 3.20)
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.txt" AVIOFLOW_VERSION_RAW)
string(STRIP "${AVIOFLOW_VERSION_RAW}" AVIOFLOW_VERSION)
project(avioflow VERSION ${AVIOFLOW_VERSION} LANGUAGES CXX)
enable_language(C)
include(CMakePackageConfigHelpers)
include(CTest)

# Linux FFmpeg archives may include non-PIC third-party codecs.
if(SKBUILD AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    option(BUILD_SHARED_LIBS "Build a shared library" ON)
else()
    option(BUILD_SHARED_LIBS "Build a shared library" OFF)
endif()
option(AVIOFLOW_BUILD_TESTS "Build C and C++ tests" ${BUILD_TESTING})
option(AVIOFLOW_BUILD_EXAMPLES "Build examples" OFF)
option(AVIOFLOW_BUILD_TOOLS "Build command line tools" OFF)
option(AVIOFLOW_BUILD_BENCHMARKS "Build manual benchmarks" OFF)
if(APPLE)
    set(CMAKE_INSTALL_RPATH "@loader_path;@loader_path/../lib")
elseif(UNIX)
    set(CMAKE_INSTALL_RPATH "$ORIGIN;$ORIGIN/../lib")
endif()
option(AVIOFLOW_ENABLE_PYTHON "Build the Python extension" OFF)
option(AVIOFLOW_ENABLE_JAVA "Build the JNI binding" OFF)
option(AVIOFLOW_ENABLE_NODE_JS "Build the Node-API addon" OFF)
option(AVIOFLOW_ENABLE_WASM "Build the JavaScript module" ${EMSCRIPTEN})
if(AVIOFLOW_ENABLE_WASM)
    if(NOT EMSCRIPTEN OR BUILD_SHARED_LIBS)
        message(FATAL_ERROR "Use emcmake with BUILD_SHARED_LIBS=OFF for WASM")
    endif()
    include(cmake/ffmpeg-wasm.cmake)
else()
    include(cmake/ffmpeg.cmake)
endif()
add_library(avioflow
    src/api/c_api.cpp
    src/capture/capture.cpp
    src/capture/queue.cpp
    src/audio/buffer.cpp
    src/audio/converter.cpp
    src/audio/decoder.cpp
    src/audio/encoder.cpp
    src/io/input.cpp
    src/media/demuxer.cpp
    src/media/muxer.cpp
    src/media/remux.cpp)
add_library(avioflow::avioflow ALIAS avioflow)
target_compile_features(avioflow PUBLIC cxx_std_17)
target_compile_definitions(avioflow PRIVATE AVIOFLOW_EXPORTS)
target_include_directories(avioflow PRIVATE src PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
set_target_properties(avioflow PROPERTIES CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN YES POSITION_INDEPENDENT_CODE ON)
target_link_libraries(avioflow PRIVATE ffmpeg::ffmpeg)
if(WIN32)
    target_sources(avioflow PRIVATE src/capture/windows.cpp)
    target_link_libraries(avioflow PRIVATE ole32 uuid)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    enable_language(OBJCXX)
    target_sources(avioflow PRIVATE src/capture/macos.mm)
    set_target_properties(avioflow PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
    set_source_files_properties(src/capture/macos.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc;-fblocks")
    target_link_libraries(avioflow PRIVATE "-framework AVFoundation" "-framework CoreMedia"
        "-framework Foundation" "-framework CoreFoundation" objc "-Wl,-weak_framework,ScreenCaptureKit")
else()
    target_sources(avioflow PRIVATE src/capture/unsupported.cpp)
endif()
if(NOT BUILD_SHARED_LIBS)
    target_compile_definitions(avioflow PUBLIC AVIOFLOW_STATIC)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_options(avioflow PRIVATE "LINKER:--version-script=${PROJECT_SOURCE_DIR}/cmake/exports.map")
elseif(APPLE)
    target_link_options(avioflow PRIVATE "LINKER:-exported_symbol,_avf_*")
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT BUILD_SHARED_LIBS)
    add_library(avioflow_glibc_compat STATIC src/ffmpeg/glibc-finite-compat.c)
    set_target_properties(avioflow_glibc_compat PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_link_libraries(avioflow PRIVATE avioflow_glibc_compat stdc++)
endif()
if(WIN32 AND BUILD_SHARED_LIBS)
    file(GLOB dlls "${FFMPEG_BIN_DIR}/*.dll")
    add_custom_command(TARGET avioflow POST_BUILD COMMAND ${CMAKE_COMMAND} -E
        copy_if_different ${dlls} "$<TARGET_FILE_DIR:avioflow>")
endif()
if(AVIOFLOW_ENABLE_WASM)
    target_compile_options(avioflow PRIVATE -fexceptions -msimd128)
    add_subdirectory(wasm/csrc)
    return()
endif()
if(AVIOFLOW_ENABLE_JAVA)
    add_subdirectory(java/src/main/cpp)
endif()
if(AVIOFLOW_ENABLE_NODE_JS)
    add_subdirectory(nodejs/csrc)
endif()
if(AVIOFLOW_ENABLE_PYTHON)
    add_subdirectory(python/csrc)
    if(SKBUILD)
        return()
    endif()
endif()
if(AVIOFLOW_BUILD_TESTS AND BUILD_TESTING)
    add_subdirectory(tests)
endif()
foreach(kind IN ITEMS examples tools benchmarks)
    string(TOUPPER "${kind}" flag)
    if(AVIOFLOW_BUILD_${flag})
        add_subdirectory(${kind})
    endif()
endforeach()

install(DIRECTORY include/ DESTINATION include)
# Static consumers must also resolve the private compatibility archive.
set(AVIOFLOW_INSTALL_TARGETS avioflow)
if(TARGET avioflow_glibc_compat)
    list(APPEND AVIOFLOW_INSTALL_TARGETS avioflow_glibc_compat)
endif()

install(TARGETS ${AVIOFLOW_INSTALL_TARGETS}
    EXPORT avioflowTargets
    RUNTIME DESTINATION bin
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
    INCLUDES DESTINATION include
)

set(AVIOFLOW_CMAKE_INSTALL_DIR "lib/cmake/avioflow")

configure_package_config_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/avioflowConfig.cmake.in"
    "${CMAKE_CURRENT_BINARY_DIR}/avioflowConfig.cmake"
    INSTALL_DESTINATION "${AVIOFLOW_CMAKE_INSTALL_DIR}"
)

write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/avioflowConfigVersion.cmake"
    VERSION "${PROJECT_VERSION}"
    COMPATIBILITY SameMajorVersion
)

install(EXPORT avioflowTargets
    FILE avioflowTargets.cmake
    NAMESPACE avioflow::
    DESTINATION "${AVIOFLOW_CMAKE_INSTALL_DIR}"
)

install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/avioflowConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/avioflowConfigVersion.cmake"
    DESTINATION "${AVIOFLOW_CMAKE_INSTALL_DIR}"
)

set(AVIOFLOW_PC_CFLAGS "")
set(AVIOFLOW_PC_LIBS "")

if(NOT BUILD_SHARED_LIBS)
    set(AVIOFLOW_PC_CFLAGS " -DAVIOFLOW_STATIC")

    set(_avioflow_pc_libs "")
    foreach(_lib avdevice avfilter avformat avcodec swscale swresample avutil
                 mp3lame opus speex vorbisenc vorbis ogg ssl crypto)
        # Only name archives the FFmpeg package actually shipped; which
        # third-party codecs are present depends on how it was configured.
        if(EXISTS "${FFMPEG_LIB_DIR}/lib${_lib}.a")
            string(APPEND _avioflow_pc_libs " -l${_lib}")
        endif()
    endforeach()

    if(TARGET avioflow_glibc_compat)
        # After FFmpeg: it resolves the __*_finite symbols libvorbis refers to.
        string(APPEND _avioflow_pc_libs " -lavioflow_glibc_compat")
    endif()

    if(APPLE)
        string(APPEND _avioflow_pc_libs " -lc++ -framework AVFoundation -framework CoreMedia -framework Foundation -framework CoreFoundation -lobjc -weak_framework ScreenCaptureKit")
    elseif(WIN32)
        string(APPEND _avioflow_pc_libs " -lole32 -luuid")
    elseif(UNIX)
        string(APPEND _avioflow_pc_libs " -lstdc++")
    endif()
    if(UNIX)
        string(APPEND _avioflow_pc_libs " -lm -lpthread -ldl")
    endif()

    set(AVIOFLOW_PC_LIBS "${_avioflow_pc_libs}")

endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/cmake/avioflow.pc.in"
    "${CMAKE_CURRENT_BINARY_DIR}/avioflow.pc"
    @ONLY
)

install(FILES "${CMAKE_CURRENT_BINARY_DIR}/avioflow.pc"
    DESTINATION lib/pkgconfig
)

if(NOT BUILD_SHARED_LIBS AND EXISTS "${FFMPEG_ROOT}/lib/cmake/FFmpeg")
    install(DIRECTORY "${FFMPEG_ROOT}/lib/cmake/FFmpeg"
        DESTINATION lib/cmake
    )
endif()

# Install bundled FFmpeg runtime or static dependency payload.
if(BUILD_SHARED_LIBS)
    if(WIN32)
        # Collect all DLLs from FFMPEG_BIN_DIR
        file(GLOB FFMPEG_DLLS "${FFMPEG_BIN_DIR}/*.dll")
        install(FILES ${FFMPEG_DLLS} DESTINATION bin)
        file(GLOB FFMPEG_IMPLIBS
            "${FFMPEG_LIB_DIR}/*.dll.a"
            "${FFMPEG_LIB_DIR}/*.lib"
        )
        if(FFMPEG_IMPLIBS)
            install(FILES ${FFMPEG_IMPLIBS} DESTINATION lib)
        endif()
    elseif(APPLE)
        # Collect all shared libraries from FFMPEG_LIB_DIR
        file(GLOB FFMPEG_DYLIBS "${FFMPEG_LIB_DIR}/lib*.dylib")
        install(FILES ${FFMPEG_DYLIBS} DESTINATION lib)
    elseif(UNIX)
        # Collect all shared libraries from FFMPEG_LIB_DIR
        file(GLOB FFMPEG_SOS "${FFMPEG_LIB_DIR}/lib*.so*")
        install(FILES ${FFMPEG_SOS} DESTINATION lib)
    endif()
else()
    install(DIRECTORY "${FFMPEG_ROOT}/lib/"
        DESTINATION lib
        FILES_MATCHING
            PATTERN "*.a"
            PATTERN "*.lib"
            PATTERN "*.pc"
            PATTERN "*.cmake"
    )
endif()
