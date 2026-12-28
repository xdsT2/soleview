cmake_minimum_required(VERSION 3.16)
if(NOT EXISTS "${SOLEVIEW_EXE}" OR NOT SOLEVIEW_WORK_ROOT)
    message(FATAL_ERROR "Missing test path")
endif()
file(MAKE_DIRECTORY "${SOLEVIEW_WORK_ROOT}")
set(ENV{QT_QPA_PLATFORM} "offscreen")
set(ENV{QT_SCALE_FACTOR} "1")
set(ENV{SOLEVIEW_CONFIG_PATH} "${SOLEVIEW_WORK_ROOT}/local.ini")
set(ENV{SOLEVIEW_TILE_ROOT} "${SOLEVIEW_WORK_ROOT}/tiles")
set(ENV{SOLEVIEW_NAV_CHECK_DIR} "${SOLEVIEW_WORK_ROOT}")
file(WRITE "${SOLEVIEW_WORK_ROOT}/local.ini" "[config]\ncheck_updates=false\nlanguage=zh_CN\n")
file(WRITE "${SOLEVIEW_WORK_ROOT}/navigation.txt" "")
execute_process(COMMAND "${SOLEVIEW_EXE}" --smoke settingspages --shot-delay 6400
        --screenshot-ui "${SOLEVIEW_WORK_ROOT}/result.png"
        WORKING_DIRECTORY "${SOLEVIEW_WORK_ROOT}"
        RESULT_VARIABLE code OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 45)
file(READ "${SOLEVIEW_WORK_ROOT}/navigation.txt" report)
if(NOT code STREQUAL "0" OR report MATCHES "FAIL" OR NOT report MATCHES "screen=1"
   OR NOT report MATCHES "complete" OR NOT report MATCHES "pages=13 collapsed=4")
    message(FATAL_ERROR "Navigation verification failed (${code})\n${report}\n${stdout}\n${stderr}")
endif()
message(STATUS "${report}")
