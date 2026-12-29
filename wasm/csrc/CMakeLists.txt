add_executable(avioflow_wasm bindings.cpp)
target_link_libraries(avioflow_wasm PRIVATE avioflow)
set_target_properties(avioflow_wasm PROPERTIES OUTPUT_NAME avioflow SUFFIX ".js"
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_SOURCE_DIR}/wasm/dist")
target_compile_options(avioflow_wasm PRIVATE -fexceptions -msimd128)
target_link_options(avioflow_wasm PRIVATE --bind -fexceptions -msimd128
    "$<$<CONFIG:Release,MinSizeRel>:-g0;-Wl,--strip-debug>"
    -sEXPORT_ES6=1 -sMODULARIZE=1 -sEXPORT_NAME=createAvioflow
    -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=2MB -sWASM_BIGINT=1
    -sFORCE_FILESYSTEM=1 -sEXPORTED_RUNTIME_METHODS=FS
    -lnodefs.js -lworkerfs.js -sENVIRONMENT=web,worker,node
    -sEXPORT_EXCEPTION_HANDLING_HELPERS -sABORTING_MALLOC=0)
