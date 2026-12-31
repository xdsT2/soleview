# 验证真正创建的右键菜单、快捷格、汉堡菜单和子菜单；不激活任何命令。
cmake_minimum_required(VERSION 3.16)
if(NOT EXISTS "${SOLEVIEW_EXE}" OR NOT SOLEVIEW_WORK_ROOT)
    message(FATAL_ERROR "Missing test executable or working directory")
endif()
set(work "${SOLEVIEW_WORK_ROOT}/menu-hints")
file(MAKE_DIRECTORY "${work}")
set(ENV{QT_QPA_PLATFORM} "offscreen")
set(ENV{SOLEVIEW_TILE_ROOT} "${work}/tiles")
set(ENV{SOLEVIEW_CONFIG_PATH} "${work}/user.ini")
function(run_hints lang enabled)
    set(out "${work}/${lang}-${enabled}.txt")
    set(ENV{SOLEVIEW_PROBE_OUT} "${out}")
    file(WRITE "${out}" "")
    # 同一动作在快捷格、正文和汉堡菜单中出现时，显示实际绑定。删除键关闭后不留旧值。
    file(WRITE "${work}/user.ini"
        "[config]\nlanguage=${lang}\nview\\show_tooltip=${enabled}\n"
        "etc\\keyboard_cmd_ids_migrated=true\nkeyboard\\CMD_FILE_OPEN_keys_set=true\n"
        "keyboard\\CMD_FILE_OPEN_keys=Ctrl+Shift+J\nkeyboard\\CMD_FILE_DELETE_enabled=false\n"
        "keyboard\\CMD_PAGE_NEXT_enabled=false\nkeyboard\\CMD_PAGE_PREV_keys_set=true\n"
        "keyboard\\CMD_PAGE_PREV_keys=Ctrl+Shift+K\nkeyboard\\CMD_ZOOM_IN_keys_set=true\n"
        "keyboard\\CMD_ZOOM_IN_keys=Ctrl+Shift+U\nkeyboard\\CMD_ZOOM_OUT_enabled=false\n")
    execute_process(COMMAND "${SOLEVIEW_EXE}" --smoke menuhints
        WORKING_DIRECTORY "${work}"
        RESULT_VARIABLE rc OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 20)
    file(READ "${out}" report)
    if(NOT rc STREQUAL "0" OR NOT report MATCHES "context.items=[1-9][0-9]* missing=0"
           OR NOT report MATCHES "hamburger.items=[1-9][0-9]* missing=0")
        message(FATAL_ERROR "Missing menu items or hints. See ${out}\n${stdout}\n${stderr}")
    endif()
    foreach(level quick context1 context2 hamburger1 hamburger2 hamburger3)
        string(REGEX MATCH "hover\\.${level}=([^\r\n]*)" line "${report}")
        if(NOT line OR (enabled AND "${CMAKE_MATCH_1}" STREQUAL "")
                OR (NOT enabled AND NOT "${CMAKE_MATCH_1}" STREQUAL ""))
            message(FATAL_ERROR "Unexpected hover text for ${level} with show_tooltip=${enabled}. See ${out}")
        endif()
    endforeach()
    if(report MATCHES "\\(&[A-Za-z]\\)")
        message(FATAL_ERROR "Raw mnemonic marker in menu text. See ${out}")
    endif()
    if(lang STREQUAL "zh_CN" AND enabled)
        foreach(binding "quick\t打开…\tCtrl+Shift+J\t" "hamburger1\t打开…\tCtrl+Shift+J\t"
                "quick\t删除文件\t\t" "quick\t设置…\tF5\t"
                "context1\t退出\tX\t" "context1\t关闭窗口\tF4\t" "context1\t关于 SoleView\tF1\t"
                "hamburger2\t上一张图片\tCtrl+Shift+K\t"
                "hamburger2\t下一张图片\t\t" "context2\t放大\tCtrl+Shift+U\t"
                "context2\t缩小\t\t" "hamburger3\t放大\tCtrl+Shift+U\t" "hamburger3\t缩小\t\t")
            string(FIND "${report}" "${binding}" pos)
            if(pos LESS 0)
                message(FATAL_ERROR "Wrong shortcut after remapping or clearing: ${binding}. See ${out}")
            endif()
        endforeach()
        foreach(term "按序号跳转…" "复制与移动" "按修改时间" "选择目标文件夹" "永久删除" "原位置不再保留该文件"
                     "选中图片或其所在的压缩包")
            if(NOT report MATCHES "${term}")
                message(FATAL_ERROR "Missing ${term} in ${out}")
            endif()
        endforeach()
    elseif(lang STREQUAL "en_US" AND NOT report MATCHES "Go to Image Number")
        message(FATAL_ERROR "English menu translations unavailable. See ${out}")
    endif()
endfunction()
run_hints(zh_CN true)
run_hints(zh_CN false)
run_hints(en_US true)
