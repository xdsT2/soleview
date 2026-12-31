# 拖动、保存、重启后的展示顺序。只在 CTest 目录内写测试配置，不用桌面鼠标。
cmake_minimum_required(VERSION 3.16)
if(NOT EXISTS "${SOLEVIEW_EXE}" OR NOT SOLEVIEW_WORK_ROOT)
    message(FATAL_ERROR "Missing test executable or working directory")
endif()

set(work "${SOLEVIEW_WORK_ROOT}/menu-drag")
file(MAKE_DIRECTORY "${work}")
set(ENV{QT_QPA_PLATFORM} "offscreen")
set(ENV{QT_SCALE_FACTOR} "1")
set(ENV{SOLEVIEW_TILE_ROOT} "${work}/tiles")
set(ini "${work}/user.ini")
set(ENV{SOLEVIEW_CONFIG_PATH} "${ini}")
file(WRITE "${ini}" "[config]\nlanguage=zh_CN\nappmenu\\copy_path=false\n")

function(run_editor name steps)
    set(shot "${work}/${name}.png")
    file(WRITE "${shot}.txt" "")
    execute_process(
        COMMAND "${SOLEVIEW_EXE}" --smoke "appmenushot:${shot}|1280x900||${steps}"
        WORKING_DIRECTORY "${work}"
        RESULT_VARIABLE code OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr TIMEOUT 30)
    file(READ "${shot}.txt" report)
    if(NOT code STREQUAL "0" OR NOT report MATCHES "final size=" OR report MATCHES " error=")
        message(FATAL_ERROR "${name} failed (${code}), see ${shot}.txt\n${stdout}\n${stderr}")
    endif()
    set(report "${report}" PARENT_SCOPE)
endfunction()

function(expect token)
    string(FIND "${report}" "${token}" at)
    if(at LESS 0)
        message(FATAL_ERROR "Missing ${token} in ${work}")
    endif()
endfunction()

string(CONCAT steps
    "drag=select_image:locate_file:after;state=ordered;drag=select_image:locate_file:cancel;"
    "expand=group_browse;drag=parent_sort:group_image:before;drag=parent_sort:parent_view:after;"
    "drag=quick4:group_image:after;toggle=group_file;drag=quick2:group_file:before;toggle=group_file;"
    "drag=copy_path:quick2:after;state=pinned;drag=quick2:copy_exif:before;"
    "find=文件;drag=locate_file:group_file:after;clear;state=done")
run_editor(edit "${steps}")
expect("drag=select_image:locate_file:after ghost=1 hint=2")
expect("ordered.preview.main=locate_file,select_image,")
expect("drag=select_image:locate_file:cancel changed=0")
expect("drag=parent_sort:group_image:before ghost=1 hint=0")
expect("drag=parent_sort:group_image:before changed=0")
expect("drag=parent_sort:parent_view:after changed=1")
expect("drag=quick4:group_image:after changed=0")
expect("drag=quick2:group_file:before ghost=1 hint=0")
expect("drag=quick2:group_file:before changed=0")
expect("pinned.preview.quick=open_image,copy_clipboard,copy_path,delete_file,settings")
expect("drag=locate_file:group_file:after ghost=1 hint=3")
expect("done.preview.main=select_image,image_info,copy_path,copy_exif,")
expect("parent_view,parent_sort,")
expect("done.preview.group_file=wallpaper,copy_folder,open_editor,print,print_preview,locate_file")
if(NOT report MATCHES "copy_path y=[0-9]+ h=[0-9]+ expanded=-1 switch=1 enabled=0")
    message(FATAL_ERROR "Pinning a hidden command must update its switch and lock the body row")
endif()
foreach(section main quick group_file)
    string(REGEX MATCH "done\\.preview\\.${section}=([^\r\n]+)" match "${report}")
    if(NOT match)
        message(FATAL_ERROR "Missing preview for ${section}")
    endif()
    set(saved_${section} "${CMAKE_MATCH_1}")
endforeach()

run_editor(reopen "state=reopened")
foreach(section main quick group_file)
    string(REGEX MATCH "reopened\\.preview\\.${section}=([^\r\n]+)" match "${report}")
    if(NOT CMAKE_MATCH_1 STREQUAL saved_${section})
        message(FATAL_ERROR "Preview changed after reopening: ${section}")
    endif()
endforeach()

file(WRITE "${ini}" "[config]\nlanguage=zh_CN\ntheme=light\nappmenu\\quick_max=6\n")
set(ENV{QT_SCALE_FACTOR} "1.25")
run_editor(six "drag=copy_path:quick5:after;drag=quick5:quick0:before;drag=quick0:quick5:cancel")
expect("drag=quick0:quick5:cancel changed=0")
expect("final.preview.quick=copy_path,open_image,copy_clipboard,rename_file,delete_file,settings")

# 缩放中、停手后以及折叠重排时逐一比较 13 个按钮的位置和尺寸。
# 搜索暂时显示命中项，不能改写手动折叠状态或丢失已展开的子菜单。
file(WRITE "${ini}" "[config]\nlanguage=zh_CN\ntheme=light\nappmenu\\quick_max=6\n")
string(CONCAT nav_steps
    "state=large;expand=group_browse;expand=parent_sort;state=opened;foldmain;state=mainfold;"
    "find=按序号跳转;foldmain;state=filtered;clear;state=cleared;"
    "live=919x719;state=narrowing;live=900x660;state=minimum;settle;state=small;"
    "expand=group_browse;state=folded;size=920x720;state=boundary;expand=group_browse;"
    "state=reopened;foldmain;state=unfold;live=1280x680;state=wide;settle;"
    "size=1280x900;state=restored;page=0;state=general;page=9;state=returned")
run_editor(navigation "${nav_steps}")
string(REGEX MATCH "large\\.nav=([^\r\n]+)" match "${report}")
set(nav_rects "${CMAKE_MATCH_1}")
string(REGEX MATCHALL "10,[0-9]+,212,32" buttons "${nav_rects}")
list(LENGTH buttons button_count)
if(NOT nav_rects MATCHES "^232/13/1/" OR NOT button_count EQUAL 13)
    message(FATAL_ERROR "Navigation has clipped, overlapping or uneven rows: ${nav_rects}")
endif()
foreach(phase opened mainfold filtered cleared narrowing minimum small folded boundary
              reopened unfold wide restored general returned final)
    expect("${phase}.nav=${nav_rects}")
endforeach()
expect("mainfold.fold=0/0/1/1")
expect("filtered.fold=0/1/0/0")
expect("cleared.fold=0/0/1/1")
expect("small.fold=0/0/1/1")
expect("folded.fold=0/0/0/0")
expect("reopened.fold=0/0/1/1")
expect("returned.fold=1/1/1/1")

# 不展开任何分组，收起最后一块内容。过往此时列表限高会把搜索与快捷区撑开。
file(WRITE "${ini}" "[config]\nlanguage=zh_CN\n")
set(ENV{QT_SCALE_FACTOR} "1")
run_editor(foldall "state=before;foldmain;wait=100;state=closed;size=900x660;state=tiny;size=1280x900;state=tall;foldmain;state=again")
string(REGEX MATCH "before\\.pinned=([^\r\n]+)" match "${report}")
set(pinned "${CMAKE_MATCH_1}")
if(NOT pinned)
    message(FATAL_ERROR "Missing pinned controls geometry")
endif()
foreach(step closed tiny tall again)
    expect("${step}.pinned=${pinned}")
endforeach()
expect("closed.fold=0/0/0/0")
expect("tall.fold=0/0/0/0")
expect("again.fold=1/1/0/0")

# 四个标题均靠左、同宽且高 40，相邻卡片各留 10，首组前的空隙也必须保留。
foreach(step closed tiny tall)
    string(REGEX MATCH "${step}\\.headers=0,0,([0-9]+),40" first_header "${report}")
    set(w "${CMAKE_MATCH_1}")
    if(NOT first_header OR w LESS 1)
        message(FATAL_ERROR "Missing or misaligned main menu header at ${step}")
    endif()
    expect("${step}.headers=0,0,${w},40|0,50,${w},40|0,100,${w},40|0,150,${w},40")
endforeach()

# 不改过往记录。旧配置、用户主动恢复、写盘重开和全新配置的右键预览分别核对。
file(WRITE "${ini}" "[config]\nlanguage=zh_CN\n")
run_editor(upgrade "state=old;reset;state=restored;toggle=convert_image;state=off;reset;state=again")
expect("old.preview.main=select_image,locate_file,image_info,copy_exif,copy_path,copy_visible,copy_file,")
expect("old.preview.group_file=wallpaper,copy_folder,open_editor,print,print_preview")
expect("off.preview.main=locate_file,image_info,copy_file,parent_copymore,save_as,parent_image_actions,")
function(expect_new_menu state)
    expect("${state}.preview.quick=open_image,copy_clipboard,rename_file,delete_file,settings")
    expect("${state}.preview.main=locate_file,image_info,copy_file,parent_copymore,save_as,convert_image,parent_image_actions,parent_print,parent_browse_sort,parent_zoom,always_on_top,quit")
    expect("${state}.preview.parent_copymore=copy_path,copy_visible,copy_exif,copy_folder")
    expect("${state}.preview.parent_image_actions=rot_left,rot_right,open_editor,wallpaper")
    expect("${state}.preview.parent_print=print,print_preview")
    expect("${state}.preview.parent_browse_sort=select_image,view_two_l2r,view_two_r2l,view_pano,sort_name,sort_time,sort_size,sort_type,sort_desc")
    expect("${state}.preview.parent_zoom=view_fit,view_fitwidth,view_actual,zoom_in,zoom_out,zoom_100,zoom_in1,zoom_out1,zoom_lock")
endfunction()
expect_new_menu(restored)
expect_new_menu(again)
run_editor(restart "state=restart")
expect_new_menu(restart)
file(WRITE "${ini}" "")
run_editor(fresh "state=fresh")
expect_new_menu(fresh)

# 新布局内的二级排序、满格替换和父级开关必须在实际预览和重启后保持一致。
string(CONCAT grouped_steps
    "expand=group_file;expand=parent_copymore;drag=copy_path:copy_exif:after;state=sorted;"
    "drag=copy_path:quick1:after;state=pinned;toggle=parent_print;state=noprint")
run_editor(grouped "${grouped_steps}")
expect("drag=copy_path:copy_exif:after changed=1")
expect("sorted.preview.parent_copymore=copy_visible,copy_exif,copy_path,copy_folder")
expect("pinned.preview.parent_print=print,print_preview")
function(expect_edited_menu state)
    expect("${state}.preview.quick=open_image,copy_path,rename_file,delete_file,settings")
    expect("${state}.preview.main=locate_file,image_info,copy_clipboard,copy_file,parent_copymore,save_as,convert_image,parent_image_actions,parent_browse_sort,parent_zoom,always_on_top,quit")
    expect("${state}.preview.parent_copymore=copy_visible,copy_exif,copy_folder")
endfunction()
expect_edited_menu(noprint)
run_editor(grouped_reopen "state=saved;reset;state=back")
expect_edited_menu(saved)
expect_new_menu(back)
