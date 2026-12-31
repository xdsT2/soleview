#pragma once

#include <QCoreApplication>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>

// 应用内右键菜单目录。
// ---------------------------------------------------------------------------
// 唯一事实来源：MainWindow::buildContextMenu 组装菜单、SettingsDialog 上下文
// 菜单页列开关、Config 默认值判定，三处都从这张表取，不允许各自再抄一份。
//
// 可见性只保存「有开关的节点」的值（键 config/appmenu/<id>），生效可见性 =
// 本项开关 × 各级祖先总开关（Config::appMenuVisible 逐级上溯）：
//   - Section 五个根组（打开与定位 / 常用动作 / 任务菜单 / 危险操作 / 应用），
//             有总开关；只用于设置页的层级收纳，菜单里不产生额外节点；
//   - Group   三个外层收纳分组（浏览与显示 / 图像处理 / 文件操作），有总开关；
//   - Parent  组内具体子菜单，仅父项有总开关，末级子命令随父项整体显隐；
//   - Single  可独立配置的单命令；
//   - Fixed   固定命令（设置… / 设为桌面壁纸… / 打印预览…），无开关，随所在组显隐；
//   - Leaf    只展示随父入口显示的子菜单命令或执行参数。
// 单个可配置子项由父开关代表（如「危险操作 → 删除」）。
// 缺键沿用原顺序与 defOn。仅空配置和用户主动重置写入 defaultBodyLayout 与
// kBodyDefaults 的差异，避免升级时改变从未编辑过菜单的旧配置。
//
// 除可见性目录外，本文件还持有「顶部快捷区」目录（kQuickCandidates /
// defaultQuickActions / normalizeQuickActions）：快捷区默认 5 格，可选 6 格，进了快捷区的
// 命令由 bodyHiddenByQuick 从正文去重，移出后自动回退正文原位。
namespace AppMenu {

enum Kind { Single, Group, Parent, Fixed, Leaf, Section };

struct Node {
    const char *id;      // 配置键 config/appmenu/<id>
    const char *icon;    // MenuIcons 图标名（菜单与设置页同一套线性图标）
    Kind kind;
    bool defOn;          // 默认可见（缺键时的取值）
    const char *parent;  // 父节点 id；"" = 顶层
};

inline const Node kNodes[] = {
    // —— 打开与定位（根组 + 3 个一级单命令）——
    // 2026-11-21 打开入口单：原「打开文件夹…」并入「打开」——同一个选择器里既能
    // 确认图片文件，也能确认文件夹，因此不再有独立的 open_folder 节点（设置大纲与
    // 预览也随目录自动少一行，不会出现「大纲有、菜单没有」的分叉）。
    {"group_open",     "folder-open",  Section,true,  ""},
    {"open_image",     "image",        Single, true,  "group_open"},
    {"select_image",   "images",       Single, true,  "group_open"},
    {"locate_file",    "folder-target",Single, true,  "group_open"},
    // —— 常用动作（根组 + 3 个一级单命令）——
    {"group_common",   "dots",         Section,true,  ""},
    {"image_info",     "info",         Single, true,  "group_common"},
    {"copy_clipboard", "copy",         Single, true,  "group_common"},
    {"copy_exif",      "info",         Single, true,  "group_common"},
    {"copy_path",      "folder-target",Single, true,  "group_common"},
    {"copy_visible",   "image",        Single, true,  "group_common"},
    {"copy_file",      "copy-more",    Single, true,  "group_common"},
    // #88 顶部快捷区（2026-12-07）：重命名此前只在快捷区出现，没有正文位置；
    // 收进目录后「从快捷区移出」就有正文原位可回退，设置页大纲与预览也同源。
    {"rename_file",    "pencil",       Single, true,  "group_common"},
    {"always_on_top",  "pin",          Single, true,  "group_common"},
    // —— 任务菜单（根组；下辖三个收纳分组）——
    {"group_task",     "grid",         Section,true,  ""},
    {"group_browse",   "browse",       Group,  true,  "group_task"},
    {"parent_nav",     "nav",          Parent, false, "group_browse"},
    {"nav_next",       "chev-right",   Leaf,   true,  "parent_nav"},
    {"nav_prev",       "chev-left",    Leaf,   true,  "parent_nav"},
    {"nav_first",      "first",        Leaf,   true,  "parent_nav"},
    {"nav_last",       "last",         Leaf,   true,  "parent_nav"},
    {"nav_next10",     "chev-right",   Leaf,   true,  "parent_nav"},
    {"nav_prev10",     "chev-left",    Leaf,   true,  "parent_nav"},
    {"nav_rand_back",  "shuffle",      Leaf,   true,  "parent_nav"},
    {"nav_rand_fwd",   "shuffle",      Leaf,   true,  "parent_nav"},
    {"nav_folder_next","folder-next",  Leaf,   true,  "parent_nav"},
    {"nav_folder_prev","folder-prev",  Leaf,   true,  "parent_nav"},
    {"parent_sort",    "sort",         Parent, true,  "group_browse"},
    {"sort_name",      "text",         Leaf,   true,  "parent_sort"},
    {"sort_time",      "clock",        Leaf,   true,  "parent_sort"},
    {"sort_size",      "size",         Leaf,   true,  "parent_sort"},
    {"sort_type",      "tag",          Leaf,   true,  "parent_sort"},
    {"sort_desc",      "sort-desc",    Leaf,   true,  "parent_sort"},
    {"parent_view",    "view",         Parent, true,  "group_browse"},
    {"view_actual",    "frame",        Leaf,   true,  "parent_view"},
    {"view_fit",       "fit-window",   Leaf,   true,  "parent_view"},
    {"view_fitwidth",  "fit-width",    Leaf,   true,  "parent_view"},
    {"view_two_l2r",   "book",         Leaf,   true,  "parent_view"},
    {"view_two_r2l",   "book",         Leaf,   true,  "parent_view"},
    // #124：缩放工具是基础查看能力，出厂必须默认可见（0.9.2.3 误置 false 导致
    // 右键菜单丢失放大/缩小入口）；用户仍可在设置页关闭整组。
    {"parent_zoom",    "zoom",         Parent, true,  "group_browse"},
    {"zoom_in",        "zoom-in",      Leaf,   true,  "parent_zoom"},
    {"zoom_out",       "zoom-out",     Leaf,   true,  "parent_zoom"},
    {"zoom_lock",      "lock",         Leaf,   true,  "parent_zoom"},
    {"zoom_100",       "frame",        Leaf,   true,  "parent_zoom"},
    {"zoom_in1",       "zoom-in",      Leaf,   true,  "parent_zoom"},
    {"zoom_out1",      "zoom-out",     Leaf,   true,  "parent_zoom"},
    // RAW+JPG 分组显示（派单 2026-11-18）：子菜单两个勾选项，父项常驻。
    // 两个子项都是「行为开关」而不是菜单可见性开关的纯装饰：勾选态来自
    // config/group_raw_jpg 与 config/group_show_raw，与设置页开关同源。
    // 位序与 MainWindow::buildContextMenu 一致：排在「缩放工具」之后，预览才不会错位。
    {"parent_group",   "images",       Parent, true,  "group_browse"},
    {"group_raw_jpg",  "images",       Leaf,   true,  "parent_group"},
    {"group_show_raw", "image",        Leaf,   true,  "parent_group"},
    // 360° 全景入口（2026-11-28 起常驻右键）：默认开启，可在「设置 → 查看器
    // 右键菜单」独立关闭。目录父级挂在「浏览与显示」分组下：parent_view 的其余
    // 子项都是 Leaf（不可配置），若挂在它下面按开关层级规则不会得到独立开关。
    {"view_pano",      "view",         Single, true,  "group_browse"},
    // 实况照片（B1 / Issue #12）：两个条件项，只在「当前图确实命中实况视频」时
    // 出现在右键「浏览方式」里（其余时机整项省略，不占可见菜单空间）。
    // 与 view_pano 同层级：设置页可以关掉这两个开关，关掉后即便命中也不显示。
    {"view_live_play",  "play",        Single, true,  "group_browse"},
    {"view_live_export","save-edit",   Single, true,  "group_browse"},
    // —— 图像处理（外层分组，总开关；默认四个子项全关，整组不出现父入口）——
    {"group_image",    "imageproc",    Group,  true,  "group_task"},
    {"parent_interp",  "interp",       Parent, false, "group_image"},
    {"interp_bilinear","interp",       Leaf,   true,  "parent_interp"},
    {"interp_bicubic", "interp",       Leaf,   true,  "parent_interp"},
    {"interp_lanczos", "interp",       Leaf,   true,  "parent_interp"},
    {"parent_fx",      "sparkle",      Parent, false, "group_image"},
    {"fx_negative",    "invert",       Leaf,   true,  "parent_fx"},
    {"fx_gamma",       "eq",           Leaf,   true,  "parent_fx"},
    {"fx_flipv",       "flip-v",       Leaf,   true,  "parent_fx"},
    {"fx_fliph",       "flip-h",       Leaf,   true,  "parent_fx"},
    {"parent_rotate",  "rotate",       Parent, false, "group_image"},
    {"rot_none",       "image",        Leaf,   true,  "parent_rotate"},
    {"rot_left",       "rotate",       Leaf,   true,  "parent_rotate"},
    {"rot_right",      "rotate-cw",    Leaf,   true,  "parent_rotate"},
    {"rot_180",        "rotate",       Leaf,   true,  "parent_rotate"},
    {"parent_transition","transition", Parent, false, "group_image"},
    {"fx_none",        "minus",        Leaf,   true,  "parent_transition"},
    {"fx_soften",      "transition",   Leaf,   true,  "parent_transition"},
    {"fx_sharpen",     "sparkle",      Leaf,   true,  "parent_transition"},
    // —— 文件操作（外层分组，总开关；壁纸/打印为固定行，无开关）——
    {"group_file",     "folder",       Group,  true,  "group_task"},
    {"wallpaper",      "monitor",      Fixed,  true,  "group_file"},
    {"parent_copymore","stack",        Parent, true,  "group_file"},
    {"copy_folder",    "folder-copy",  Leaf,   true,  "parent_copymore"},
    {"parent_openwith","open-with",    Parent, true,  "group_file"},
    {"open_editor",    "pencil",       Leaf,   true,  "parent_openwith"},
    {"convert_image",  "imageproc",    Single, false, "group_file"},
    {"print",          "printer",      Single, true,  "group_file"},
    {"print_preview",  "eye",          Fixed,  true,  "group_file"},
    // —— 危险操作（唯一可配置入口继承父开关）——
    {"group_danger",   "trash",        Section,true,  ""},
    {"delete_file",    "trash",        Single,   true,  "group_danger"},
    // —— 应用（根组 4 项：设置… 固定显示，其余三个各有开关）——
    {"group_app",      "sliders",      Section,true,  ""},
    {"settings",       "sliders",      Fixed,  true,  "group_app"},
    {"about",          "info",         Single, true,  "group_app"},
    {"close_window",   "x",            Single, true,  "group_app"},
    {"quit",           "logout",       Single, true,  "group_app"},

    // 新命令追加到旧目录末尾，保留未存布局时的相邻关系和原地拖放判定。
    {"parent_browse_sort","sort",     Parent, false, "group_browse"},
    {"view_gif_play",  "play",         Single, false, "group_browse"},
    {"parent_image_actions","sliders", Parent, false, "group_image"},
    {"save_as",        "save-edit",    Single, false, "group_file"},
    {"parent_print",    "printer",      Parent, false, "group_file"},
};

inline const Node *find(const QString &id)
{
    static const auto nodes = [] {
        QHash<QString, const Node *> index;
        for (const auto &node : kNodes)
            index.insert(QLatin1String(node.id), &node);
        return index;
    }();
    return nodes.value(id, nullptr);
}

// A leaf of an actual submenu may be placed directly in the first-level
// menu. Root actions and structural nodes are already at their own level.
inline bool canPromote(const QString &id)
{
    const Node *node = find(id);
    if (!node)
        return false;
    // 保留旧版 promoted_actions 中的打印入口；文件操作里的独立命令也可升一级。
    if (node->kind == Single)
        return QLatin1String(node->parent) == QLatin1String("group_file");
    if (node->kind != Leaf && node->kind != Fixed)
        return false;
    const Node *parent = find(QLatin1String(node->parent));
    return parent && (parent->kind == Parent || parent->kind == Group);
}

inline bool defaultOn(const QString &id)
{
    const Node *n = find(id);
    return n ? n->defOn : false;
}

// 目录语义：固定项和执行参数不参与可见性配置。
inline bool canConfigure(const Node &n)
{
    return n.kind == Single || n.kind == Group || n.kind == Parent || n.kind == Section;
}

// 防呆关键入口（J-2）：永不可被配置隐藏。「设置…」是菜单内唯一通往设置页 /
// 「恢复默认菜单」的恢复路径，无论配置如何改动都强制可见；启动时若被配置藏起，
// Config 自愈回落为可见并写日志。新增关键入口只需补到这张判定里。
inline bool isCriticalEntry(const QString &id)
{
    return id == QLatin1String("settings");
}

inline QString parentOf(const QString &id)
{
    const Node *n = find(id);
    return n ? QLatin1String(n->parent) : QString();
}

// 直接子级（按表内顺序）
inline QVector<const Node *> childrenOf(const QString &id)
{
    QVector<const Node *> out;
    for (const Node &n : kNodes) {
        if (id.isEmpty()) {
            if (!n.parent[0]) {
                out.append(&n);
            }
        } else if (QLatin1String(n.parent) == id) {
            out.append(&n);
        }
    }
    return out;
}

// 可独立配置的直接子级数量（规格 §开关判定：0 / 1 / ≥2 决定开关层级）。
// 固定项与末级展示行不计入。
inline int configurableChildCount(const QString &id)
{
    int n = 0;
    for (const Node *c : childrenOf(id)) {
        if (canConfigure(*c)) {
            ++n;
        }
    }
    return n;
}

inline bool ownsSwitch(const Node &n)
{
    return canConfigure(n)
           && (!n.parent[0] || configurableChildCount(QLatin1String(n.parent)) >= 2);
}

// 节点显示名：末级子命令按设计图文案；父项/分组/一级命令由组装方给定
// （菜单/设置页都用同一份，避免两处文案漂移）。
// 多语言派单（2026-11-15）：原为硬编码 QStringLiteral，界面切语言后右键菜单
// 仍是中文。改为 QT_TRANSLATE_NOOP 表 + QCoreApplication::translate 查表，
// 简中行为不变（translate 无译文时原样返回），菜单/设置页共用同一份文案。
inline const char *labelSource(const QString &id)
{
    if (id == QLatin1String("nav_next"))          return QT_TRANSLATE_NOOP("AppMenu", "下一张");
    if (id == QLatin1String("nav_prev"))          return QT_TRANSLATE_NOOP("AppMenu", "上一张");
    if (id == QLatin1String("nav_first"))         return QT_TRANSLATE_NOOP("AppMenu", "第一张");
    if (id == QLatin1String("nav_last"))          return QT_TRANSLATE_NOOP("AppMenu", "最后一张");
    if (id == QLatin1String("nav_next10"))        return QT_TRANSLATE_NOOP("AppMenu", "向后跳 10 张");
    if (id == QLatin1String("nav_prev10"))        return QT_TRANSLATE_NOOP("AppMenu", "向前跳 10 张");
    if (id == QLatin1String("nav_rand_back"))     return QT_TRANSLATE_NOOP("AppMenu", "向后随机跳转");
    if (id == QLatin1String("nav_rand_fwd"))      return QT_TRANSLATE_NOOP("AppMenu", "向前随机跳转");
    if (id == QLatin1String("nav_folder_next"))   return QT_TRANSLATE_NOOP("AppMenu", "下一个文件夹");
    if (id == QLatin1String("nav_folder_prev"))   return QT_TRANSLATE_NOOP("AppMenu", "上一个文件夹");
    if (id == QLatin1String("sort_name"))         return QT_TRANSLATE_NOOP("AppMenu", "按名称");
    if (id == QLatin1String("sort_time"))         return QT_TRANSLATE_NOOP("AppMenu", "按修改时间");
    if (id == QLatin1String("sort_size"))         return QT_TRANSLATE_NOOP("AppMenu", "按文件大小");
    if (id == QLatin1String("sort_type"))         return QT_TRANSLATE_NOOP("AppMenu", "按类型");
    if (id == QLatin1String("sort_desc"))         return QT_TRANSLATE_NOOP("AppMenu", "降序");
    if (id == QLatin1String("view_actual"))       return QT_TRANSLATE_NOOP("AppMenu", "实际大小");
    if (id == QLatin1String("view_fit"))          return QT_TRANSLATE_NOOP("AppMenu", "适合窗口");
    if (id == QLatin1String("view_fitwidth"))     return QT_TRANSLATE_NOOP("AppMenu", "适合宽度");
    if (id == QLatin1String("view_two_l2r"))      return QT_TRANSLATE_NOOP("AppMenu", "智能双页 (左至右)");
    if (id == QLatin1String("view_two_r2l"))      return QT_TRANSLATE_NOOP("AppMenu", "智能双页 (右至左)");
    if (id == QLatin1String("parent_group"))      return QT_TRANSLATE_NOOP("AppMenu", "分组显示");
    if (id == QLatin1String("group_raw_jpg"))     return QT_TRANSLATE_NOOP("AppMenu", "RAW+JPG 分组显示");
    if (id == QLatin1String("group_show_raw"))    return QT_TRANSLATE_NOOP("AppMenu", "优先显示 RAW");
    if (id == QLatin1String("zoom_in"))           return QT_TRANSLATE_NOOP("AppMenu", "放大");
    if (id == QLatin1String("zoom_out"))          return QT_TRANSLATE_NOOP("AppMenu", "缩小");
    if (id == QLatin1String("zoom_lock"))         return QT_TRANSLATE_NOOP("AppMenu", "锁定缩放");
    if (id == QLatin1String("zoom_100"))          return QT_TRANSLATE_NOOP("AppMenu", "100%");
    if (id == QLatin1String("zoom_in1"))          return QT_TRANSLATE_NOOP("AppMenu", "放大 (1%)");
    if (id == QLatin1String("zoom_out1"))         return QT_TRANSLATE_NOOP("AppMenu", "缩小 (1%)");
    if (id == QLatin1String("interp_bilinear"))   return QT_TRANSLATE_NOOP("AppMenu", "Bilinear 插值 (快)");
    if (id == QLatin1String("interp_bicubic"))    return QT_TRANSLATE_NOOP("AppMenu", "Bicubic 插值 (慢，高品质)");
    if (id == QLatin1String("interp_lanczos"))    return QT_TRANSLATE_NOOP("AppMenu", "Lanczos 插值 (慢，高品质)");
    if (id == QLatin1String("fx_negative"))       return QT_TRANSLATE_NOOP("AppMenu", "反色");
    if (id == QLatin1String("fx_gamma"))          return QT_TRANSLATE_NOOP("AppMenu", "调整 Gamma…");
    if (id == QLatin1String("fx_flipv"))          return QT_TRANSLATE_NOOP("AppMenu", "垂直翻转");
    if (id == QLatin1String("fx_fliph"))          return QT_TRANSLATE_NOOP("AppMenu", "水平翻转");
    if (id == QLatin1String("rot_none"))          return QT_TRANSLATE_NOOP("AppMenu", "重置旋转和翻转");
    if (id == QLatin1String("rot_left"))          return QT_TRANSLATE_NOOP("AppMenu", "逆时针 90°");
    if (id == QLatin1String("rot_right"))         return QT_TRANSLATE_NOOP("AppMenu", "顺时针 90°");
    if (id == QLatin1String("rot_180"))           return QT_TRANSLATE_NOOP("AppMenu", "旋转 180°");
    if (id == QLatin1String("fx_none"))           return QT_TRANSLATE_NOOP("AppMenu", "无");
    if (id == QLatin1String("fx_soften"))         return QT_TRANSLATE_NOOP("AppMenu", "减淡");
    if (id == QLatin1String("fx_sharpen"))        return QT_TRANSLATE_NOOP("AppMenu", "减淡 + 锐化");
    if (id == QLatin1String("copy_folder"))       return QT_TRANSLATE_NOOP("AppMenu", "复制到文件夹…");
    if (id == QLatin1String("open_editor"))       return QT_TRANSLATE_NOOP("AppMenu", "用图像编辑器打开");
    // 父项 / 分组 / 一级命令
    if (id == QLatin1String("group_open"))        return QT_TRANSLATE_NOOP("AppMenu", "打开与定位");
    if (id == QLatin1String("group_common"))      return QT_TRANSLATE_NOOP("AppMenu", "常用动作");
    if (id == QLatin1String("group_task"))        return QT_TRANSLATE_NOOP("AppMenu", "任务菜单");
    if (id == QLatin1String("group_danger"))      return QT_TRANSLATE_NOOP("AppMenu", "危险操作");
    if (id == QLatin1String("group_app"))         return QT_TRANSLATE_NOOP("AppMenu", "应用");
    if (id == QLatin1String("open_image"))        return QT_TRANSLATE_NOOP("AppMenu", "打开…");
    if (id == QLatin1String("select_image"))      return QT_TRANSLATE_NOOP("AppMenu", "按序号跳转…");
    if (id == QLatin1String("locate_file"))       return QT_TRANSLATE_NOOP("AppMenu", "在文件夹中显示");
    if (id == QLatin1String("image_info"))        return QT_TRANSLATE_NOOP("AppMenu", "图片信息");
    if (id == QLatin1String("copy_clipboard"))    return QT_TRANSLATE_NOOP("AppMenu", "复制整张图像");
    if (id == QLatin1String("copy_exif"))         return QT_TRANSLATE_NOOP("AppMenu", "复制 EXIF 信息");
    if (id == QLatin1String("copy_path"))         return QT_TRANSLATE_NOOP("AppMenu", "复制完整路径");
    if (id == QLatin1String("copy_visible"))      return QT_TRANSLATE_NOOP("AppMenu", "复制可见画面");
    if (id == QLatin1String("copy_file"))         return QT_TRANSLATE_NOOP("AppMenu", "复制图片文件");
    if (id == QLatin1String("rename_file"))       return QT_TRANSLATE_NOOP("AppMenu", "重命名…");
    if (id == QLatin1String("always_on_top"))     return QT_TRANSLATE_NOOP("AppMenu", "窗口置顶");
    if (id == QLatin1String("group_browse"))      return QT_TRANSLATE_NOOP("AppMenu", "浏览与显示");
    if (id == QLatin1String("parent_nav"))        return QT_TRANSLATE_NOOP("AppMenu", "浏览导航");
    if (id == QLatin1String("parent_sort"))       return QT_TRANSLATE_NOOP("AppMenu", "排序方式");
    if (id == QLatin1String("parent_view"))       return QT_TRANSLATE_NOOP("AppMenu", "浏览方式");
    if (id == QLatin1String("view_pano"))         return QT_TRANSLATE_NOOP("AppMenu", "以 360° 查看");
    if (id == QLatin1String("parent_browse_sort")) return QT_TRANSLATE_NOOP("AppMenu", "浏览与排序");
    if (id == QLatin1String("parent_print"))      return QT_TRANSLATE_NOOP("AppMenu", "打印与预览");
    if (id == QLatin1String("parent_image_actions")) return QT_TRANSLATE_NOOP("AppMenu", "图片操作");
    if (id == QLatin1String("save_as"))           return QT_TRANSLATE_NOOP("AppMenu", "另存为…");
    if (id == QLatin1String("view_gif_play"))     return QT_TRANSLATE_NOOP("AppMenu", "播放 GIF / 逐帧选存");
    if (id == QLatin1String("view_live_play"))    return QT_TRANSLATE_NOOP("AppMenu", "播放实况 / 逐帧选存");
    if (id == QLatin1String("view_live_export"))  return QT_TRANSLATE_NOOP("AppMenu", "导出动态视频…");
    if (id == QLatin1String("parent_zoom"))       return QT_TRANSLATE_NOOP("AppMenu", "缩放工具");
    if (id == QLatin1String("group_image"))       return QT_TRANSLATE_NOOP("AppMenu", "图像处理");
    if (id == QLatin1String("parent_interp"))     return QT_TRANSLATE_NOOP("AppMenu", "插值算法");
    if (id == QLatin1String("parent_fx"))         return QT_TRANSLATE_NOOP("AppMenu", "图片效果");
    if (id == QLatin1String("parent_rotate"))     return QT_TRANSLATE_NOOP("AppMenu", "图像旋转");
    if (id == QLatin1String("parent_transition")) return QT_TRANSLATE_NOOP("AppMenu", "过渡效果");
    if (id == QLatin1String("group_file"))        return QT_TRANSLATE_NOOP("AppMenu", "文件操作");
    if (id == QLatin1String("wallpaper"))         return QT_TRANSLATE_NOOP("AppMenu", "设为桌面壁纸…");
    if (id == QLatin1String("parent_copymore"))   return QT_TRANSLATE_NOOP("AppMenu", "复制更多");
    if (id == QLatin1String("parent_openwith"))   return QT_TRANSLATE_NOOP("AppMenu", "打开方式");
    if (id == QLatin1String("convert_image"))     return QT_TRANSLATE_NOOP("AppMenu", "图片转换…");
    if (id == QLatin1String("print"))             return QT_TRANSLATE_NOOP("AppMenu", "打印…");
    if (id == QLatin1String("print_preview"))     return QT_TRANSLATE_NOOP("AppMenu", "打印预览…");
    if (id == QLatin1String("delete_file"))       return QT_TRANSLATE_NOOP("AppMenu", "删除文件");
    if (id == QLatin1String("settings"))          return QT_TRANSLATE_NOOP("AppMenu", "设置…");
    if (id == QLatin1String("about"))             return QT_TRANSLATE_NOOP("AppMenu", "关于 SoleView");
    if (id == QLatin1String("close_window"))      return QT_TRANSLATE_NOOP("AppMenu", "关闭窗口");
    if (id == QLatin1String("quit"))              return QT_TRANSLATE_NOOP("AppMenu", "退出");
    return nullptr;
}

inline QString label(const QString &id)
{
    if (const char *src = labelSource(id)) {
        return QCoreApplication::translate("AppMenu", src);
    }
    return id;
}

// 设置页分组标题（按顶层节点顺序分段；仅设置页用）。
inline QString sectionTitle(const QString &sectionId)
{
    if (sectionId == QLatin1String("open"))   return QCoreApplication::translate("AppMenu", QT_TRANSLATE_NOOP("AppMenu", "打开与定位"));
    if (sectionId == QLatin1String("common")) return QCoreApplication::translate("AppMenu", QT_TRANSLATE_NOOP("AppMenu", "常用动作"));
    if (sectionId == QLatin1String("task"))   return QCoreApplication::translate("AppMenu", QT_TRANSLATE_NOOP("AppMenu", "任务菜单"));
    if (sectionId == QLatin1String("danger")) return QCoreApplication::translate("AppMenu", QT_TRANSLATE_NOOP("AppMenu", "危险操作"));
    if (sectionId == QLatin1String("app"))    return QCoreApplication::translate("AppMenu", QT_TRANSLATE_NOOP("AppMenu", "应用"));
    return sectionId;
}

// 顶层节点的设置页归属（分组行归 task 段）。
inline const char *sectionOf(const Node &n)
{
    const QLatin1String id(n.id);
    if (id == QLatin1String("open_image") ||
        id == QLatin1String("select_image") || id == QLatin1String("locate_file"))
        return "open";
    if (id == QLatin1String("image_info") || id == QLatin1String("copy_clipboard") ||
        id == QLatin1String("copy_exif") || id == QLatin1String("copy_path") ||
        id == QLatin1String("copy_visible") || id == QLatin1String("copy_file") ||
        id == QLatin1String("rename_file") ||
        id == QLatin1String("always_on_top"))
        return "common";
    if (id == QLatin1String("group_browse") || id == QLatin1String("group_image") ||
        id == QLatin1String("group_file"))
        return "task";
    if (id == QLatin1String("delete_file"))
        return "danger";
    return "app";
}

// 显示用快捷键（查看器右键菜单与设置页预览共用同一份；多语言派单 2026-11-15）。
// 只读、只作显示；真实键位与可用性仍由动作本体/键盘自定义决定。
// 一级命令的快捷键沿用既有固定槽位语义（open/folder 走出厂主键）。
inline const char *shortcutSource(const QString &id)
{
    if (id == QLatin1String("open_image"))   return "F2";
    if (id == QLatin1String("select_image")) return "Enter";
    if (id == QLatin1String("locate_file"))  return "Ctrl+Enter";
    if (id == QLatin1String("image_info"))   return "Tab";
    if (id == QLatin1String("copy_clipboard"))return "Ctrl+C";
    if (id == QLatin1String("copy_exif"))    return "Ctrl+Shift+C";
    if (id == QLatin1String("copy_path"))    return "Ctrl+Alt+Shift+C";
    if (id == QLatin1String("rename_file"))  return "F6";
    if (id == QLatin1String("copy_visible")) return "Ctrl+Alt+C";
    if (id == QLatin1String("copy_file"))    return "Alt+C";
    if (id == QLatin1String("always_on_top"))return "Ctrl+A";
    if (id == QLatin1String("nav_next"))     return "→";
    if (id == QLatin1String("nav_prev"))     return "←";
    if (id == QLatin1String("nav_first"))    return "Home";
    if (id == QLatin1String("nav_last"))     return "End";
    if (id == QLatin1String("nav_next10"))   return "Ctrl+PageDown";
    if (id == QLatin1String("nav_prev10"))   return "Ctrl+PageUp";
    if (id == QLatin1String("nav_rand_back"))return "Ctrl+Alt+PageDown";
    if (id == QLatin1String("nav_rand_fwd")) return "Ctrl+Alt+PageUp";
    if (id == QLatin1String("nav_folder_next")) return "]";
    if (id == QLatin1String("nav_folder_prev")) return "[";
    if (id == QLatin1String("zoom_in"))      return "+";
    if (id == QLatin1String("zoom_out"))     return "−";
    if (id == QLatin1String("zoom_lock"))    return "Ctrl+K";
    if (id == QLatin1String("zoom_in1"))     return "Ctrl++";
    if (id == QLatin1String("zoom_out1"))    return "Ctrl+−";
    if (id == QLatin1String("fx_gamma"))     return "Ctrl+G";
    if (id == QLatin1String("fx_flipv"))     return "Ctrl+F";
    if (id == QLatin1String("fx_fliph"))     return "Ctrl+M";
    if (id == QLatin1String("fx_negative"))  return "Ctrl+I";
    if (id == QLatin1String("rot_none"))     return "Alt+Up";
    if (id == QLatin1String("rot_left"))     return "Alt+Left";
    if (id == QLatin1String("rot_right"))    return "Alt+Right";
    if (id == QLatin1String("rot_180"))      return "Alt+Down";
    if (id == QLatin1String("fx_none"))      return "U";
    if (id == QLatin1String("fx_soften"))    return "I";
    if (id == QLatin1String("fx_sharpen"))   return "S";
    if (id == QLatin1String("copy_folder"))  return "Ins";
    if (id == QLatin1String("open_editor"))  return "Ctrl+E";
    if (id == QLatin1String("delete_file"))  return "Delete";
    if (id == QLatin1String("settings"))     return "F5";
    if (id == QLatin1String("about"))        return "F1";
    if (id == QLatin1String("close_window")) return "F4";
    if (id == QLatin1String("quit"))         return "X";
    return nullptr;
}

// 已安装的键位优先，空串表示用户清除了绑定，不再回退出厂提示。
inline QString shortcut(const QString &id, const QHash<QString, QString> &bindings)
{
    const auto it = bindings.constFind(id);
    if (it != bindings.cend())
        return it.value();
    if (const char *src = shortcutSource(id)) {
        return QCoreApplication::translate("AppMenu", src);
    }
    return {};
}

// ---------------------------------------------------------------------------
// 顶部快捷区目录（#88 升级版 2026-12-07）
// ---------------------------------------------------------------------------
// 右键菜单最上面一行是「最多 kMaxQuickActions 格」的图标按钮；格里的顺序与
// 内容由键 config/appmenu/quick_actions（逗号分隔 id）保存，缺键 = 出厂五项，
// 显式空串 = 用户清空（整行与下方分隔线一起消失）。
//
// 候选池只收「单命令」（Single / Fixed / Leaf，且必须是真正执行命令的行）：
// Section / Group / Parent 一律不进（一格放不下子菜单），纯执行参数行
// （copy_folder、open_editor 这类挂在「复制更多 / 打开方式」下的 Entry）也不进，
// 因为它们会随父入口显隐，没有稳定的正文回退位。
// 每个入池 id 都必须在正文里有自己的位置，从快捷区移出后自动回退正文原位：
//   · 顶层单命令：打开 / 复制 / 重命名 / 删除 / 设置 / 置顶 / 信息 / 定位 …
//   · 二级单命令：旋转 / 原大 / 适合 / 打印 / 壁纸 / 复制路径 / 复制图像文件
// rename_file 原先只为快捷区存在，本次一并登记进 kNodes（正文在「常用动作」），
// 于是它的「移出快捷区」也有正文原位可回退。
// 图标名与 kNodes 同一套 MenuIcons；短标签取 2–3 字，保证 5 格不撑宽菜单
// （长语种由 CtxMenu 自动降字号，不会撞格）。
// 「收藏 / 另存为 / 全屏」等目前不是应用内右键菜单命令（只在顶栏与快捷键），
// 不在 kNodes 里，故不进候选池：宁可少一项，也不放一个正文无回退位的格子。
constexpr int kMaxQuickActions = 5;
// #110：原型「顶栏 5 格 / 6 格」分段控制器 —— 出厂 5 格，允许用户切到 6 格。
// 超过 6 格会让右键菜单首行在小窗里放不下，这里就是硬上限。
constexpr int kMaxQuickActionsCeiling = 6;

struct QuickItem {
    const char *id;     // 与 MenuCatalog::Node::id 同一套命名
    const char *icon;   // MenuIcons id
    const char *label;  // 快捷格短标签（QT_TRANSLATE_NOOP，简体中文为原文）
};

inline const QuickItem kQuickCandidates[] = {
    // —— 高频的打开 / 复制 / 改名 / 删除 / 设置（出厂五项）——
    {"open_image",     "image",        QT_TRANSLATE_NOOP("AppMenu", "打开")},
    {"copy_clipboard", "copy",         QT_TRANSLATE_NOOP("AppMenu", "复制")},
    {"rename_file",    "pencil",       QT_TRANSLATE_NOOP("AppMenu", "重命名")},
    {"delete_file",    "trash",        QT_TRANSLATE_NOOP("AppMenu", "删除")},
    {"settings",       "sliders",      QT_TRANSLATE_NOOP("AppMenu", "设置")},
    // —— 同样高频的单命令（正文里各有位置）——
    {"always_on_top",  "pin",          QT_TRANSLATE_NOOP("AppMenu", "置顶")},
    {"image_info",     "info",         QT_TRANSLATE_NOOP("AppMenu", "信息")},
    {"locate_file",    "folder-target",QT_TRANSLATE_NOOP("AppMenu", "定位")},
    {"copy_path",      "folder-target",QT_TRANSLATE_NOOP("AppMenu", "路径")},
    {"copy_file",      "copy-more",    QT_TRANSLATE_NOOP("AppMenu", "复制文件")},
    {"rot_left",       "rotate",       QT_TRANSLATE_NOOP("AppMenu", "左转")},
    {"rot_right",      "rotate-cw",    QT_TRANSLATE_NOOP("AppMenu", "右转")},
    {"view_actual",    "frame",        QT_TRANSLATE_NOOP("AppMenu", "原大")},
    {"view_fit",       "fit-window",   QT_TRANSLATE_NOOP("AppMenu", "适合")},
    {"print",          "printer",      QT_TRANSLATE_NOOP("AppMenu", "打印")},
    {"wallpaper",      "monitor",      QT_TRANSLATE_NOOP("AppMenu", "壁纸")},
};

// 出厂五项：打开 / 复制 / 重命名 / 删除 / 设置。每次返回新副本，调用方可随意改。
inline QStringList defaultQuickActions()
{
    return QStringList{ QStringLiteral("open_image"), QStringLiteral("copy_clipboard"),
                        QStringLiteral("rename_file"), QStringLiteral("delete_file"),
                        QStringLiteral("settings") };
}

inline QVector<QuickItem> quickCandidates()
{
    QVector<QuickItem> out;
    out.reserve(int(sizeof(kQuickCandidates) / sizeof(kQuickCandidates[0])));
    for (const QuickItem &q : kQuickCandidates) {
        out.append(q);
    }
    return out;
}

inline const QuickItem *findQuickItem(const QString &id)
{
    for (const QuickItem &q : kQuickCandidates) {
        if (QLatin1String(q.id) == id) {
            return &q;
        }
    }
    return nullptr;
}

inline bool isQuickCandidate(const QString &id)
{
    return findQuickItem(id) != nullptr;
}

// 快捷格短标签（界面语言跟随 translate；无译文时用中文原文）。
inline QString quickLabel(const QString &id)
{
    if (const QuickItem *q = findQuickItem(id)) {
        return QCoreApplication::translate("AppMenu", q->label);
    }
    return label(id);
}

// 归一化：去空白、去空项、去重（保留首次出现）、丢掉不在候选池里的 id、
// 按原顺序截断到 max 格（默认出厂 5，可到 6）。非法 id 一律丢弃，避免拼错的键
// 把菜单塞进一个没有图标/没有正文回退位的空壳按钮。
inline QStringList normalizeQuickActions(const QStringList &raw, int max = kMaxQuickActions)
{
    const int limit = qBound(1, max, kMaxQuickActionsCeiling);
    QStringList out;
    out.reserve(qMin<int>(raw.size(), limit));
    for (const QString &value : raw) {
        const QString id = value.trimmed();
        if (id.isEmpty() || !isQuickCandidate(id) || out.contains(id)) {
            continue;
        }
        out.append(id);
        if (out.size() >= limit) {
            break;
        }
    }
    return out;
}

// 正文去重：某 id 已经进了顶部快捷区就不再在正文重复出现（移出后自动回退）。
// MainWindow::buildContextMenu 的每一处正文判定都走这一条，保证快捷区与正文
// 永远只有一个入口。
inline bool bodyHiddenByQuick(const QStringList &quickIds, const QString &id)
{
    return quickIds.contains(id);
}

// ---------------------------------------------------------------------------
// #110 自由布局（顺序 + 父级覆盖）
// ---------------------------------------------------------------------------
// 设置页「查看器右键菜单」允许在「一级主菜单 ↔ 现有二级分组」之间拖动排序与
// 升降级（最多两级；不新建空分组、不自定义分隔线）。持久化拆成两枚键：
//   config/appmenu/layout_order   竖线分隔的节点 id 序列（决定同级先后）
//   config/appmenu/layout_parent  竖线分隔的 id=目标容器（目标为 main 或现有
//                                 Group/Parent 节点 id；未写 = 沿用出厂父级）
// 旧的 promoted_actions 继续读写，作为已发布版本 / MainWindow 的兼容面：
// 解析时把 promoted 项补成 parent=main，写盘时把可提升且当前在 main 的项同步
// 回 promoted_actions。
struct Layout {
    QStringList order;                 // 节点 id 的全序（含结构节点，保持出厂顺序兜底）
    QHash<QString, QString> parents;   // 仅记录显式覆盖（非出厂父级）
};

inline bool isStructuralNode(const Node &n)
{
    return n.kind == Section || n.kind == Group;
}

// 可被拖动改父级的节点：单命令 / 固定项 / 末级子命令。
// Group / Section 是收纳结构，Parent 是一级子菜单入口，关键入口 settings 固定主菜单。
inline bool canReparentNode(const QString &id)
{
    const Node *n = find(id);
    if (!n || n->kind == Section || n->kind == Group || n->kind == Parent)
        return false;
    if (isCriticalEntry(id))
        return false;
    return true;
}

inline bool canMoveToContainer(const QString &id, const QString &target)
{
    if (!canReparentNode(id))
        return false;
    if (target == QLatin1String("main"))
        return true;
    if (target.isEmpty() || target == id)
        return false;
    const Node *t = find(target);
    if (!t || (t->kind != Group && t->kind != Parent))
        return false;
    for (QString p = QLatin1String(t->parent); !p.isEmpty(); p = parentOf(p)) {
        if (p == id)
            return false;
    }
    return true;
}

inline QString effectiveParent(const Node &n, const Layout &layout)
{
    if (isStructuralNode(n) || isCriticalEntry(QLatin1String(n.id)))
        return QLatin1String(n.parent);
    const QString id = QLatin1String(n.id);
    const QString override = layout.parents.value(id);
    return override.isEmpty() ? QLatin1String(n.parent) : override;
}

inline bool isMainEntryNode(const Node &n, const Layout &layout)
{
    if (n.kind == Section || n.kind == Group || n.kind == Parent)
        return false;
    const QString ep = effectiveParent(n, layout);
    if (ep == QLatin1String("main"))
        return true;
    const Node *p = find(ep);
    return p && p->kind == Section;
}

inline bool isPromotedToMain(const QString &id, const Layout &layout)
{
    const Node *n = find(id);
    if (!n || isStructuralNode(*n) || isCriticalEntry(id))
        return false;
    if (effectiveParent(*n, layout) != QLatin1String("main"))
        return false;
    const Node *factoryParent = find(QLatin1String(n->parent));
    return factoryParent && factoryParent->kind != Section;
}

// 对已归一化的全序只遍历一次。构建正文、预览及设置大纲时共享同一种子项索引。
class ChildIndex {
public:
    explicit ChildIndex(const Layout &layout)
    {
        for (const QString &id : layout.order) {
            const auto *node = find(id);
            if (!node)
                continue;
            const QString parent = effectiveParent(*node, layout);
            m_rows[parent].append(node);
            if (parent != QLatin1String("main") && isMainEntryNode(*node, layout))
                m_rows[QStringLiteral("main")].append(node);
        }
    }

    QVector<const Node *> children(const QString &parent) const { return m_rows.value(parent); }

private:
    QHash<QString, QVector<const Node *>> m_rows;
};

// 按布局返回某个容器的直接子项（已按 layout.order 排序）：
//   parent == ""      → 顶层 Section
//   parent == "main"  → 一级主菜单单命令（含已提升的 Leaf / Fixed）
//   parent == 节点 id → 该节点下的子项（Group 的子项 / Parent 的子项）
inline QVector<const Node *> sortedChildren(const QString &parent, const Layout &layout)
{
    return ChildIndex(layout).children(parent);
}

// 某行所属的拖放容器：main / Group id / Parent id。
// Group / Section 行本身不是可拖动项；它们作为卡片标题时按「拖入该组」处理。
inline QString rowContainerId(const QString &id, const Layout &layout)
{
    const Node *n = find(id);
    if (!n)
        return QStringLiteral("main");
    if (isMainEntryNode(*n, layout))
        return QStringLiteral("main");
    if (n->kind == Group || n->kind == Section) {
        const QString ep = effectiveParent(*n, layout);
        return ep.isEmpty() ? QStringLiteral("main") : ep;
    }
    const QString ep = effectiveParent(*n, layout);
    if (ep.isEmpty() || ep == QLatin1String("main"))
        return QStringLiteral("main");
    const Node *p = find(ep);
    if (!p || p->kind == Section)
        return QStringLiteral("main");
    return ep;
}

inline Layout normalizeLayout(const QStringList &rawOrder,
                              const QHash<QString, QString> &rawParents)
{
    Layout out;
    for (const Node &n : kNodes) {
        const QString id = QLatin1String(n.id);
        if (isStructuralNode(n) || isCriticalEntry(id))
            continue;
        const QString want = rawParents.value(id).trimmed();
        if (want.isEmpty())
            continue;
        if (want == QLatin1String(n.parent))
            continue;   // 与出厂一致：不记冗余覆盖
        if (canMoveToContainer(id, want))
            out.parents.insert(id, want);
    }
    QSet<QString> seen;
    for (const QString &raw : rawOrder) {
        const QString id = raw.trimmed();
        if (id.isEmpty() || seen.contains(id) || !find(id))
            continue;
        seen.insert(id);
        out.order.append(id);
    }
    for (const Node &n : kNodes) {
        const QString id = QLatin1String(n.id);
        if (!seen.contains(id)) {
            seen.insert(id);
            out.order.append(id);
        }
    }
    return out;
}

inline Layout parseLayout(const QString &orderText, const QString &parentText,
                          const QStringList &promotedIds = {})
{
    QStringList rawOrder;
    QString orderNorm = orderText;
    orderNorm.replace(QLatin1Char(','), QLatin1Char('|'));
    for (const QString &part : orderNorm.split(QLatin1Char('|'), Qt::SkipEmptyParts))
        rawOrder.append(part.trimmed());
    QHash<QString, QString> parents;
    QString parentNorm = parentText;
    parentNorm.replace(QLatin1Char(';'), QLatin1Char('|'));
    for (const QString &part : parentNorm.split(QLatin1Char('|'), Qt::SkipEmptyParts)) {
        const int eq = part.indexOf(QLatin1Char('='));
        if (eq <= 0)
            continue;
        const QString id = part.left(eq).trimmed();
        const QString target = part.mid(eq + 1).trimmed();
        if (!id.isEmpty() && !target.isEmpty())
            parents.insert(id, target);
    }
    for (const QString &id : promotedIds) {
        if (!parents.contains(id) && canMoveToContainer(id, QStringLiteral("main")))
            parents.insert(id, QStringLiteral("main"));
    }
    return normalizeLayout(rawOrder, parents);
}

// 仅新配置和显式恢复默认使用。沿用拖排的 order/parents，旧配置仍按 kNodes 解读。
// band 区分同级相邻命令的逻辑分段，过滤隐藏命令后再决定是否画线。
struct DefaultItem {
    const char *id;
    const char *parent = nullptr;
    const char *band = nullptr;
};

inline constexpr DefaultItem kDefaultItems[] = {
    {"open_image", nullptr, "info"}, {"locate_file", nullptr, "info"},
    {"image_info", nullptr, "info"}, {"view_live_play", nullptr, "info"},
    {"view_live_export", nullptr, "info"}, {"view_gif_play", nullptr, "info"},
    {"copy_clipboard", nullptr, "copy"}, {"copy_file", nullptr, "copy"},
    {"parent_copymore", nullptr, "copy"},
    {"copy_path", "parent_copymore", "data"}, {"copy_visible", "parent_copymore", "data"},
    {"copy_exif", "parent_copymore", "data"}, {"copy_folder", nullptr, "folder"},
    {"rename_file", nullptr, "output"}, {"save_as", "main", "output"},
    {"convert_image", "main", "output"}, {"parent_image_actions", nullptr, "output"},
    {"rot_left", "parent_image_actions", "rotate"}, {"rot_right", "parent_image_actions", "rotate"},
    {"open_editor", "parent_image_actions", "external"}, {"wallpaper", "parent_image_actions", "external"},
    {"parent_print", nullptr, "output"},
    {"print", "parent_print"}, {"print_preview", "parent_print"},

    {"group_browse"}, {"group_image"}, {"group_file"},
    {"parent_browse_sort", nullptr, "browse"},
    {"select_image", "parent_browse_sort", "jump"},
    {"view_two_l2r", "parent_browse_sort", "view"}, {"view_two_r2l", "parent_browse_sort", "view"},
    {"view_pano", "parent_browse_sort", "view"},
    {"sort_name", "parent_browse_sort", "sort"}, {"sort_time", "parent_browse_sort", "sort"},
    {"sort_size", "parent_browse_sort", "sort"}, {"sort_type", "parent_browse_sort", "sort"},
    {"sort_desc", "parent_browse_sort", "direction"},
    {"parent_zoom", nullptr, "browse"},
    {"view_fit", "parent_zoom", "fit"}, {"view_fitwidth", "parent_zoom", "fit"},
    {"view_actual", "parent_zoom", "fit"},
    {"zoom_in", nullptr, "step"}, {"zoom_out", nullptr, "step"}, {"zoom_100", nullptr, "step"},
    {"zoom_in1", nullptr, "step"}, {"zoom_out1", nullptr, "step"},
    {"zoom_lock", nullptr, "lock"}, {"always_on_top", nullptr, "group_common"},
};

inline Layout defaultBodyLayout()
{
    QStringList order;
    QHash<QString, QString> parents;
    for (const auto &item : kDefaultItems) {
        order.append(QLatin1String(item.id));
        if (item.parent)
            parents.insert(order.last(), QLatin1String(item.parent));
    }
    return normalizeLayout(order, parents);
}

struct BodyDefault {
    const char *id;
    bool visible;
};

inline constexpr BodyDefault kBodyDefaults[] = {
    {"save_as", true}, {"convert_image", true}, {"view_gif_play", true},
    {"parent_browse_sort", true}, {"parent_image_actions", true}, {"parent_print", true},
    {"parent_group", false}, {"about", false}, {"close_window", false}
};

inline QString serializeLayoutOrder(const Layout &layout)
{
    return layout.order.join(QLatin1Char('|'));
}

inline QString serializeLayoutParents(const Layout &layout)
{
    QStringList parts;
    for (const Node &n : kNodes) {
        const QString id = QLatin1String(n.id);
        const QString target = layout.parents.value(id);
        if (!target.isEmpty())
            parts.append(id + QLatin1Char('=') + target);
    }
    return parts.join(QLatin1Char('|'));
}

inline QStringList promotedFromLayout(const Layout &layout)
{
    QStringList out;
    for (const Node &n : kNodes) {
        const QString id = QLatin1String(n.id);
        if (isPromotedToMain(id, layout) && canPromote(id))
            out.append(id);
    }
    return out;
}

} // namespace AppMenu
