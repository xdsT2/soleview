#pragma once

#include "MenuCatalog.h"

#include <optional>

namespace AppMenu {

// 大纲输入为 normalizeLayout 生成的全序。只有明确命中一级标题时才传空 targetId。
// 悬停和释放都用此函数。无效或原地落点不显示提示，也不写配置。
inline std::optional<Layout> outlineDrop(const Layout &layout, const QString &sourceId,
                                         const QString &targetId, bool after,
                                         bool fromQuick = false)
{
    const Node *source = find(sourceId);
    const int from = layout.order.indexOf(sourceId);
    if (!source || isStructuralNode(*source) || from < 0)
        return std::nullopt;
    // 快捷项回到正文原位时，顺序没变，但需要把它从快捷栏移除。
    if (sourceId == targetId)
        return fromQuick ? std::optional<Layout>(layout) : std::nullopt;

    const Node *target = find(targetId);
    if (!targetId.isEmpty() && (!target || target->kind == Section))
        return std::nullopt;
    const bool append = !target || target->kind == Group;
    const QString destination = !target ? QStringLiteral("main")
                              : append ? targetId : rowContainerId(targetId, layout);
    const QString current = rowContainerId(sourceId, layout);
    if (current != destination && !canMoveToContainer(sourceId, destination))
        return std::nullopt;

    // 只比较同一容器的直接子项。全序中相邻两行之间可能隔着任意层级的其他命令。
    auto sibling = [&](int i) {
        const QString &id = layout.order.at(i);
        const Node *node = find(id);
        return node && !isStructuralNode(*node) && rowContainerId(id, layout) == destination;
    };
    int slot = layout.order.indexOf(targetId);
    if (target && slot < 0)
        return std::nullopt;
    if (append) {
        // 空分组落在标题后。一级标题不是目录节点，没有子项时追加到全序末尾。
        slot = target ? slot + 1 : int(layout.order.size());
        for (int i = int(layout.order.size()) - 1; i >= 0; --i) {
            if (sibling(i)) {
                slot = i + 1;
                break;
            }
        }
    } else if (after) {
        ++slot;
    }
    if (slot > from)
        --slot;
    if (current == destination) {
        bool crossed = false;
        for (int i = qMin(from, slot); i <= qMax(from, slot); ++i) {
            if (i != from && sibling(i)) {
                crossed = true;
                break;
            }
        }
        if (!crossed)
            return fromQuick ? std::optional<Layout>(layout) : std::nullopt;
    }

    Layout next = layout;
    next.order.move(from, slot);
    if (current != destination) {
        const QString factory = QLatin1String(source->parent);
        const Node *parent = find(factory);
        if (factory == destination || (destination == QLatin1String("main")
                                       && parent && parent->kind == Section))
            next.parents.remove(sourceId);
        else
            next.parents.insert(sourceId, destination);
    }
    return next;
}

} // namespace AppMenu
