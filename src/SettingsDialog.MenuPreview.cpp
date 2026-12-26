// 按配置与查看器当前状态构建右键菜单预览。顶层归属与分隔规则和真实菜单共用。
#include "SettingsDialog.h"

#include "AppMenuPreview.h"
#include "Config.h"
#include "MenuPresentation.h"

#include <QCoreApplication>
#include <QSet>

void SettingsDialog::setAppMenuRunState(const AppMenuRunState &state)
{
    m_appMenuRunState = state;
    refreshAppMenuPreview();
}

void SettingsDialog::refreshAppMenuPreview(bool relayout)
{
    Q_UNUSED(relayout);
    auto *preview = qobject_cast<AppMenuPreview *>(m_appMenuPreview);
    if (!preview) {
        return;
    }
    const Config &cfg = Config::instance();
    const AppMenuRunState &s = m_appMenuRunState;

    auto checkedOf = [&s](const QString &id) {
        return s.checked.value(id, false);
    };
    auto enabledOf = [&s](const QString &id) {
        return s.enabled.value(id, true);
    };
    // 无图时与真实菜单一致：依赖当前图片的命令禁用（预览照常显示，供对照）
    auto needsImage = [](const QString &id) {
        static const QSet<QString> kImageCmds = {
            QStringLiteral("nav_next"), QStringLiteral("nav_prev"), QStringLiteral("nav_first"),
            QStringLiteral("nav_last"), QStringLiteral("nav_next10"), QStringLiteral("nav_prev10"),
            QStringLiteral("nav_rand_back"), QStringLiteral("nav_rand_fwd"),
            QStringLiteral("nav_folder_next"), QStringLiteral("nav_folder_prev"),
            QStringLiteral("parent_nav"), QStringLiteral("parent_sort"), QStringLiteral("parent_view"),
            QStringLiteral("parent_zoom"), QStringLiteral("zoom_in"), QStringLiteral("zoom_out"),
            QStringLiteral("zoom_100"), QStringLiteral("zoom_in1"), QStringLiteral("zoom_out1"),
            QStringLiteral("parent_interp"), QStringLiteral("parent_fx"), QStringLiteral("parent_rotate"),
            QStringLiteral("parent_transition"), QStringLiteral("image_info"),
            QStringLiteral("copy_clipboard"), QStringLiteral("copy_folder"),
            QStringLiteral("copy_exif"), QStringLiteral("copy_path"),
            QStringLiteral("copy_visible"), QStringLiteral("copy_file"),
            QStringLiteral("open_editor"), QStringLiteral("delete_file"),
            QStringLiteral("wallpaper"), QStringLiteral("print"),
        };
        return kImageCmds.contains(id);
    };

    // 运行态：排序 / 浏览方式 / 插值 / 过渡 / 旋转为互斥单选，其余为勾选
    auto markOf = [&](const QString &id, bool *radio) {
        *radio = false;
        const QString view = s.currentViewMode;
        if (id == QLatin1String("sort_name") || id == QLatin1String("sort_time")
            || id == QLatin1String("sort_size") || id == QLatin1String("sort_type")) {
            *radio = true;
            const int idx = id == QLatin1String("sort_name") ? 0
                          : id == QLatin1String("sort_time") ? 1
                          : id == QLatin1String("sort_size") ? 2 : 3;
            return s.sortMode >= 0 && s.sortMode == idx;
        }
        if (id == QLatin1String("view_actual")) { *radio = true; return view == QLatin1String("actual"); }
        if (id == QLatin1String("view_fit")) { *radio = true; return view == QLatin1String("fit"); }
        if (id == QLatin1String("view_fitwidth")) { *radio = true; return view == QLatin1String("fitwidth"); }
        if (id == QLatin1String("view_two_l2r")) { *radio = true; return view == QLatin1String("spread_l2r"); }
        if (id == QLatin1String("view_two_r2l")) { *radio = true; return view == QLatin1String("spread_r2l"); }
        if (id == QLatin1String("interp_bilinear")) { *radio = true; return s.currentInterp == QLatin1String("fast"); }
        if (id == QLatin1String("interp_bicubic")) { *radio = true; return s.currentInterp == QLatin1String("smooth"); }
        if (id == QLatin1String("interp_lanczos")) { *radio = true; return s.currentInterp == QLatin1String("lanczos"); }
        if (id == QLatin1String("fx_none")) { *radio = true; return s.currentEffect == QLatin1String("none"); }
        if (id == QLatin1String("fx_soften")) { *radio = true; return s.currentEffect == QLatin1String("soften"); }
        if (id == QLatin1String("fx_sharpen")) { *radio = true; return s.currentEffect == QLatin1String("sharpen"); }
        if (id == QLatin1String("rot_none")) { *radio = true; return s.netRotation == 0 && !s.flippedH && !s.flippedV; }
        if (id == QLatin1String("rot_left")) { *radio = true; return s.netRotation == 90; }
        if (id == QLatin1String("rot_right")) { *radio = true; return s.netRotation == 270; }
        if (id == QLatin1String("rot_180")) { *radio = true; return s.netRotation == 180; }
        if (id == QLatin1String("sort_desc")) return s.sortDescending;
        if (id == QLatin1String("always_on_top")) return s.alwaysOnTop;
        if (id == QLatin1String("zoom_lock")) return s.zoomLocked;
        if (id == QLatin1String("fx_negative")) return s.negative;
        if (id == QLatin1String("fx_flipv")) return s.flippedV;
        if (id == QLatin1String("fx_fliph")) return s.flippedH;
        return checkedOf(id);
    };

    auto makeRow = [&](const AppMenu::Node &n, bool group) {
        AppMenuPreview::Row r;
        r.id = QLatin1String(n.id);
        r.label = AppMenu::label(r.id);
        r.icon = QLatin1String(n.icon);
        r.shortcut = s.shortcuts.value(r.id, AppMenu::shortcut(r.id));
        r.isGroup = group;
        r.danger = r.id == QLatin1String("delete_file");
        bool radio = false;
        const bool on = markOf(r.id, &radio);
        r.checked = on && !radio;
        r.radioOn = on && radio;
        // 互斥组里非当前项画空圈（排序 / 浏览方式 / 插值 / 过渡 / 旋转）
        r.radioOff = radio && !on;
        // 一级子菜单入口（Parent）在真实菜单里始终可展开：无图时只是子项灰显，
        // 入口本身仍是 enabled，预览不能抢先按 needsImage 把它画灰。
        const bool menuEntry = n.kind == AppMenu::Parent;
        r.enabled = enabledOf(r.id)
                    && (menuEntry || s.hasImage || !needsImage(r.id));
        return r;
    };
    QVector<AppMenuPreview::Row> level1;
    QHash<QString, QVector<AppMenuPreview::Row>> children;
    // 只有实际显示在顶部的快捷命令才从正文去重。
    const AppMenu::Layout layout = cfg.appMenuLayout();
    const bool contextCopy = cfg.contextCopy();
    const QStringList quickAll = cfg.appMenuQuickActions();
    QStringList quickIds;
    for (const QString &id : quickAll) {
        if (!cfg.appMenuQuickVisible(id, layout)) {
            continue;
        }
        if (id == QLatin1String("copy_clipboard") && !contextCopy) {
            continue;
        }
        if (quickIds.size() >= cfg.appMenuQuickMax()) {
            break;
        }
        quickIds.append(id);
    }
    auto visible = [&](const QString &id) {
        return cfg.appMenuVisible(id, layout)
            && !AppMenu::bodyHiddenByQuick(quickIds, id)
            && AppMenu::availableInBody(id, contextCopy, s.hasLivePhoto);
    };
    for (const QString &id : quickIds) {
        if (const auto *node = AppMenu::find(id)) {
            auto r = makeRow(*node, false);
            r.label = AppMenu::quickLabel(id);
            r.quick = true;
            level1.append(r);
        }
    }

    // 同主窗一样遍历全序，按有效父级判断可见性。空子菜单不产生分段线。
    QString lastSection;
    const auto appendEntry = [&](const AppMenuPreview::Row &row, const QString &section) {
        if (!level1.isEmpty() && section != lastSection) {
            AppMenuPreview::Row sep;
            sep.id = QStringLiteral("__sep__");
            sep.separator = true;
            sep.enabled = false;
            level1.append(sep);
        }
        lastSection = section;
        level1.append(row);
    };
    for (const QString &id : layout.order) {
        if (AppMenu::insertBorderlessBefore(id, s.offerBorderless)) {
            AppMenuPreview::Row row;
            row.id = QStringLiteral("__borderless__");
            row.icon = QStringLiteral("square");
            row.label = s.pictureBorderless
                ? QCoreApplication::translate("MainWindow", "退出无边框")
                : QCoreApplication::translate("MainWindow", "无边框模式");
            appendEntry(row, QStringLiteral("group_common"));
        }
        const auto *node = AppMenu::find(id);
        if (!node || !AppMenu::isTopLevelEntry(*node, layout) || !visible(id))
            continue;
        const bool submenu = node->kind == AppMenu::Parent || id == QLatin1String("group_file");
        QVector<AppMenuPreview::Row> kids;
        if (submenu) {
            for (const auto *child : AppMenu::sortedChildren(id, layout)) {
                const QString cid = QLatin1String(child->id);
                if (!visible(cid))
                    continue;
                if (child->kind == AppMenu::Parent) {
                    for (const auto *leaf : AppMenu::sortedChildren(cid, layout)) {
                        if (visible(QLatin1String(leaf->id)))
                            kids.append(makeRow(*leaf, false));
                    }
                } else {
                    kids.append(makeRow(*child, false));
                }
            }
            if (kids.isEmpty())
                continue;
            children.insert(id, kids);
        }
        appendEntry(makeRow(*node, submenu), AppMenu::topLevelSection(*node, layout));
    }

    preview->setModel(level1, children, preview->expandedId());
}
