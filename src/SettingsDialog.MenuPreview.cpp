// 按配置与查看器当前状态构建右键菜单预览。顶层归属与分隔规则和真实菜单共用。
#include "SettingsDialog.h"

#include "AppMenuPreview.h"
#include "Config.h"
#include "MenuPresentation.h"

#include <QCoreApplication>
#include <QLabel>

void SettingsDialog::setAppMenuRunState(const AppMenuRunState &state)
{
    m_appMenuRunState = state;
    refreshAppMenuPreview();
}

void SettingsDialog::refreshAppMenuPreview()
{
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
        r.shortcut = AppMenu::shortcut(r.id, s.shortcuts);
        r.isGroup = group;
        r.danger = r.id == QLatin1String("delete_file");
        r.checked = markOf(r.id, &r.radio);
        // 一级子菜单入口（Parent）在真实菜单里始终可展开：无图时只是子项灰显，
        // 入口本身仍是 enabled，预览不能抢先按 needsImage 把它画灰。
        const bool menuEntry = n.kind == AppMenu::Parent;
        r.enabled = enabledOf(r.id)
                    && (menuEntry || s.context.hasImage || !AppMenu::needsImage(r.id));
        return r;
    };
    QVector<AppMenuPreview::Row> level1;
    QHash<QString, QVector<AppMenuPreview::Row>> children;
    // 只有实际显示在顶部的快捷命令才从正文去重。
    const AppMenu::Layout layout = cfg.appMenuLayout();
    const auto quickIds = AppMenu::visibleQuickIds(cfg, layout);
    for (const QString &id : quickIds) {
        if (const auto *node = AppMenu::find(id)) {
            auto r = makeRow(*node, false);
            r.label = AppMenu::quickLabel(id);
            r.quick = true;
            level1.append(r);
        }
    }

    // 同主窗一样遍历全序，按有效父级判断可见性。空子菜单不产生分段线。
    AppMenuPreview::Row sep;
    sep.id = QStringLiteral("__sep__");
    sep.separator = true;
    sep.enabled = false;
    QString lastSection;
    const auto appendEntry = [&](const AppMenuPreview::Row &row, const QString &section) {
        if (!level1.isEmpty() && section != lastSection) {
            level1.append(sep);
        }
        lastSection = section;
        level1.append(row);
    };
    const auto entries = AppMenu::bodyEntries(cfg, layout, quickIds, s.context);
    for (const auto &entry : entries) {
        if (!entry.node) {
            AppMenuPreview::Row row;
            row.id = AppMenu::kBorderlessId;
            row.icon = QStringLiteral("square");
            row.label = s.context.pictureBorderless
                ? QCoreApplication::translate("MainWindow", "退出无边框")
                : QCoreApplication::translate("MainWindow", "无边框模式");
            appendEntry(row, entry.section);
            continue;
        }
        if (!entry.children.isEmpty()) {
            auto &kids = children[QLatin1String(entry.node->id)];
            for (const auto &child : entry.children) {
                if (child.separatorBefore)
                    kids.append(sep);
                kids.append(makeRow(*child.node, false));
            }
        }
        appendEntry(makeRow(*entry.node, !entry.children.isEmpty()), entry.section);
    }

    if (m_appMenuPreviewTitle) {
        // 只数预览里实际出现的快捷按钮和一级行，不把分隔线或隐藏命令算进去。
        const auto counts = QStringLiteral("  ·  %1 + %2").arg(quickIds.size()).arg(entries.size());
        m_appMenuPreviewTitle->setText(tr("实时预览") + counts);
    }
    preview->setModel(level1, children, preview->expandedId());
}
