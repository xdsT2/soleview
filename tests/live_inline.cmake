cmake_minimum_required(VERSION 3.16)
find_program(encoder ffmpeg)
if(NOT encoder)
    message(STATUS "SKIP: ffmpeg unavailable")
    return()
endif()
set(work "${WORK_ROOT}/inline-live")
get_filename_component(bin "${VIEWER}" DIRECTORY)
file(MAKE_DIRECTORY "${work}/Temp")
# 使用与主程序配套的组件，不读写已安装程序的配置。
file(COPY "${VIEWER}" "${HELPER}" DESTINATION "${work}")
file(WRITE "${work}/live-version.txt" "${VERSION}\n")
file(WRITE "${work}/test.ini" "[config]\ncheck_updates=false\n")
file(WRITE "${work}/Temp/live-assert.txt" "")
execute_process(COMMAND "${encoder}" -v error -y -f lavfi
    -i "testsrc2=size=568x424:rate=20:duration=2"
    -c:v libx264 -pix_fmt yuv420p "${work}/raw.mp4"
    -vf transpose=1 -frames:v 1 "${work}/motion.jpg"
    RESULT_VARIABLE encoded TIMEOUT 15)
if(NOT encoded EQUAL 0)
    message(STATUS "SKIP: no H.264 fixture encoder")
    return()
endif()
configure_file("${work}/motion.jpg" "${work}/still.jpg" COPYONLY)
# 旋转元数据且两边都不是 16 的倍数。MF 首帧会把行距和高度一起补齐。
execute_process(COMMAND "${encoder}" -v error -y -i "${work}/raw.mp4" -c copy
    -metadata:s:v:0 rotate=-90 "${work}/motion.mp4"
    RESULT_VARIABLE rotated TIMEOUT 5)
if(NOT rotated EQUAL 0)
    message(FATAL_ERROR "Could not add rotation to the inline playback fixture")
endif()
set(ENV{PATH} "${bin};$ENV{PATH}")
set(ENV{QT_PLUGIN_PATH} "${bin}")
set(ENV{SOLEVIEW_CONFIG_PATH} "${work}/test.ini")
set(ENV{QT_QPA_PLATFORM} "offscreen")
# 复制到工作区的测试程序可能继承低完整性标签。片段和截图都写入用例自己的目录。
set(ENV{TEMP} "${work}/Temp")
set(ENV{TMP} "${work}/Temp")
execute_process(COMMAND "${work}/soleview-live.exe" --image "${work}/motion.jpg"
    --frame-shot "${work}/frame.png" --at 0
    WORKING_DIRECTORY "${work}" RESULT_VARIABLE shot TIMEOUT 8)
if(NOT shot EQUAL 0)
    message(FATAL_ERROR "Inline decoder did not return a frame")
endif()
execute_process(COMMAND "${encoder}" -v info -i "${work}/motion.mp4" -i "${work}/frame.png"
    -lavfi "ssim=shortest=1" -frames:v 1 -f null -
    RESULT_VARIABLE compared ERROR_VARIABLE stats TIMEOUT 5)
string(REGEX MATCH "All:([0-9.]+)" match "${stats}")
if(NOT compared EQUAL 0 OR NOT match OR CMAKE_MATCH_1 LESS 0.94)
    message(FATAL_ERROR "Incorrect frame orientation or stride\n${stats}")
endif()
message(STATUS "First frame SSIM ${CMAKE_MATCH_1}")
execute_process(COMMAND "${work}/soleview.exe" "${work}/motion.jpg"
    --smoke liveassert --screenshot "${work}/Temp/after.png" --shot-delay 7000
    WORKING_DIRECTORY "${work}" RESULT_VARIABLE result TIMEOUT 20
    OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
file(READ "${work}/Temp/live-assert.txt" report)
if(NOT result EQUAL 0 OR NOT report MATCHES "PASS")
    message(FATAL_ERROR "Inline playback failed (${result})\n${report}\n${stdout}\n${stderr}")
endif()
message(STATUS "${report}")
foreach(name raw.mp4 motion.mp4 motion.jpg still.jpg frame.png soleview.exe soleview-live.exe
             live-version.txt test.ini Temp/after.png Temp/live-assert.txt Temp/live-paused.png)
    file(REMOVE "${work}/${name}")
endforeach()
