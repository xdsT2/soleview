// #88 升级版：右键菜单顶部快捷区（最多 5 项，默认 打开/复制/重命名/删除/设置）。
//
// 纯函数 + 配置层单测（不构造主窗口、不碰真实 %LOCALAPPDATA%）：配置文件一律写进
// QTemporaryDir，用完即删，退出后不留临时目录。
//   1) 出厂五项 / 上限常量 / 候选池成员（都在 MenuCatalog 单一真源里）；
//   2) 归一化：去空白、去重、过滤非法 id、截断到 5 项、保持原顺序；
//   3) 配置：缺键 = 出厂五项；显式空串 = 空列表；顺序往返；写盘前归一化；
//      历史坏值（重复 / 非法 / 超长 / QStringList 写法）都被接住；
//   4) 「恢复默认菜单」同时复位可见性与快捷区；
//   5) 正文去重规则与 settings 必可达（快捷区 / 正文原位必居其一）。
#include "Config.h"
#include "MenuCatalog.h"
#include "MenuHints.h"
#include "MenuOutlineDrop.h"
#include "MenuPresentation.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>
#include <QSet>
#include <QStringList>
#include <QTemporaryDir>

#include <cstdio>

namespace {

int g_failures = 0;

void check(bool ok, const char *what)
{
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    } else {
        std::printf("OK: %s\n", what);
    }
}

QString dump(const QStringList &ids)
{
    return ids.isEmpty() ? QStringLiteral("<empty>") : ids.join(QLatin1Char('/'));
}

QStringList list(std::initializer_list<const char *> items)
{
    QStringList out;
    for (const char *item : items) {
        out.append(QString::fromLatin1(item));
    }
    return out;
}

// 单命令判定：容器（Section / Group / Parent）一格放不下，永远不进快捷区。
bool singleCommand(AppMenu::Kind kind)
{
    return kind == AppMenu::Single || kind == AppMenu::Fixed || kind == AppMenu::Leaf;
}

void checkMenuHints()
{
    QSet<QString> seen;
    bool unique = true, complete = true;
    for (const auto &entry : MenuHints::kEntries) {
        const QString id = QString::fromLatin1(entry.id);
        unique &= !id.isEmpty() && !seen.contains(id);
        seen.insert(id);
    }
    for (const auto &node : AppMenu::kNodes) {
        const QString id = QString::fromLatin1(node.id);
        if (AppMenu::isStructuralNode(node) && id != QLatin1String("group_file"))
            continue;
        if (MenuHints::forCommand(id).trimmed().isEmpty()) {
            std::fprintf(stderr, "Missing command hint: %s\n", node.id);
            complete = false;
        }
    }
    check(unique && MenuHints::forCommand("unknown_action").isEmpty(),
          "菜单提示按稳定 ID 唯一索引，未知动作不显示其它项的提示");
    check(complete, "所有可显示的右键命令和子菜单均有说明");
    QSet<QString> copies;
    for (const char *id : {"copy_clipboard", "copy_file", "copy_visible", "copy_path", "copy_exif"})
        copies.insert(MenuHints::forCommand(QString::fromLatin1(id)));
    check(copies.size() == 5, "整图、文件、画面、路径、EXIF 分别说明复制结果");
}

// 走查看器与设置预览共同使用的过滤器，检查实际显示的命令和子菜单。
QStringList visibleCommands(const Config &cfg, const QString &parent = {}, AppMenu::Context context = {})
{
    const auto layout = cfg.appMenuLayout();
    context.offerBorderless = true;
    const auto quick = AppMenu::visibleQuickIds(cfg, layout);
    QStringList result;
    const auto rows = AppMenu::bodyEntries(cfg, layout, quick, context);
    for (const auto &row : rows) {
        const QString id = QLatin1String(row.node ? row.node->id : "__borderless__");
        if (parent.isEmpty())
            result.append(id);
        else if (id == parent) {
            for (const auto &child : row.children)
                result.append(QLatin1String(child.node->id));
        }
    }
    return result;
}

void checkDefaultBody()
{
    QTemporaryDir tmp;
    if (!tmp.isValid()) {
        check(false, "菜单配置隔离目录");
        return;
    }
    const auto modern = list({"locate_file", "image_info", "copy_file", "parent_copymore",
                              "save_as", "convert_image", "parent_image_actions", "parent_print",
                              "parent_browse_sort", "parent_zoom", "__borderless__", "always_on_top", "quit"});
    const auto previous = list({"locate_file", "select_image", "image_info", "copy_file", "copy_path",
                              "convert_image", "print", "group_file", "parent_view", "parent_zoom",
                              "parent_sort", "__borderless__", "always_on_top", "quit"});
    const auto original = list({"select_image", "locate_file", "image_info", "copy_exif", "copy_path",
                                "copy_visible", "copy_file", "__borderless__", "always_on_top",
                                "parent_sort", "parent_view", "parent_zoom", "parent_group",
                                "view_pano", "group_file", "about", "close_window", "quit"});
    const QHash<QString, QString> bindings{{"quit", "Ctrl+Q"}, {"copy_path", {}}};
    check(AppMenu::shortcut("quit", bindings) == "Ctrl+Q"
              && AppMenu::shortcut("copy_path", bindings).isEmpty()
              && AppMenu::shortcut("quit", {}) == "X",
          "预览与实际菜单共用键位，改绑和停用优先于出厂提示");
    const QString freshPath = tmp.filePath("fresh.ini");
    {
        Config fresh(freshPath);
        check(visibleCommands(fresh) == modern, "新配置正文顺序与可见性");
        check(visibleCommands(fresh, "parent_copymore")
                  == list({"copy_path", "copy_visible", "copy_exif", "copy_folder"}),
              "复制更多保留四个入口");
        check(visibleCommands(fresh, "parent_image_actions")
                  == list({"rot_left", "rot_right", "open_editor", "wallpaper"}),
              "图片操作含旋转、编辑器和桌面壁纸");
        check(visibleCommands(fresh, "parent_print") == list({"print", "print_preview"}),
              "打印与预览只出现在二级");
        check(visibleCommands(fresh, "parent_browse_sort")
                  == list({"select_image", "view_two_l2r", "view_two_r2l", "view_pano", "sort_name",
                           "sort_time", "sort_size", "sort_type", "sort_desc"}),
              "浏览与排序保留按序号跳转、双页、全景及排序");
        check(visibleCommands(fresh, "parent_zoom")
                  == list({"view_fit", "view_fitwidth", "view_actual", "zoom_in", "zoom_out", "zoom_100",
                           "zoom_in1", "zoom_out1", "zoom_lock"}),
              "缩放工具保留原大、适合、步进和缩放锁定");
        AppMenu::Context live, gif, pano;
        live.livePhoto = gif.animatedGif = pano.panorama = true;
        check(visibleCommands(fresh, {}, live).mid(2, 2) == list({"view_live_play", "view_live_export"})
              && visibleCommands(fresh, {}, live).size() == modern.size() + 2,
              "实况图片额外显示播放及导出");
        check(visibleCommands(fresh, {}, gif).at(2) == "view_gif_play"
              && visibleCommands(fresh, {}, gif).size() == modern.size() + 1,
              "动图只额外显示 GIF 播放");
        check(visibleCommands(fresh, {}, pano).indexOf("view_pano") == 2
              && !visibleCommands(fresh, "parent_browse_sort", pano).contains("view_pano"),
              "全景入口按需提升且不重复");
        auto reordered = fresh.appMenuLayout();
        reordered.order.move(reordered.order.indexOf("view_live_play"), reordered.order.size() - 1);
        fresh.setAppMenuLayout(reordered);
        check(visibleCommands(fresh, {}, pano).indexOf("view_pano") == 2,
              "移动实况入口不会把全景命令拖出信息区");
        fresh.setAppMenuLayout(AppMenu::defaultBodyLayout());
        fresh.settings().setValue("config/appmenu/parent_browse_sort", false);
        check(!visibleCommands(fresh, {}, pano).contains("view_pano"),
              "全景入口尊重用户关闭的父分组");
        fresh.settings().setValue("config/appmenu/parent_browse_sort", true);
        const auto layout = fresh.appMenuLayout();
        const auto entries = AppMenu::bodyEntries(fresh, layout, fresh.appMenuQuickActions(), {});
        QStringList dividers;
        for (const auto &row : entries) {
            for (const auto &child : row.children) {
                if (child.separatorBefore)
                    dividers << QLatin1String(child.node->id);
            }
        }
        check(dividers == list({"copy_folder", "open_editor", "view_two_l2r", "sort_name",
                               "sort_desc", "zoom_in", "zoom_lock"}), "二级按操作分段");
        check(!AppMenu::isQuickCandidate("convert_image"), "转换不扩充顶栏候选");
    }
    Config restart(freshPath);
    check(visibleCommands(restart) == modern && restart.appMenuQuickActions() == AppMenu::defaultQuickActions(),
          "新配置重开仍保留新版正文和原五格");
    restart.setAppMenuQuickActions({"print", "settings"});
    check(visibleCommands(restart, "parent_print") == list({"print_preview"})
          && visibleCommands(restart).contains("open_image"),
          "替换顶栏后正文排除打印并回填打开");

    // 前一版已经写出 order 和 parent。它与从未配置菜单的老版本是两条升级路径。
    const QString priorPath = tmp.filePath("previous.ini");
    {
        QSettings s(priorPath, QSettings::IniFormat);
        s.beginGroup("config/appmenu");
        s.setValue("layout_order", "open_image|locate_file|select_image|image_info|copy_clipboard|"
                   "copy_file|copy_path|rename_file|convert_image|print|group_browse|group_image|"
                   "group_file|copy_visible|copy_exif|parent_copymore|parent_openwith|wallpaper|"
                   "print_preview|parent_nav|parent_view|parent_zoom|parent_sort|parent_group|"
                   "view_live_play|view_live_export|always_on_top");
        s.setValue("layout_parent", "convert_image=main|print=main|copy_visible=group_file|"
                   "copy_exif=group_file|view_pano=parent_view");
        s.setValue("convert_image", true);
        for (const auto *id : {"parent_group", "about", "close_window"})
            s.setValue(QLatin1String(id), false);
    }
    Config prior(priorPath);
    check(!prior.appMenuGrouped() && visibleCommands(prior) == previous
          && visibleCommands(prior, "group_file") == list({"copy_visible", "copy_exif", "copy_folder",
                                                          "open_editor", "wallpaper", "print_preview"})
          && visibleCommands(prior, "parent_view").contains("view_pano")
          && !prior.settings().contains("config/appmenu/grouped_submenus"),
          "已保存的上一版 5+14 保留正文、二级与配置，不按命令猜测升级");
    const QString oldPath = tmp.filePath("existing.ini");
    {
        QSettings old(oldPath, QSettings::IniFormat);
        old.setValue("config/theme", "light");  // 用过软件，但从来没改过菜单
    }
    {
        Config old(oldPath);
        check(visibleCommands(old) == original && old.appMenuLayout().parents.isEmpty()
              && !old.settings().contains("config/appmenu/layout_order"),
              "原有无菜单键配置仍显示原正文且不写布局");
        check(visibleCommands(old, "group_file") ==
                  list({"wallpaper", "copy_folder", "open_editor", "print", "print_preview"}),
              "原有文件操作不增加转换也不移动打印");
        auto &s = old.settings();
        s.setValue("config/appmenu/quick_max", 6);
        s.setValue("config/appmenu/quick_actions", "settings,print,locate_file,open_image,copy_file,copy_path");
        s.setValue("config/appmenu/layout_order", "quit|copy_visible|image_info");
        s.setValue("config/appmenu/layout_parent", "image_info=group_file");
        s.setValue("config/appmenu/copy_exif", false);
    }
    Config custom(oldPath);
    check(custom.appMenuQuickMax() == 6 && custom.appMenuQuickActions() ==
              list({"settings", "print", "locate_file", "open_image", "copy_file", "copy_path"}),
          "旧配置六格及自定义顺序保留");
    check(visibleCommands(custom).first() == "quit" && !visibleCommands(custom).contains("copy_exif")
          && visibleCommands(custom, "group_file").first() == "image_info"
          && !visibleCommands(custom, "group_file").contains("convert_image")
          && custom.settings().value("config/appmenu/layout_order").toString() == "quit|copy_visible|image_info",
          "旧配置自定义父级、排序、开关保留且不偷偷追加可见项");
    check(custom.resetAppMenuVisibility() && visibleCommands(custom) == modern
          && custom.appMenuQuickActions() == AppMenu::defaultQuickActions()
          && custom.appMenuQuickMax() == 5 && custom.settings().value("config/theme") == "light",
          "菜单重置只恢复默认菜单");
    custom.settings().setValue("config/appmenu/convert_image", false);
    custom.settings().setValue("config/win_width", 1037);
    custom.resetUserPreferences();
    custom.settings().sync();
    Config reset(oldPath);
    check(visibleCommands(reset) == modern && !reset.settings().contains("config/theme")
          && reset.settings().value("config/win_width").toInt() == 1037,
          "全部恢复默认包含菜单，保留窗口几何");
}

void checkOutlineDrops()
{
    using namespace AppMenu;
    const Layout initial = parseLayout({}, {});
    const auto children = [](const Layout &layout, const QString &container) {
        QStringList ids;
        for (const Node *node : sortedChildren(container, layout))
            ids.append(QLatin1String(node->id));
        return ids;
    };

    const auto appended = outlineDrop(initial, "locate_file", {}, false);
    check(appended && children(*appended, "main").endsWith("locate_file")
              && !outlineDrop(*appended, "locate_file", {}, true),
          "一级项拖到主标题追加至末尾，再拖一次无变化");
    const auto promoted = outlineDrop(initial, "sort_name", "quit", false);
    const auto mainRows = promoted ? children(*promoted, "main") : QStringList{};
    check(promoted && isPromotedToMain("sort_name", *promoted)
              && mainRows.mid(mainRows.size() - 2) == list({"sort_name", "quit"})
              && !children(*promoted, "parent_sort").contains("sort_name"),
          "末级排序命令拖到退出前，离开原子菜单并提升至指定位置");
    const auto reordered = outlineDrop(initial, "parent_sort", "parent_view", true);
    check(reordered && children(*reordered, "group_browse").mid(1, 2)
                           == list({"parent_view", "parent_sort"}),
          "同组子菜单可拖到另一行之后");
    check(!outlineDrop(initial, "parent_sort", "group_file", true)
              && !outlineDrop(initial, "settings", "group_browse", true)
              && !outlineDrop(initial, "group_file", {}, true),
          "拒绝子菜单跨组、设置降级和分组本身拖动");
    check(!outlineDrop(initial, "quit", "stale_target", false)
              && !outlineDrop(initial, "print", "print", true)
              && !outlineDrop(initial, "print", "print_preview", false),
          "过期目标、原行和同组原位置均不产生新布局");
    const auto unpin = outlineDrop(initial, "open_image", "open_image", true, true);
    check(unpin && unpin->order == initial.order && unpin->parents == initial.parents,
          "快捷项回到原位只摘掉快捷格，不重排正文");
    Context live;
    live.livePhoto = true;
    check(!availableInBody("view_live_play", true, {})
              && !availableInBody("view_live_export", true, {})
              && availableInBody("view_live_play", true, live)
              && !availableInBody("copy_clipboard", false, live)
              && availableInBody("copy_path", false, {}),
          "预览与查看器按实况状态、复制开关过滤命令");
    check(insertBorderlessBefore("always_on_top", true)
              && !insertBorderlessBefore("always_on_top", false)
              && !insertBorderlessBefore("quit", true),
          "无边框只在可用时随置顶项插入");

    const Node *file = find("group_file");
    const Node *quit = find("quit");
    check(file && isTopLevelEntry(*file, initial) && topLevelSection(*file, initial) == "group_task",
          "文件操作保留顶层子菜单，归属任务区");
    check(quit && isTopLevelEntry(*quit, initial) && topLevelSection(*quit, initial) == "group_app",
          "退出默认位于应用区顶层");
    const auto moved = outlineDrop(initial, "quit", "group_file", false);
    check(moved && children(*moved, "group_file").endsWith("quit")
              && quit && !isTopLevelEntry(*quit, *moved) && topLevelSection(*quit, *moved) == "group_task",
          "退出拖入文件操作标题追加至组末，从顶层移除并改属任务区");
}

} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    checkOutlineDrops();
    checkDefaultBody();
    checkMenuHints();

    // ------------------------------------------------------------------
    // 1. 出厂五项与上限
    // ------------------------------------------------------------------
    check(AppMenu::kMaxQuickActions == 5, "上限常量为 5");
    const QStringList def = AppMenu::defaultQuickActions();
    check(def.size() == 5, "出厂五项：数量 5");
    check(def == list({"open_image", "copy_clipboard", "rename_file", "delete_file", "settings"}),
          "出厂五项：打开 / 复制 / 重命名 / 删除 / 设置");
    check(AppMenu::normalizeQuickActions(def) == def, "出厂五项本身已是归一化结果");
    for (const QString &id : def) {
        check(AppMenu::isQuickCandidate(id), qPrintable(QStringLiteral("出厂项在候选池：%1").arg(id)));
    }

    // ------------------------------------------------------------------
    // 2. 候选池：只收单命令，每项都有正文节点（可从正文回退 / 从正文隐藏）
    // ------------------------------------------------------------------
    QVector<AppMenu::QuickItem> pool = AppMenu::quickCandidates();
    check(pool.size() == 16, "原有 16 个顶栏候选保持不变");
    for (const AppMenu::QuickItem &item : pool) {
        const QString id = QLatin1String(item.id);
        const AppMenu::Node *node = AppMenu::find(id);
        check(node != nullptr, qPrintable(QStringLiteral("候选有正文节点：%1").arg(id)));
        if (!node) {
            continue;
        }
        check(singleCommand(node->kind),
              qPrintable(QStringLiteral("候选不是容器（Group/Parent/Section）：%1").arg(id)));
        check(!AppMenu::quickLabel(id).isEmpty(),
              qPrintable(QStringLiteral("候选有短标签：%1").arg(id)));
        check(QLatin1String(item.icon) != QLatin1String(""),
              qPrintable(QStringLiteral("候选有图标名：%1").arg(id)));
        // 短标签不撑宽快捷格：2–4 个字符（「复制文件」是最长的一个例外）。
        check(AppMenu::quickLabel(id).size() >= 2 && AppMenu::quickLabel(id).size() <= 4,
              qPrintable(QStringLiteral("候选短标签 2–4 字：%1").arg(id)));
    }
    for (const char *id : {"always_on_top", "image_info", "locate_file", "copy_path",
                           "copy_file", "rot_left", "rot_right", "print",
                           "view_fit", "view_actual", "wallpaper"}) {
        check(AppMenu::isQuickCandidate(QLatin1String(id)),
              qPrintable(QStringLiteral("候选池覆盖：%1").arg(QLatin1String(id))));
    }
    for (const char *id : {"parent_rotate", "group_common", "group_task", "rot_none",
                           "copy_exif", "nonsense"}) {
        check(!AppMenu::isQuickCandidate(QLatin1String(id)),
              qPrintable(QStringLiteral("容器 / 未知 id 不进候选池：%1").arg(QLatin1String(id))));
    }

    // ------------------------------------------------------------------
    // 3. 归一化：去空白 / 去重（保留首次）/ 过滤非法 / 截断 5 / 保序
    // ------------------------------------------------------------------
    {
        const QStringList raw = {"copy_clipboard", " open_image ", "copy_clipboard",
                                 "nonsense", "parent_rotate", "delete_file"};
        const QStringList want = list({"copy_clipboard", "open_image", "delete_file"});
        const QStringList got = AppMenu::normalizeQuickActions(raw);
        check(got == want, qPrintable(QStringLiteral("归一化结果 %1").arg(dump(got))));
    }
    {
        const QStringList raw = {"open_image", "copy_clipboard", "rename_file",
                                 "delete_file", "settings", "always_on_top", "image_info"};
        const QStringList got = AppMenu::normalizeQuickActions(raw);
        check(got.size() == 5, "超长列表截断到 5 项");
        check(got == list({"open_image", "copy_clipboard", "rename_file",
                           "delete_file", "settings"}), "截断保留前 5 项，顺序不变");
    }
    check(AppMenu::normalizeQuickActions({}).isEmpty(), "空输入 → 空列表");
    check(AppMenu::normalizeQuickActions({"", "  ", ","}).isEmpty(),
          "只有空白 / 空项 → 空列表");

    // ------------------------------------------------------------------
    // 4. 配置层（临时 ini，不碰真实 AppData）
    // ------------------------------------------------------------------
    QTemporaryDir tmp;
    check(tmp.isValid(), "临时目录可用");
    if (!tmp.isValid()) {
        return 1;
    }
    const QString ini = tmp.filePath(QStringLiteral("config.ini"));
    const QString key = QStringLiteral("config/appmenu/quick_actions");

    {
        Config cfg(ini);
        check(cfg.appMenuQuickActions() == def, "缺键 → 出厂五项");
        check(!cfg.settings().contains(key), "缺键时不会顺手写盘");

        // 顺序往返
        const QStringList custom = list({"settings", "open_image", "print"});
        check(cfg.setAppMenuQuickActions(custom), "自定义顺序写盘成功");
        check(cfg.appMenuQuickActions() == custom, "顺序往返一致（设置 / 打开 / 打印）");

        // 写盘前归一化
        check(cfg.setAppMenuQuickActions({"delete_file", "delete_file", "nonsense",
                                          "copy_clipboard"}),
              "带重复与非法 id 的写盘成功");
        check(cfg.appMenuQuickActions() == list({"delete_file", "copy_clipboard"}),
              "写盘时已归一化（去重 + 过滤非法）");
        check(cfg.settings().value(key).toString() == QStringLiteral("delete_file,copy_clipboard"),
              "落盘为逗号分隔 id 列表");

        // 超过 5 项
        const QStringList many = {"open_image", "copy_clipboard", "rename_file",
                                  "delete_file", "settings", "always_on_top", "image_info"};
        check(cfg.setAppMenuQuickActions(many), "7 项写入成功（内部截断）");
        check(cfg.appMenuQuickActions().size() == 5, "读到最多 5 项");
        check(!cfg.appMenuQuickActions().contains(QStringLiteral("always_on_top")),
              "第 6 项起被截断");

        // 显式空串：用户清空快捷区
        check(cfg.setAppMenuQuickActions({}), "显式清空写盘成功");
        check(cfg.settings().contains(key), "清空后键仍然存在（不是删键）");
        check(cfg.appMenuQuickActions().isEmpty(), "显式空串 → 空列表（不回落默认）");

        // 历史坏值（手改 ini）：重复 + 非法 + 超长
        cfg.settings().setValue(key, QStringLiteral("nonsense,delete_file,,delete_file,"
                                                    "group_common,open_image,settings,"
                                                    "always_on_top,copy_clipboard"));
        cfg.settings().sync();
        const QStringList healed = cfg.appMenuQuickActions();
        check(healed == list({"delete_file", "open_image", "settings", "always_on_top",
                              "copy_clipboard"}),
              qPrintable(QStringLiteral("历史坏值被清洗：%1").arg(dump(healed))));

        // 多值写法（QSettings 把同名键读成 QStringList 的形态）
        cfg.settings().setValue(key, QStringList{"view_fit", "print"});
        cfg.settings().sync();
        check(cfg.appMenuQuickActions() == list({"view_fit", "print"}),
              "QStringList 形态的历史值也接得住");

        // #110: 6 slots must persist, and shrinking must release slot six
        // permanently instead of resurrecting it when the limit grows again.
        const QStringList six = list({"open_image", "copy_clipboard", "rename_file",
                                      "delete_file", "settings", "print"});
        check(cfg.setAppMenuQuickMax(6), "6 格上限可写入");
        check(cfg.setAppMenuQuickActions(six), "6 项快捷区可写入");
        check(cfg.appMenuQuickActions() == six, "完整读取 6 项快捷区");
        check(cfg.setAppMenuQuickMax(5), "恢复 5 格");
        check(cfg.appMenuQuickActions() == six.mid(0, 5), "第 6 项回到正文");
        check(cfg.setAppMenuQuickMax(6), "再次扩充 6 格");
        check(cfg.appMenuQuickActions() == six.mid(0, 5), "第 6 项不会自动复活");
        check(cfg.setAppMenuQuickMax(5), "恢复测试默认上限");
    }

    // ------------------------------------------------------------------
    // 5. 恢复默认菜单：可见性 + 快捷区一起复位
    // ------------------------------------------------------------------
    {
        Config cfg(ini);
        cfg.settings().setValue(QStringLiteral("config/appmenu/open_image"), false);
        cfg.settings().setValue(QStringLiteral("config/appmenu/image_info"), false);
        cfg.settings().setValue(key, QStringLiteral("print"));
        cfg.settings().sync();
        check(!cfg.appMenuVisible(QStringLiteral("open_image")), "关掉「打开」后不可见");
        check(cfg.appMenuQuickActions() == list({"print"}), "快捷区只剩打印");

        check(cfg.resetAppMenuVisibility(), "恢复默认菜单成功");
        check(cfg.appMenuVisible(QStringLiteral("open_image")), "可见性复位：打开回来");
        check(cfg.appMenuVisible(QStringLiteral("image_info")), "可见性复位：图片信息回来");
        check(!cfg.settings().contains(key), "快捷区键被一起清掉");
        check(cfg.appMenuQuickActions() == def, "快捷区复位为出厂五项");
        check(cfg.appMenuVisible(QStringLiteral("settings")), "设置入口仍可见");
    }

    // ------------------------------------------------------------------
    // 6. 正文去重与 settings 必可达
    // ------------------------------------------------------------------
    check(AppMenu::quickCandidates().size() == pool.size(), "候选池两次读取规模一致");
    for (const QString &id : def) {
        QStringList quick = def;
        check(AppMenu::bodyHiddenByQuick(quick, id), qPrintable(QStringLiteral("在快捷区 → 正文隐藏：%1").arg(id)));
        quick.removeAll(id);
        check(!AppMenu::bodyHiddenByQuick(quick, id),
              qPrintable(QStringLiteral("移出快捷区 → 正文回退：%1").arg(id)));
    }
    // settings 永不可丢：快捷区里有它，或正文原位有它（两者必居其一）。
    {
        const QStringList empty;
        check(!AppMenu::bodyHiddenByQuick(empty, QStringLiteral("settings")),
              "快捷区空 → 设置保留在正文原位");
        const QStringList full = def;
        check(AppMenu::bodyHiddenByQuick(full, QStringLiteral("settings")),
              "快捷区有设置 → 正文不再重复");
    }
    // 没有快捷区时，所有候选都能回退正文（含 always_on_top 与 rename_file）。
    {
        const QStringList empty;
        for (const AppMenu::QuickItem &item : pool) {
            check(!AppMenu::bodyHiddenByQuick(empty, QLatin1String(item.id)),
                  qPrintable(QStringLiteral("清空快捷区后正文可见：%1")
                                     .arg(QLatin1String(item.id))));
        }
    }

    // ------------------------------------------------------------------
    // 7. 快捷格生效可见性：Parent（子菜单入口）不拦，分组总开关照旧拦
    // ------------------------------------------------------------------
    {
        Config cfg(ini);
        cfg.resetAppMenuVisibility();
        // 「图像旋转」Parent 出厂关闭（正文不出现二级菜单），但用户把「左转」
        // 显式放进快捷区时应当照常出现。
        // 回归：新版右键菜单「缩放工具」父入口必须默认可见，否则整个放大/缩小子菜单消失。
        check(cfg.appMenuVisible(QStringLiteral("parent_zoom")), "缩放工具父入口默认可见");
        check(cfg.appMenuVisible(QStringLiteral("zoom_in")), "放大命令随缩放工具默认可见");
        check(cfg.appMenuVisible(QStringLiteral("zoom_out")), "缩小命令随缩放工具默认可见");

        check(!cfg.appMenuVisible(QStringLiteral("rot_left")),
              "旋转命令在正文默认不可见（父入口关闭）");
        check(cfg.appMenuQuickVisible(QStringLiteral("rot_left")),
              "旋转命令可进快捷格（Parent 开关不拦）");
        check(cfg.appMenuQuickVisible(QStringLiteral("view_fit")), "适合窗口可进快捷格");
        check(cfg.appMenuQuickVisible(QStringLiteral("print")), "打印可进快捷格");
        check(cfg.appMenuQuickVisible(QStringLiteral("rename_file")), "重命名可进快捷格");

        // 分组总开关照旧生效（危险操作 Section → 删除）。
        cfg.settings().setValue(QStringLiteral("config/appmenu/group_danger"), false);
        cfg.settings().sync();
        check(!cfg.appMenuQuickVisible(QStringLiteral("delete_file")),
              "危险操作总开关关掉后删除不能进快捷格");
        cfg.settings().setValue(QStringLiteral("config/appmenu/group_danger"), true);
        cfg.settings().sync();
        check(cfg.appMenuQuickVisible(QStringLiteral("delete_file")),
              "打开危险操作后删除回到快捷格");

        // 「图像处理」根组关掉 → 旋转整体不可进快捷格。
        cfg.settings().setValue(QStringLiteral("config/appmenu/group_image"), false);
        cfg.settings().sync();
        check(!cfg.appMenuQuickVisible(QStringLiteral("rot_left")),
              "图像处理总开关关掉后旋转不能进快捷格");
        const auto detached = AppMenu::outlineDrop(cfg.appMenuLayout(), "rot_left", {}, true);
        check(detached && cfg.appMenuQuickVisible("rot_left", *detached),
              "提升至一级的旋转快捷项不再受出厂图像处理分组限制");
        const auto attached = AppMenu::outlineDrop(cfg.appMenuLayout(), "print", "group_image", false);
        check(attached && !cfg.appMenuQuickVisible("print", *attached),
              "移动进图像处理的打印快捷项跟随新分组总开关");

        // settings 关键入口：即使配置把它写成 false，快捷格仍可用。
        cfg.resetAppMenuVisibility();
        cfg.settings().setValue(QStringLiteral("config/appmenu/settings"), false);
        cfg.settings().sync();
        check(cfg.appMenuQuickVisible(QStringLiteral("settings")), "设置恒可进快捷格");
        cfg.resetAppMenuVisibility();
    }

    // ------------------------------------------------------------------
    // 8. #110 自由布局：顺序 + 跨卡片升降级 + 防呆/归一化
    // ------------------------------------------------------------------
    {
        const AppMenu::Layout defLayout = AppMenu::parseLayout(QString(), QString());
        const auto defMain = AppMenu::sortedChildren(QStringLiteral("main"), defLayout);
        check(!defMain.isEmpty() && QLatin1String(defMain.first()->id) == QLatin1String("open_image"),
              "出厂一级主菜单首项为打开");
        const auto defGroups = AppMenu::sortedChildren(QStringLiteral("group_task"), defLayout);
        check(defGroups.size() >= 3
                  && QLatin1String(defGroups.at(0)->id) == QLatin1String("group_browse")
                  && QLatin1String(defGroups.at(1)->id) == QLatin1String("group_image")
                  && QLatin1String(defGroups.at(2)->id) == QLatin1String("group_file"),
              "出厂分组卡片顺序：浏览与显示 / 图像处理 / 文件操作");

        const AppMenu::Layout moved = AppMenu::parseLayout(
            QStringLiteral("locate_file|select_image|open_image"),
            QStringLiteral("rot_left=main|select_image=group_browse"));
        const auto movedMain = AppMenu::sortedChildren(QStringLiteral("main"), moved);
        check(movedMain.size() >= 2
                  && QLatin1String(movedMain.at(0)->id) == QLatin1String("locate_file")
                  && QLatin1String(movedMain.at(1)->id) == QLatin1String("open_image"),
              "一级主菜单按布局顺序重排，已降级项不在一级");
        check(AppMenu::isMainEntryNode(*AppMenu::find(QStringLiteral("rot_left")), moved),
              "二级子命令可提升到一级主菜单");
        check(AppMenu::isPromotedToMain(QStringLiteral("rot_left"), moved),
              "提升项可识别为已升一级");
        check(!AppMenu::isMainEntryNode(*AppMenu::find(QStringLiteral("select_image")), moved),
              "一级单命令可降级到分组卡片");
        check(AppMenu::rowContainerId(QStringLiteral("select_image"), moved)
                  == QStringLiteral("group_browse"),
              "降级项归入目标分组容器");
        const auto browseKids = AppMenu::sortedChildren(QStringLiteral("group_browse"), moved);
        bool selectInBrowse = false;
        for (const AppMenu::Node *n : browseKids) {
            if (QLatin1String(n->id) == QLatin1String("select_image")) {
                selectInBrowse = true;
            }
        }
        check(selectInBrowse, "降级项出现在目标分组子项中");
        check(AppMenu::promotedFromLayout(moved).contains(QStringLiteral("rot_left")),
              "提升项同步回 promoted_actions 兼容面");

        const AppMenu::Layout subOrder = AppMenu::parseLayout(
            QStringLiteral("nav_prev|nav_next"), QString());
        const auto navKids = AppMenu::sortedChildren(QStringLiteral("parent_nav"), subOrder);
        check(navKids.size() >= 2
                  && QLatin1String(navKids.at(0)->id) == QLatin1String("nav_prev")
                  && QLatin1String(navKids.at(1)->id) == QLatin1String("nav_next"),
              "同卡片子项顺序按布局生效");

        const AppMenu::Layout guarded = AppMenu::parseLayout(
            QString(), QStringLiteral("settings=group_browse|group_browse=main|"
                                      "parent_nav=main|nonsense=main|rot_left=leaf_nope"));
        check(guarded.parents.isEmpty(), "非法父级覆盖全部被归一化过滤");
        check(!AppMenu::canReparentNode(QStringLiteral("settings")),
              "设置入口不可改父级（防呆锁死一级）");
        check(!AppMenu::canReparentNode(QStringLiteral("group_browse"))
                  && !AppMenu::canMoveToContainer(QStringLiteral("group_browse"), QStringLiteral("main")),
              "分组结构卡片不可被升降级");
        check(!AppMenu::canMoveToContainer(QStringLiteral("parent_nav"), QStringLiteral("main")),
              "Parent 子菜单入口不可改父级");

        const QString orderText = AppMenu::serializeLayoutOrder(moved);
        const QString parentText = AppMenu::serializeLayoutParents(moved);
        const AppMenu::Layout round = AppMenu::parseLayout(orderText, parentText);
        check(round.parents == moved.parents, "layout_parent 序列化往返一致");
        check(round.order == moved.order, "layout_order 序列化往返一致");
        bool allNodesListed = true;
        for (const AppMenu::Node &n : AppMenu::kNodes) {
            if (!round.order.contains(QLatin1String(n.id))) {
                allNodesListed = false;
                break;
            }
        }
        check(allNodesListed, "归一化顺序补齐全部节点（新版本新增项不丢）");
    }

    // ------------------------------------------------------------------
    // 9. Config appMenuLayout：持久化往返 / 旧配置默认回落 / settings 防呆
    // ------------------------------------------------------------------
    {
        Config cfg(ini);
        cfg.resetAppMenuVisibility();
        const AppMenu::Layout def = cfg.appMenuLayout();
        check(def.order == AppMenu::defaultBodyLayout().order
              && def.parents == AppMenu::defaultBodyLayout().parents,
              "恢复默认后采用新版正文顺序和父级");

        const AppMenu::Layout wanted = AppMenu::parseLayout(
            QStringLiteral("locate_file|select_image|open_image"),
            QStringLiteral("rot_left=main|select_image=group_browse"));
        check(cfg.setAppMenuLayout(wanted), "appMenuLayout 写盘成功");
        Config reread(ini);
        const AppMenu::Layout persisted = reread.appMenuLayout();
        check(persisted.parents == wanted.parents, "appMenuLayout 父级覆盖持久化往返一致");
        check(persisted.order == wanted.order, "appMenuLayout 顺序持久化往返一致");
        const auto rereadMain = AppMenu::sortedChildren(QStringLiteral("main"), persisted);
        check(rereadMain.size() >= 2
                  && QLatin1String(rereadMain.at(0)->id) == QLatin1String("locate_file")
                  && QLatin1String(rereadMain.at(1)->id) == QLatin1String("open_image"),
              "重启读回后一级主菜单顺序生效（降级项不在一级）");
        check(AppMenu::rowContainerId(QStringLiteral("select_image"), persisted)
                  == QStringLiteral("group_browse"),
              "重启读回后降级项仍在目标分组");
        check(AppMenu::isPromotedToMain(QStringLiteral("rot_left"), persisted),
              "持久化后升一级项仍在一级主菜单");
        check(cfg.appMenuVisible(QStringLiteral("rot_left"), persisted),
              "升一级项按实际父级判定可见，不被原本关闭的父入口误拦");
        check(!cfg.appMenuVisible(QStringLiteral("rot_left")),
              "非自由布局调用保持出厂父级判定（图像旋转默认关闭）");
        check(cfg.appMenuVisible(QStringLiteral("locate_file"), persisted),
              "自由布局下普通一级项仍可见");
        check(reread.appMenuLayoutOrder().contains(QStringLiteral("locate_file")),
              "appMenuLayoutOrder 返回归一化序列化文本");
        check(reread.appMenuLayoutParent().contains(QStringLiteral("rot_left=main")),
              "appMenuLayoutParent 返回归一化序列化文本");

        // 防呆：settings 无论配置怎么改都强制可见
        reread.settings().setValue(QStringLiteral("config/appmenu/settings"), false);
        reread.settings().setValue(QStringLiteral("config/appmenu/group_app"), false);
        reread.settings().sync();
        check(reread.appMenuVisible(QStringLiteral("settings")),
              "自由布局 / 任意配置下 settings 仍强制可见");
        cfg.resetAppMenuVisibility();
        const AppMenu::Layout reset = cfg.appMenuLayout();
        check(reset.parents == def.parents, "恢复默认菜单清掉自定义父级覆盖并还原新版布局");
        check(QLatin1String(AppMenu::sortedChildren(QStringLiteral("main"), reset).first()->id)
                  == QLatin1String("open_image"),
              "恢复默认菜单回到出厂一级顺序");
    }

    if (g_failures != 0) {
        std::fprintf(stderr, "共 %d 项失败\n", g_failures);
        return 1;
    }
    std::printf("全部通过\n");
    return 0;
}
