#pragma once

#include "Config.h"
#include "MenuCatalog.h"

#include <utility>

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

// 查看器与预览共用同一棵可见菜单树。分隔线按相邻项的 section 变化绘制。
struct BodyEntry {
    const Node *node; // nullptr 表示按查看器状态插入的无边框命令
    QString section;
    QVector<const Node *> children;
};

inline QVector<BodyEntry> bodyEntries(const Config &cfg, const Layout &layout,
                                      const QStringList &quickIds, bool livePhoto,
                                      bool offerBorderless)
{
    const bool copy = cfg.contextCopy();
    const auto visible = [&](const QString &id) {
        return !bodyHiddenByQuick(quickIds, id) && availableInBody(id, copy, livePhoto)
               && cfg.appMenuVisible(id, layout);
    };
    QVector<BodyEntry> rows;
    for (const QString &id : layout.order) {
        if (insertBorderlessBefore(id, offerBorderless))
            rows.append({nullptr, QStringLiteral("group_common"), {}});

        const Node *node = find(id);
        if (!node || !isTopLevelEntry(*node, layout) || !visible(id))
            continue;

        BodyEntry row{node, topLevelSection(*node, layout), {}};
        if (node->kind == Parent || id == QLatin1String("group_file")) {
            for (const Node *child : sortedChildren(id, layout)) {
                const QString cid = QLatin1String(child->id);
                if (!visible(cid))
                    continue;
                // 文件操作内的「复制更多」「打开方式」在实际菜单中平铺为二级命令。
                if (child->kind == Parent) {
                    for (const Node *leaf : sortedChildren(cid, layout)) {
                        if (visible(QLatin1String(leaf->id)))
                            row.children.append(leaf);
                    }
                } else {
                    row.children.append(child);
                }
            }
            if (row.children.isEmpty())
                continue;
        }
        rows.append(std::move(row));
    }
    return rows;
}

} // namespace AppMenu
