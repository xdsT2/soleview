cmake_minimum_required(VERSION 3.16)
set(work "${WORK_ROOT}/hdr-viewer")
file(MAKE_DIRECTORY "${work}/Temp")
set(ENV{QT_QPA_PLATFORM} "offscreen")
set(ENV{SOLEVIEW_CONFIG_PATH} "${work}/test.ini")
set(ENV{TEMP} "${work}/Temp")
set(ENV{TMP} "${work}/Temp")
file(WRITE "${work}/test.ini" "[config]\ncheck_updates=false\nlanguage=zh_CN\n")

# 用主窗口的按钮、分段控件和信号驱动解码。离屏模式不允许声称原生 HDR。
function(probe file commands wait_ms)
    file(WRITE "${work}/Temp/hdr-state.txt" "")
    execute_process(COMMAND "${VIEWER}" "${file}" --smoke "${commands}"
        --screenshot "${work}/Temp/window.png" --shot-delay "${wait_ms}"
        WORKING_DIRECTORY "${work}" TIMEOUT 34 RESULT_VARIABLE rc
        OUTPUT_VARIABLE out ERROR_VARIABLE err)
    file(READ "${work}/Temp/hdr-state.txt" state)
    if(NOT rc EQUAL 0 OR NOT state OR state MATCHES "pending=1|native=1|linear=1|shown=0|overlap=1")
        message(FATAL_ERROR "HDR viewer state: ${rc} ${out} ${err} ${state}")
    endif()
    set(log "${state}" PARENT_SCOPE)
endfunction()

set(samples "${CMAKE_CURRENT_LIST_DIR}/fixtures/format-samples")
probe("${samples}/sample.hdr" "tab,hdrpanel,hdrread,hdrev:1,hdrread,hdrmode:2,hdrread,hdrmode:0,hdrread" 13600)
string(REGEX MATCHALL "center=[0-9]+" values "${log}")
list(LENGTH values n)
if(NOT n EQUAL 4 OR NOT log MATCHES "kind=1 ev=0 slider=1 switch=1"
   OR NOT log MATCHES "mode=2 meta=1 kind=1 ev=1 slider=0 switch=0" OR NOT log MATCHES "Radiance HDR")
    message(FATAL_ERROR "Radiance viewer failed: ${log}")
endif()
foreach(i RANGE 0 3)
    list(GET values ${i} value)
    string(REPLACE "center=" "" gray${i} "${value}")
endforeach()
if(NOT gray1 GREATER gray0 OR NOT gray0 EQUAL gray2 OR NOT gray1 EQUAL gray3)
    message(FATAL_ERROR "EV ignored or not restored: ${log}")
endif()

# 原地换曝光、关 HDR 均不能清掉旋转、反色，且不应把未调整的像素叠到画面上。
configure_file("${samples}/sample.hdr" "${work}/rotate.hdr" COPYONLY)
probe("${work}/rotate.hdr" "savemode:0,rotateright,negative,hdrpanel,hdrev:1,hdrread,hdrmode:2,hdrread,hdrmode:0" 14600)
file(REMOVE "${work}/rotate.hdr")
string(REGEX MATCHALL "preview=0 rot=90 neg=1" kept "${log}")
list(LENGTH kept count)
if(NOT count EQUAL 2 OR NOT log MATCHES "mode=2 meta=1 kind=1 ev=1 slider=0")
    message(FATAL_ERROR "Edits were lost while replacing the HDR frame: ${log}")
endif()

if(ENCODER)
    set(jpeg "${work}/generated.jpg")
    execute_process(COMMAND "${ENCODER}" --fixture "${jpeg}" RESULT_VARIABLE result TIMEOUT 15)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "Ultra HDR test image failed")
    endif()
    # --smoke 的命令都从启动时计时。拆开两段，避免长序列中相邻的粗粒度定时器
    # 合并触发。增益图重解码多留一拍，并在拖动前独立检查滑块已经恢复。
    probe("${jpeg}" "tab,hdrpanel,hdrread,hdrmeta,noop,hdrread,hdrmode:1,noop,hdrread,hdrmode:2,noop,hdrread,hdrmode:0,hdrread" 21000)
    foreach(expect "0 meta=1 kind=3 ev=0 slider=1 switch=1"
                   "0 meta=0 kind=0 ev=0 slider=0 switch=1"
                   "1 meta=0 kind=3 ev=0 slider=1 switch=0"
                   "2 meta=0 kind=0 ev=0 slider=0 switch=0")
        if(NOT log MATCHES "mode=${expect}")
            message(FATAL_ERROR "Gain map switch or mode ignored (${expect}): ${log}")
        endif()
    endforeach()
    probe("${jpeg}" "tab,hdrpanel,hdrread,hdrmeta,noop,hdrread,hdrdrag:1,hdrread,hdrrelease,noop,hdrread,hdrmeta" 18300)
    file(REMOVE "${jpeg}")
    if(NOT log MATCHES "mode=0 meta=0 kind=0 ev=0 slider=0"
       OR NOT log MATCHES "mode=0 meta=1 kind=3 ev=0 slider=1"
       OR NOT log MATCHES "kind=3 ev=1 [^\n]*sample=1 preview=1"
       OR NOT log MATCHES "kind=3 ev=1 [^\n]*sample=1 preview=0")
        message(FATAL_ERROR "No interactive EV preview, or stale preview after release: ${log}")
    endif()
    # 下一次启动必须仍记得识别开关，临时曝光则不跨会话。
    probe("${samples}/single.png" "hdrpanel,hdrread,hdrmeta,hdrread" 7000)
    if(NOT log MATCHES "mode=0 meta=0 kind=0 ev=0 slider=0"
       OR NOT log MATCHES "mode=0 meta=1 kind=0 ev=0 slider=0")
        message(FATAL_ERROR "Settings lost or false HDR on PNG: ${log}")
    endif()
endif()
file(REMOVE "${work}/Temp/window.png" "${work}/Temp/hdr-view.png")
