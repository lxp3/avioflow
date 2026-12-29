if(NOT CMAKE_JS_INC)
    find_path(NODE_HEADERS node_api.h PATH_SUFFIXES node REQUIRED)
    set(CMAKE_JS_INC "${NODE_HEADERS}")
endif()
add_library(avioflow_node MODULE bindings.cpp ${CMAKE_JS_SRC})
target_include_directories(avioflow_node PRIVATE ${CMAKE_JS_INC}
    "${CMAKE_CURRENT_SOURCE_DIR}/../node_modules/node-addon-api")
target_link_libraries(avioflow_node PRIVATE avioflow ${CMAKE_JS_LIB})
target_compile_definitions(avioflow_node PRIVATE NAPI_VERSION=8 NAPI_CPP_EXCEPTIONS
    NODE_ADDON_API_CPP_EXCEPTIONS_ALL NODE_API_NO_EXTERNAL_BUFFERS_ALLOWED)
set_target_properties(avioflow_node PROPERTIES
    PREFIX "" SUFFIX ".node" OUTPUT_NAME avioflow
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<0:>")
if(MSVC)
    target_link_options(avioflow_node PRIVATE /DELAYLOAD:node.exe)
    target_link_libraries(avioflow_node PRIVATE delayimp)
    if(CMAKE_JS_NODELIB_DEF AND CMAKE_JS_NODELIB_TARGET)
        execute_process(COMMAND ${CMAKE_AR} /def:${CMAKE_JS_NODELIB_DEF}
            /out:${CMAKE_JS_NODELIB_TARGET} ${CMAKE_STATIC_LINKER_FLAGS})
    endif()
elseif(APPLE)
    target_link_options(avioflow_node PRIVATE -undefined dynamic_lookup)
else()
    target_link_options(avioflow_node PRIVATE "LINKER:--exclude-libs,ALL" "LINKER:--gc-sections")
endif()

