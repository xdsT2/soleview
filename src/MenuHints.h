#pragma once

#include <QCoreApplication>
#include <QString>

namespace MenuHints {

// 按稳定命令 ID 查找操作说明。右键菜单、快捷格、汉堡菜单复用同一条说明。
// 不在说明中写死快捷键；标题与当前按键由各自菜单提供。
struct Entry {
    const char *id;
    const char *source;
};

inline constexpr Entry kEntries[] = {
    { "open_image", QT_TRANSLATE_NOOP("MenuHints", "选择要打开的图片或文件夹") },
    { "select_image", QT_TRANSLATE_NOOP("MenuHints", "输入图片序号，跳到当前列表中的那一张") },
    { "locate_file", QT_TRANSLATE_NOOP("MenuHints", "在资源管理器中选中图片或其所在的压缩包") },
    { "image_info", QT_TRANSLATE_NOOP("MenuHints", "显示或隐藏图片信息、拍摄参数和性能数据") },
    { "copy_clipboard", QT_TRANSLATE_NOOP("MenuHints", "复制整张图像，动图复制当前帧") },
    { "copy_exif", QT_TRANSLATE_NOOP("MenuHints", "将图片的拍摄信息复制为文本") },
    { "copy_path", QT_TRANSLATE_NOOP("MenuHints", "复制完整路径，包含文件名和扩展名") },
    { "copy_visible", QT_TRANSLATE_NOOP("MenuHints", "只复制画布上当前看得到的区域") },
    { "copy_file", QT_TRANSLATE_NOOP("MenuHints", "复制图片文件，可直接粘贴到文件夹") },
    { "rename_file", QT_TRANSLATE_NOOP("MenuHints", "更改当前图片的文件名") },
    { "always_on_top", QT_TRANSLATE_NOOP("MenuHints", "让查看器保持在其他窗口上方") },
    { "parent_nav", QT_TRANSLATE_NOOP("MenuHints", "按位置跳转，或切换到相邻文件夹") },
    { "nav_next", QT_TRANSLATE_NOOP("MenuHints", "查看列表中的下一张图片") },
    { "nav_prev", QT_TRANSLATE_NOOP("MenuHints", "查看列表中的上一张图片") },
    { "nav_first", QT_TRANSLATE_NOOP("MenuHints", "跳到当前列表的第一张图片") },
    { "nav_last", QT_TRANSLATE_NOOP("MenuHints", "跳到当前列表的最后一张图片") },
    { "nav_next10", QT_TRANSLATE_NOOP("MenuHints", "向列表末尾跳 10 张") },
    { "nav_prev10", QT_TRANSLATE_NOOP("MenuHints", "向列表开头跳 10 张") },
    { "nav_rand_back", QT_TRANSLATE_NOOP("MenuHints", "优先从当前位置之后的图片中随机选一张") },
    { "nav_rand_fwd", QT_TRANSLATE_NOOP("MenuHints", "优先从当前位置之前的图片中随机选一张") },
    { "nav_folder_next", QT_TRANSLATE_NOOP("MenuHints", "切换到下一个图片文件夹") },
    { "nav_folder_prev", QT_TRANSLATE_NOOP("MenuHints", "切换到上一个图片文件夹") },
    { "parent_sort", QT_TRANSLATE_NOOP("MenuHints", "选择图片的排列依据和顺序") },
    { "sort_name", QT_TRANSLATE_NOOP("MenuHints", "按文件名排列图片") },
    { "sort_time", QT_TRANSLATE_NOOP("MenuHints", "按文件的最后修改时间排列") },
    { "sort_size", QT_TRANSLATE_NOOP("MenuHints", "按文件占用的空间排列") },
    { "sort_type", QT_TRANSLATE_NOOP("MenuHints", "按文件扩展名排列") },
    { "sort_desc", QT_TRANSLATE_NOOP("MenuHints", "勾选后按降序排列，取消勾选恢复升序") },
    { "parent_view", QT_TRANSLATE_NOOP("MenuHints", "选择原大、适合窗口或双页浏览") },
    { "view_actual", QT_TRANSLATE_NOOP("MenuHints", "以 100% 缩放查看图片") },
    { "view_fit", QT_TRANSLATE_NOOP("MenuHints", "等比缩放，让整张图片放进窗口") },
    { "view_fitwidth", QT_TRANSLATE_NOOP("MenuHints", "按窗口宽度缩放，长图可上下滚动查看") },
    { "view_two_l2r", QT_TRANSLATE_NOOP("MenuHints", "并排显示两页，从左向右阅读") },
    { "view_two_r2l", QT_TRANSLATE_NOOP("MenuHints", "并排显示两页，从右向左阅读") },
    { "parent_zoom", QT_TRANSLATE_NOOP("MenuHints", "调整显示比例，或让下一张沿用当前比例") },
    { "zoom_in", QT_TRANSLATE_NOOP("MenuHints", "放大当前画面，查看细节") },
    { "zoom_out", QT_TRANSLATE_NOOP("MenuHints", "缩小当前画面，查看更多内容") },
    { "zoom_lock", QT_TRANSLATE_NOOP("MenuHints", "切换图片时保留当前缩放比例") },
    { "zoom_100", QT_TRANSLATE_NOOP("MenuHints", "将显示比例恢复到 100%") },
    { "zoom_in1", QT_TRANSLATE_NOOP("MenuHints", "将缩放比例增加 1 个百分点") },
    { "zoom_out1", QT_TRANSLATE_NOOP("MenuHints", "将缩放比例减少 1 个百分点") },
    { "parent_group", QT_TRANSLATE_NOOP("MenuHints", "设置同名 RAW 和 JPG 的显示方式") },
    { "group_raw_jpg", QT_TRANSLATE_NOOP("MenuHints", "将同名 RAW 和 JPG 合并成一个浏览项") },
    { "group_show_raw", QT_TRANSLATE_NOOP("MenuHints", "分组时优先显示 RAW，取消勾选则优先显示 JPG") },
    { "view_pano", QT_TRANSLATE_NOOP("MenuHints", "在全景查看器中环视这张图片") },
    { "view_live_play", QT_TRANSLATE_NOOP("MenuHints", "播放实况照片，逐帧查看并保存选中的画面") },
    { "view_live_export", QT_TRANSLATE_NOOP("MenuHints", "将实况照片中的视频单独保存") },
    { "parent_interp", QT_TRANSLATE_NOOP("MenuHints", "选择缩放图片时的采样方式") },
    { "interp_bilinear", QT_TRANSLATE_NOOP("MenuHints", "采用双线性插值，优先保证缩放流畅") },
    { "interp_bicubic", QT_TRANSLATE_NOOP("MenuHints", "采用双三次插值，让缩放后的边缘更平滑") },
    { "interp_lanczos", QT_TRANSLATE_NOOP("MenuHints", "采用 Lanczos 插值，保留更多细节") },
    { "parent_fx", QT_TRANSLATE_NOOP("MenuHints", "调整色调、反色或翻转画面") },
    { "fx_negative", QT_TRANSLATE_NOOP("MenuHints", "反转画面中各个像素的颜色") },
    { "fx_gamma", QT_TRANSLATE_NOOP("MenuHints", "调整中间调的明暗") },
    { "fx_flipv", QT_TRANSLATE_NOOP("MenuHints", "将画面上下翻转") },
    { "fx_fliph", QT_TRANSLATE_NOOP("MenuHints", "将画面左右翻转") },
    { "parent_rotate", QT_TRANSLATE_NOOP("MenuHints", "旋转当前图片，或恢复原始方向") },
    { "rot_none", QT_TRANSLATE_NOOP("MenuHints", "清除旋转和翻转，恢复图片的原始方向") },
    { "rot_left", QT_TRANSLATE_NOOP("MenuHints", "将图片向左旋转 90°") },
    { "rot_right", QT_TRANSLATE_NOOP("MenuHints", "将图片向右旋转 90°") },
    { "rot_180", QT_TRANSLATE_NOOP("MenuHints", "将图片旋转半圈") },
    { "parent_transition", QT_TRANSLATE_NOOP("MenuHints", "选择画面的减淡或锐化效果") },
    { "fx_none", QT_TRANSLATE_NOOP("MenuHints", "关闭减淡和锐化效果") },
    { "fx_soften", QT_TRANSLATE_NOOP("MenuHints", "让画面颜色更淡") },
    { "fx_sharpen", QT_TRANSLATE_NOOP("MenuHints", "减淡画面并增强边缘细节") },
    { "group_file", QT_TRANSLATE_NOOP("MenuHints", "复制文件、用其他程序打开或打印图片") },
    { "wallpaper", QT_TRANSLATE_NOOP("MenuHints", "将当前图片设为桌面背景") },
    { "parent_copymore", QT_TRANSLATE_NOOP("MenuHints", "选择文件的复制位置") },
    { "copy_folder", QT_TRANSLATE_NOOP("MenuHints", "选择目标文件夹，保留原文件，不覆盖同名文件") },
    { "parent_openwith", QT_TRANSLATE_NOOP("MenuHints", "选择用于打开图片的程序") },
    { "open_editor", QT_TRANSLATE_NOOP("MenuHints", "在图像编辑器中打开当前文件") },
    { "convert_image", QT_TRANSLATE_NOOP("MenuHints", "转换当前图片的格式、尺寸或方向，也可以添加其他图片") },
    { "print", QT_TRANSLATE_NOOP("MenuHints", "打开打印对话框，选择打印机和打印选项") },
    { "print_preview", QT_TRANSLATE_NOOP("MenuHints", "先查看图片在纸张上的大小和位置") },
    { "delete_file", QT_TRANSLATE_NOOP("MenuHints", "移入回收站。若失败，会先询问是否永久删除") },
    { "settings", QT_TRANSLATE_NOOP("MenuHints", "调整看图、界面、快捷键和菜单等偏好") },
    { "about", QT_TRANSLATE_NOOP("MenuHints", "查看 SoleView 的版本和相关信息") },
    { "close_window", QT_TRANSLATE_NOOP("MenuHints", "关闭当前查看器窗口") },
    { "quit", QT_TRANSLATE_NOOP("MenuHints", "关闭当前 SoleView 窗口") },
    { "borderless", QT_TRANSLATE_NOOP("MenuHints", "隐藏或恢复窗口边框和工具栏") },
    { "save_as", QT_TRANSLATE_NOOP("MenuHints", "将图片另存到指定位置，可选择输出格式") },
    { "slideshow", QT_TRANSLATE_NOOP("MenuHints", "选择每张图片的播放时长，设置循环或随机播放") },
    { "slide_stop", QT_TRANSLATE_NOOP("MenuHints", "停止自动切换图片，停在当前画面") },
    { "slide_interval", QT_TRANSLATE_NOOP("MenuHints", "选择后开始播放。播放中选择可更改间隔") },
    { "slide_loop", QT_TRANSLATE_NOOP("MenuHints", "播到最后一张后，从第一张继续") },
    { "slide_random", QT_TRANSLATE_NOOP("MenuHints", "每次随机选择下一张图片") },
    { "bookmarks", QT_TRANSLATE_NOOP("MenuHints", "收藏当前图片，或查看和整理已有书签") },
    { "history", QT_TRANSLATE_NOOP("MenuHints", "重新打开最近看过的图片，或返回拖动进度条前的位置") },
    { "history_jumps", QT_TRANSLATE_NOOP("MenuHints", "返回最近六次跳转前的位置，也可右键单击底部进度条") },
    { "history_clear", QT_TRANSLATE_NOOP("MenuHints", "清空浏览记录和跳转记录，保留图片与书签") },
    { "history_empty", QT_TRANSLATE_NOOP("MenuHints", "打开图片后，可在这里重新查看") },
    { "bookmark_add", QT_TRANSLATE_NOOP("MenuHints", "把当前图片加入书签，方便下次打开") },
    { "bookmark_remove", QT_TRANSLATE_NOOP("MenuHints", "移除当前书签，保留图片文件") },
    { "bookmark_manage", QT_TRANSLATE_NOOP("MenuHints", "打开书签列表，查看或整理收藏的图片") },
    { "bookmark_clear", QT_TRANSLATE_NOOP("MenuHints", "立即清空全部书签，保留图片文件") },
    { "preferences", QT_TRANSLATE_NOOP("MenuHints", "打开 SoleView 偏好设置") },
    { "edit", QT_TRANSLATE_NOOP("MenuHints", "调整图片尺寸、翻转画面或批量转换文件") },
    { "resize", QT_TRANSLATE_NOOP("MenuHints", "输入百分比，按比例调整整张图片的尺寸") },
    { "batch_convert", QT_TRANSLATE_NOOP("MenuHints", "勾选图片，批量旋转、缩放或转换格式") },
    { "transfer", QT_TRANSLATE_NOOP("MenuHints", "把当前文件复制或移动到预设文件夹") },
    { "folder_copy", QT_TRANSLATE_NOOP("MenuHints", "复制到指定文件夹，原文件保留在原处") },
    { "folder_move", QT_TRANSLATE_NOOP("MenuHints", "移动到指定文件夹，原位置不再保留该文件") },
    { "folder_panel", QT_TRANSLATE_NOOP("MenuHints", "显示或隐藏常用图片文件夹面板") },
    { "folder_settings", QT_TRANSLATE_NOOP("MenuHints", "打开偏好设置，在“浏览”中配置图片文件夹") },
    { "folder_open", QT_TRANSLATE_NOOP("MenuHints", "在文件资源管理器中打开第一个预设文件夹") },
    { "browse", QT_TRANSLATE_NOOP("MenuHints", "浏览图片、切换面板或调整窗口显示方式") },
    { "filmstrip", QT_TRANSLATE_NOOP("MenuHints", "显示或隐藏缩略图胶片栏") },
    { "minimap", QT_TRANSLATE_NOOP("MenuHints", "放大图片时，用小地图查看当前画面的位置") },
    { "overview", QT_TRANSLATE_NOOP("MenuHints", "用缩略图网格浏览当前列表") },
    { "layers", QT_TRANSLATE_NOOP("MenuHints", "显示或隐藏当前 PSD 文件的图层面板") },
    { "prev_frame", QT_TRANSLATE_NOOP("MenuHints", "查看动图的上一帧") },
    { "next_frame", QT_TRANSLATE_NOOP("MenuHints", "查看动图的下一帧") },
    { "compare", QT_TRANSLATE_NOOP("MenuHints", "并排查看两张图片，比较细节") },
    { "fullscreen", QT_TRANSLATE_NOOP("MenuHints", "进入或退出全屏查看") },
    { "window_lock", QT_TRANSLATE_NOOP("MenuHints", "切换图片时保持窗口大小不变") },
    { "display", QT_TRANSLATE_NOOP("MenuHints", "调整浏览方式、缩放、旋转、排序和显示效果") },
    { "stretch", QT_TRANSLATE_NOOP("MenuHints", "允许小图放大到适合窗口的尺寸") },
    { "dark", QT_TRANSLATE_NOOP("MenuHints", "勾选使用深色界面，取消勾选切换到浅色") },
    { "top_lock", QT_TRANSLATE_NOOP("MenuHints", "让顶部工具栏保持可见，移开鼠标后也不收起") },
    { "bottom_lock", QT_TRANSLATE_NOOP("MenuHints", "让底部控制栏保持可见，移开鼠标后也不收起") },
};

inline QString forCommand(const QString &id)
{
    if (!id.isEmpty()) {
        for (const auto &entry : kEntries) {
            if (id == QLatin1String(entry.id))
                return QCoreApplication::translate("MenuHints", entry.source);
        }
    }
    return {};
}

} // namespace MenuHints
