foreach(example IN ITEMS stream-audio capture-audio)
    add_executable(${example} ${example}.cpp)
    target_link_libraries(${example} PRIVATE avioflow)
    set_target_properties(${example} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
endforeach()
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    target_link_options(capture-audio PRIVATE
        "LINKER:-sectcreate,__TEXT,__info_plist,${CMAKE_CURRENT_SOURCE_DIR}/capture.plist")
endif()
