#pragma once

#include "MenuCatalog.h"

namespace AppMenu {

inline bool availableInBody(const QString &id, bool contextCopy, bool livePhoto)
{
    if (id == QLatin1String("copy_clipboard"))
        return contextCopy;
    if (id == QLatin1String("view_live_play") || id == QLatin1String("view_live_export"))
        return livePhoto;
    return true;
}

// “无边框”是随查看器状态出现的独立动作，使用“窗口置顶”的全序位置作插入点。
inline bool insertBorderlessBefore(const QString &id, bool available)
{
    return available && id == QLatin1String("always_on_top");
}

// 仅判断菜单层级。开关、快捷区去重及空子菜单由调用方处理。
inline bool isTopLevelEntry(const Node &node, const Layout &layout)
{
    // 文件操作保留独立子菜单，其余收纳组的直接子项平铺到顶层。
    if (isStructuralNode(node)) {
        return QLatin1String(node.id) == QLatin1String("group_file");
    }
    const QString parentId = effectiveParent(node, layout);
    if (parentId == QLatin1String("main")) {
        return true;
    }
    const Node *parent = find(parentId);
    return parent && (parent->kind == Section
                      || (parent->kind == Group && parentId != QLatin1String("group_file")));
}

inline QString topLevelSection(const Node &node, const Layout &layout)
{
    if (QLatin1String(node.id) == QLatin1String("group_file")) {
        return QStringLiteral("group_task");
    }
    QString parentId = effectiveParent(node, layout);
    for (int depth = 0; depth < 8; ++depth) {
        if (parentId.isEmpty() || parentId == QLatin1String("main")) {
            break;
        }
        const Node *parent = find(parentId);
        if (!parent) {
            break;
        }
        if (parent->kind == Section) {
            return parentId;
        }
        parentId = QLatin1String(parent->parent);
    }
    return QStringLiteral("main");
}

} // namespace AppMenu
