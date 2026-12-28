# 跨页隔离。只有测试目录下的指定配置且带本测试标记才会点击确认。
cmake_minimum_required(VERSION 3.16)
if(NOT EXISTS "${SOLEVIEW_EXE}" OR NOT SOLEVIEW_WORK_ROOT)
    message(FATAL_ERROR "Missing test path")
endif()
file(MAKE_DIRECTORY "${SOLEVIEW_WORK_ROOT}")
set(ENV{QT_QPA_PLATFORM} "offscreen")
set(ENV{QT_SCALE_FACTOR} "1")
set(ENV{SOLEVIEW_CONFIG_PATH} "${SOLEVIEW_WORK_ROOT}/reset-check.ini")
set(ENV{SOLEVIEW_TILE_ROOT} "${SOLEVIEW_WORK_ROOT}/tiles")
set(ENV{SOLEVIEW_RESET_CHECK_DIR} "${SOLEVIEW_WORK_ROOT}")
file(WRITE "${SOLEVIEW_WORK_ROOT}/reset-check.ini" "[test]\nallowReset=true\n[config]\ncheck_updates=false\nlanguage=zh_CN\n"
    "dock\\buttons=\"copy,pager,lock\"\nimageproc\\gif_custom_color=#876543\nimageproc\\gif_transparent=4\n"
    "bookmark\\max_bookmarks=100\netc\\photo_folder_1=probeOne\netc\\photo_folder_2=probeTwo\n")
file(WRITE "${SOLEVIEW_WORK_ROOT}/reset-report.txt" "")
execute_process(COMMAND "${SOLEVIEW_EXE}" --smoke settingspages --shot-delay 6250
        --screenshot-ui "${SOLEVIEW_WORK_ROOT}/after.png"
        WORKING_DIRECTORY "${SOLEVIEW_WORK_ROOT}"
        RESULT_VARIABLE code OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 35)
file(READ "${SOLEVIEW_WORK_ROOT}/reset-report.txt" report)
if(NOT code STREQUAL "0" OR report MATCHES "FAIL" OR NOT report MATCHES "complete")
    message(FATAL_ERROR "Page reset check failed (${code})\n${report}\n${stdout}\n${stderr}")
endif()
