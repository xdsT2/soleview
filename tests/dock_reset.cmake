# 打开真实设置页并确认重置。只用 CTest 自己的配置与截图目录。
cmake_minimum_required(VERSION 3.16)
if(NOT EXISTS "${SOLEVIEW_EXE}" OR NOT SOLEVIEW_WORK_ROOT)
    message(FATAL_ERROR "Missing executable or test directory")
endif()

set(ENV{QT_QPA_PLATFORM} "offscreen")
set(ENV{QT_SCALE_FACTOR} "1")
foreach(mode IN ITEMS page all)
    set(work "${SOLEVIEW_WORK_ROOT}/reset-${mode}")
    file(MAKE_DIRECTORY "${work}")
    set(ini "${work}/user.ini")
    set(ENV{SOLEVIEW_CONFIG_PATH} "${ini}")
    set(ENV{SOLEVIEW_TILE_ROOT} "${work}/tiles")
    file(WRITE "${ini}" "[config]\ncheck_updates=false\nlanguage=zh_CN\ntheme=light\ndock\\style=capsule\ndock\\buttons=\"copy,pager,lock\"\n")
    file(WRITE "${work}/before.txt" "")
    file(WRITE "${work}/after.txt" "")
    if(mode STREQUAL page)
        set(action "pagereset:dock")
    else()
        set(action "keyreset")
    endif()
    execute_process(
        COMMAND "${SOLEVIEW_EXE}" --smoke "dockdump:before.txt,${action},dockdump:after.txt"
            --screenshot-ui "${work}/after.png"
        WORKING_DIRECTORY "${work}"
        RESULT_VARIABLE code OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 30)
    if(NOT code STREQUAL "0")
        message(FATAL_ERROR "${mode} reset failed (${code})\n${stdout}\n${stderr}")
    endif()
    file(READ "${work}/before.txt" before)
    file(READ "${work}/after.txt" after)
    file(READ "${ini}" saved)
    # 首项由自定义命令 (17) 回到默认的打开 (1)，同时还原底栏外形。
    if(NOT before MATCHES "style=capsule .*items=\\[17:"
       OR NOT after MATCHES "style=floating .*items=\\[1:"
       OR saved MATCHES "dock\\\\(style|buttons)=")
        message(FATAL_ERROR "${mode} reset did not restore both the runtime and config in ${work}")
    endif()
    if(mode STREQUAL page AND NOT saved MATCHES "theme=light")
        message(FATAL_ERROR "Page reset modified the theme")
    endif()
endforeach()
