execute_process(COMMAND "${TEST}" OUTPUT_VARIABLE capability COMMAND_ERROR_IS_FATAL ANY)
if(capability MATCHES "SKIP:")
    message("${capability}")
    return()
endif()
execute_process(COMMAND "${FFMPEG}" -v error -y -f lavfi -i color=size=96x64:rate=25
    -f lavfi -i anullsrc=r=48000:cl=stereo -t 1 -c:v mpeg4 -bf 2 -c:a aac video.mp4
    COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${TEST}" run COMMAND_ERROR_IS_FATAL ANY)
foreach(file IN ITEMS video.mp4 replace.mp4 encoded.mp4 append.mkv)
    execute_process(COMMAND "${FFPROBE}" -v error -select_streams v:0 -show_packets
        -show_data_hash sha256 -show_entries packet=data_hash -of csv=p=0 "${file}"
        OUTPUT_VARIABLE hashes COMMAND_ERROR_IS_FATAL ANY)
    if(NOT hashes OR (DEFINED reference AND NOT hashes STREQUAL reference))
        message(FATAL_ERROR "Video packets differ for ${file}")
    endif()
    set(reference "${hashes}")
endforeach()
