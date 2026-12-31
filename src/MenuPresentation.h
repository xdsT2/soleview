#pragma once

#include "Config.h"
#include "MenuCatalog.h"
#include "MenuContext.h"

#include <utility>

namespace AppMenu {

inline bool needsImage(const QString &id)
{
    static const QSet<QString> commands = {
        "image_info", "copy_clipboard", "copy_folder", "copy_exif", "copy_path",
        "copy_visible", "copy_file", "rename_file", "delete_file", "wallpaper", "open_editor",
        "save_as", "convert_image", "print", "print_preview", "rot_left", "rot_right",
        "rot_none", "rot_180", "zoom_in", "zoom_out", "zoom_in1", "zoom_out1", "zoom_100",
        "select_image", "view_pano"
    };
    return id.startsWith(QLatin1String("nav_")) || commands.contains(id);
}

inline bool availableInBody(const QString &id, bool contextCopy, const Context &context)
{
    if (id == QLatin1String("copy_clipboard"))
        return contextCopy;
    if (id == QLatin1String("view_live_play") || id == QLatin1String("view_live_export"))
        return context.livePhoto;
    if (id == QLatin1String("view_gif_play"))
        return context.animatedGif;
    return true;
}

// “无边框”是随查看器状态出现的独立动作，使用“窗口置顶”的全序位置作插入点。
inline constexpr QLatin1StringView kBorderlessId("__borderless__");

inline bool insertBorderlessBefore(const QString &id, bool available)
{
    return available && id == QLatin1String("always_on_top");
}

// 仅判断菜单层级。开关、快捷区去重及空子菜单由调用方处理。
inline bool isTopLevelEntry(const Node &node, const Layout &layout, bool grouped = false)
{
    // 旧配置保留「文件操作」子菜单。新的文件分组与浏览、图像分组一样只负责收纳。
    if (isStructuralNode(node)) {
        return !grouped && QLatin1String(node.id) == QLatin1String("group_file");
    }
    const QString parentId = effectiveParent(node, layout);
    if (parentId == QLatin1String("main")) {
        return true;
    }
    const Node *parent = find(parentId);
    return parent && (parent->kind == Section
                      || (parent->kind == Group && (grouped || parentId != QLatin1String("group_file"))));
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
// 仅处于预设位置的命令沿用默认分段，用户移动的行遵从新父级。
inline QString bandOf(const Node &node, const Layout &layout)
{
    static const auto items = [] {
        QHash<QString, const DefaultItem *> map;
        for (const auto &item : kDefaultItems)
            map.insert(QLatin1String(item.id), &item);
        return map;
    }();
    const auto *item = items.value(QLatin1String(node.id));
    if (!item || !item->band
        || effectiveParent(node, layout) != QLatin1String(item->parent ? item->parent : node.parent))
        return {};
    return QLatin1String(item->band);
}

inline QStringList visibleQuickIds(const Config &cfg, const Layout &layout)
{
    const bool copy = cfg.contextCopy();
    QStringList ids;
    for (const auto &id : cfg.appMenuQuickActions()) {
        if ((copy || id != QLatin1String("copy_clipboard")) && cfg.appMenuQuickVisible(id, layout))
            ids.append(id);
    }
    return ids;
}

struct ChildEntry {
    const Node *node;
    bool separatorBefore;
};

struct BodyEntry {
    const Node *node; // nullptr 表示按查看器状态插入的无边框命令
    QString section;
    QVector<ChildEntry> children;
};

inline QVector<BodyEntry> bodyEntries(const Config &cfg, const Layout &layout,
                                      const QStringList &quickIds, const Context &context)
{
    const bool grouped = cfg.appMenuGrouped();
    const bool copy = cfg.contextCopy();
    const auto visible = [&](const QString &id) {
        return !bodyHiddenByQuick(quickIds, id) && availableInBody(id, copy, context)
               && cfg.appMenuVisible(id, layout);
    };
    // 已确认的全景图才把 360° 入口临时提到信息区。手动移动、关闭分组均优先。
    const QString pano = QStringLiteral("view_pano");
    const bool promotePano = grouped && context.panorama
        && layout.parents.value(pano) == QLatin1String("parent_browse_sort") && visible(pano);
    const ChildIndex index(layout);
    QVector<BodyEntry> rows;
    qsizetype panoPosition = 0;
    for (const QString &id : layout.order) {
        if (insertBorderlessBefore(id, context.offerBorderless))
            rows.append({nullptr, QStringLiteral("group_common"), {}});

        const Node *node = find(id);
        if (!node || !isTopLevelEntry(*node, layout, grouped) || !visible(id))
            continue;

        QString section = grouped ? bandOf(*node, layout) : QString();
        if (section.isEmpty())
            section = topLevelSection(*node, layout);
        BodyEntry row{node, section, {}};
        if (node->kind == Parent || id == QLatin1String("group_file")) {
            QString lastBand;
            const auto append = [&](const Node *child) {
                const auto band = grouped ? bandOf(*child, layout) : QString();
                row.children.append({child, !lastBand.isEmpty() && !band.isEmpty() && lastBand != band});
                lastBand = band;
            };
            for (const Node *child : index.children(id)) {
                const QString cid = QLatin1String(child->id);
                if ((promotePano && cid == pano) || !visible(cid))
                    continue;

                // 旧版「文件操作」将子分组摊平，始终不产生第三级。
                if (child->kind == Parent) {
                    for (const Node *leaf : index.children(cid)) {
                        if (visible(QLatin1String(leaf->id)))
                            append(leaf);
                    }
                } else {
                    append(child);
                }
            }
            if (row.children.isEmpty())
                continue;
        }
        rows.append(std::move(row));
        // 跟随可见的信息行，避免调整实况入口时牵动全景位置。
        if (promotePano && (id == QLatin1String("image_info") || id == QLatin1String("locate_file")))
            panoPosition = rows.size();
    }
    if (promotePano)
        rows.insert(panoPosition, BodyEntry{find(pano), QStringLiteral("info"), {}});
    return rows;
}

} // namespace AppMenu
