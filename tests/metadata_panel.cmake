cmake_minimum_required(VERSION 3.16)
set(work "${WORK_ROOT}/metadata-panel")
file(MAKE_DIRECTORY "${work}/Temp")
set(ENV{SOLEVIEW_CONFIG_PATH} "${work}/test.ini")
set(ENV{QT_QPA_PLATFORM} "offscreen")
set(ENV{TEMP} "${work}/Temp")
set(ENV{TMP} "${work}/Temp")
file(WRITE "${work}/test.ini" "[config]\ncheck_updates=false\nlanguage=zh_CN\n")
foreach(name zoom-report hud-copy-0 hud-copy-1 hud-text)
    file(WRITE "${work}/Temp/${name}.txt" "")
endforeach()
execute_process(COMMAND "${VIEWER}" "${CMAKE_CURRENT_LIST_DIR}/fixtures/format-samples/single.png"
    --smoke "hover:540:400,tab,report,hover:174:26,report,hover:174:74,hudsegclick:1,report,hudcopycheck,hudtext,hudsegclick:0,hudcopycheck"
    --screenshot "${work}/Temp/panel.png" --shot-delay 17700
    WORKING_DIRECTORY "${work}" RESULT_VARIABLE rc TIMEOUT 32
    OUTPUT_VARIABLE out ERROR_VARIABLE err)
file(READ "${work}/Temp/zoom-report.txt" report)
string(REGEX MATCHALL "hudgeo=[0-9]+,[0-9]+," positions "${report}")
list(LENGTH positions count)
list(REMOVE_DUPLICATES positions)
list(LENGTH positions unique)
if(NOT rc EQUAL 0 OR NOT count EQUAL 3 OR NOT unique EQUAL 1
   OR NOT report MATCHES "top=0 [^\n]*hudpage=0" OR NOT report MATCHES "top=2 [^\n]*hudpage=0"
   OR NOT report MATCHES "top=0 [^\n]*hudpage=1")
    message(FATAL_ERROR "HUD moved or tab inaccessible: ${rc} ${out} ${err} ${report}")
endif()
file(READ "${work}/Temp/hud-copy-0.txt" info)
file(READ "${work}/Temp/hud-copy-1.txt" perf)
file(READ "${work}/Temp/hud-text.txt" exif)
string(STRIP "${exif}" exif)
string(STRIP "${info}" info)
if(NOT info STREQUAL exif OR NOT info MATCHES "single[.]png" OR info MATCHES "CPU"
   OR NOT perf MATCHES "CPU" OR perf MATCHES "single[.]png" OR NOT perf MATCHES "图像解码"
   OR NOT perf MATCHES "缓存状态" OR NOT perf MATCHES "进程占用")
    message(FATAL_ERROR "Wrong clipboard content: info=${info} perf=${perf} exif=${exif}")
endif()
