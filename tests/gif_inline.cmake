cmake_minimum_required(VERSION 3.16)
find_program(encoder ffmpeg)
if(NOT encoder)
    message(STATUS "SKIP: ffmpeg unavailable")
    return()
endif()
set(work "${WORK_ROOT}/inline-gif")
get_filename_component(bin "${VIEWER}" DIRECTORY)
file(MAKE_DIRECTORY "${work}/Temp")
# 隔离目录中只有主程序，没有实况扩展。测试 GIF 声明无限循环，首尾延迟不同。
file(COPY "${VIEWER}" DESTINATION "${work}")
file(WRITE "${work}/test.ini" "[config]\ncheck_updates=false\n")
file(WRITE "${work}/Temp/gif-assert.txt" "")
execute_process(COMMAND "${encoder}" -v error -y -f lavfi
    -i "testsrc2=size=320x240:rate=10:duration=0.6"
    -vf "setpts=N+ceil(N/6)" -vsync 0 -loop 0 -final_delay 30 "${work}/motion.gif"
    -frames:v 1 "${work}/still.gif" RESULT_VARIABLE encoded TIMEOUT 10)
if(NOT encoded EQUAL 0)
    message(FATAL_ERROR "Cannot create GIF fixture")
endif()
set(ENV{PATH} "${bin};$ENV{PATH}")
set(ENV{QT_PLUGIN_PATH} "${bin}")
set(ENV{SOLEVIEW_CONFIG_PATH} "${work}/test.ini")
set(ENV{QT_QPA_PLATFORM} "offscreen")
execute_process(COMMAND "${work}/soleview.exe" "${work}/motion.gif"
    --smoke gifassert --screenshot "${work}/Temp/after.png" --shot-delay 5500
    WORKING_DIRECTORY "${work}" RESULT_VARIABLE result TIMEOUT 15
    OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
file(READ "${work}/Temp/gif-assert.txt" report)
if(NOT result EQUAL 0 OR NOT report MATCHES "PASS")
    message(FATAL_ERROR "GIF playback failed (${result})\n${report}\n${stdout}\n${stderr}")
endif()
message(STATUS "${report}")
foreach(name motion.gif still.gif soleview.exe test.ini Temp/after.png Temp/gif-assert.txt)
    file(REMOVE "${work}/${name}")
endforeach()
