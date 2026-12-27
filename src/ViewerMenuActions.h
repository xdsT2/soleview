#pragma once

#include "MenuCatalog.h"
#include "StyledMenu.h"
#include "UiStyle.h"

#include <QAction>

// 保留原始 QAction 的入口共用菜单样式与标题覆盖规则，避免修改其它菜单里的标题。
namespace ViewerMenu {

inline StyledMenu *create(QWidget *parent, int minWidth, bool nested = false)
{
    auto *menu = new StyledMenu(parent, StyledMenu::Presentation::OriginalActions);
    menu->setMinWidth(minWidth);
    // 嵌套弹层保留逐像素透明度，浅色主题下四角不露白。
    if (nested) {
        UiStyle::polishSubmenu(menu, /*rounded=*/true);
    } else {
        UiStyle::polishMenu(menu);
    }
    return menu;
}

inline StyledMenu *addSubmenu(StyledMenu *parent, const QString &title, const char *icon,
                                       const char *hintId = nullptr)
{
    auto *menu = create(parent, 220, /*nested=*/true);
    menu->setTitle(title);
    parent->setActionIcon(parent->addMenu(menu), icon, hintId);
    return menu;
}

inline void addAction(StyledMenu *menu, QAction *action, const char *icon,
                               const char *menuId = nullptr)
{
    menu->addAction(action);
    menu->setActionIcon(action, icon);
    // menuId 非空 = 与右键菜单共有的目录条目；id 仅作结构标记（探针报告展示用），
    // 汉堡菜单显隐独立于右键自定义；menuId 为空 = 汉堡独有条目。
    if (menuId) {
        action->setProperty("appmenu.id", QLatin1String(menuId));
        // 共用动作的原始标题可能来自菜单栏，保留其键位与绑定，仅覆盖本菜单的文案。
        const QString id = QString::fromLatin1(menuId);
        if (id == QLatin1String("open_image") || id == QLatin1String("print")
            || id == QLatin1String("copy_clipboard") || id == QLatin1String("sort_time")
            || id == QLatin1String("sort_size") || id == QLatin1String("fx_gamma"))
            menu->setActionLabel(action, AppMenu::label(id));
    }
}

// 菜单项：label + 右对齐快捷键（仅展示）。fn 为动作实现。
template <typename Fn>
QAction *addMenuItem(QMenu *menu, const QString &label, const QString &shortcut, Fn fn)
{
    QString text = label;
    if (!shortcut.isEmpty()) {
        text += QLatin1Char('\t') + shortcut;
    }
    QAction *action = menu->addAction(text);
    QObject::connect(action, &QAction::triggered, action, fn);
    return action;
}

// 带勾选态的菜单项：checked 由调用方按真实运行状态给出。
template <typename Fn>
QAction *addCheckableItem(QMenu *menu, const QString &label, const QString &shortcut,
                          bool checked, Fn fn)
{
    QAction *action = addMenuItem(menu, label, shortcut, fn);
    action->setCheckable(true);
    action->setChecked(checked);
    return action;
}

} // namespace ViewerMenu
