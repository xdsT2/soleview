# 缩放回归冒烟断言（右键菜单缩放工具可见 + 真实动作放大/缩小生效）。
# 离屏运行，独立 config.ini，样本图取版本管理内的 docs/screenshots。

cmake_minimum_required(VERSION 3.16)

foreach(_required SOLEVIEW_EXE SOLEVIEW_SOURCE_DIR SOLEVIEW_WORK_ROOT)
    if(NOT ${_required})
        message(FATAL_ERROR "缺少 -D${_required}=...")
    endif()
endforeach()

set(_case_dir "${SOLEVIEW_WORK_ROOT}/zoom-assert")
file(REMOVE_RECURSE "${_case_dir}")
file(MAKE_DIRECTORY "${_case_dir}/images" "${_case_dir}/Temp")

file(GLOB _fixture_images "${SOLEVIEW_SOURCE_DIR}/docs/screenshots/*.png")
list(LENGTH _fixture_images _fixture_count)
if(_fixture_count LESS 1)
    message(FATAL_ERROR "缺少样本图：${SOLEVIEW_SOURCE_DIR}/docs/screenshots/*.png")
endif()
list(GET _fixture_images 0 _first_image)
file(COPY "${_first_image}" DESTINATION "${_case_dir}/images")
get_filename_component(_image_name "${_first_image}" NAME)
file(TO_NATIVE_PATH "${_case_dir}/images/${_image_name}" _image_native)
file(TO_NATIVE_PATH "${_case_dir}" _case_native)
file(TO_NATIVE_PATH "${_case_dir}/shot.png" _shot_native)
file(TO_NATIVE_PATH "${_case_dir}/soleview-test.ini" _ini_native)
file(TO_NATIVE_PATH "${_case_dir}/Temp/zoom-assert.txt" _report_native)

get_filename_component(_exe_dir "${SOLEVIEW_EXE}" DIRECTORY)
if(CMAKE_HOST_WIN32)
    set(_path_sep ";")
else()
    set(_path_sep ":")
endif()
set(ENV{PATH} "${_exe_dir}${_path_sep}$ENV{PATH}")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
            "QT_QPA_PLATFORM=offscreen"
            "SOLEVIEW_CONFIG_PATH=${_ini_native}"
            "${SOLEVIEW_EXE}" "${_image_native}"
            --smoke "winsize:1600x900,zoomassert:${_report_native}"
            --screenshot "${_shot_native}"
            --shot-delay 5000
    WORKING_DIRECTORY "${_case_native}"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _err
    TIMEOUT 30)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "程序退出码 ${_rc}\n${_out}\n${_err}")
endif()
if(NOT EXISTS "${_case_dir}/Temp/zoom-assert.txt")
    message(FATAL_ERROR "未生成缩放断言报告\n${_out}\n${_err}")
endif()
file(READ "${_case_dir}/Temp/zoom-assert.txt" _report)
message(STATUS "缩放断言报告：\n${_report}")
if(NOT _report MATCHES "RESULT: PASS")
    message(FATAL_ERROR "缩放断言失败：\n${_report}")
endif()

foreach(i RANGE 1 10)
    configure_file("${_first_image}" "${_case_dir}/images/history-${i}.png" COPYONLY)
endforeach()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env
            "QT_QPA_PLATFORM=offscreen" "SOLEVIEW_CONFIG_PATH=${_ini_native}"
            "${SOLEVIEW_EXE}" "${_image_native}" --smoke historyassert
            --screenshot "${_shot_native}" --shot-delay 3500
    WORKING_DIRECTORY "${_case_native}"
    RESULT_VARIABLE _rc OUTPUT_VARIABLE _out ERROR_VARIABLE _err TIMEOUT 15)
foreach(i RANGE 1 10)
    file(REMOVE "${_case_dir}/images/history-${i}.png")
endforeach()
file(READ "${_case_dir}/Temp/history-assert.txt" _history)
if(NOT _rc EQUAL 0 OR NOT _history MATCHES "PASS")
    message(FATAL_ERROR "浏览与回跳断言失败：\n${_history}\n${_out}\n${_err}")
endif()
