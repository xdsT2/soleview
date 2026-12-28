#include "DockLayout.h"

#include <QSet>

#include "CommandCatalog.h"

namespace DockLayout {
namespace {

// 图标一律走 AppIcon 的语义 id（唯一映射表在 AppIcon.cpp），这里不拼路径。
// #69 定稿家族逐项对齐：打开 folder_open、总览 apps、缩略图 image_multiple、
// 定位 folder_search、缩小 subtract、放大 add、全屏 full_screen_maximize、
// 左右旋 arrow_rotate_{counter,}clockwise、调整大小 resize、编辑器 image_edit、
// 无损保存 save、另存为 save_edit、删除 delete、复制 copy、打印 print、
// 图片信息 info、书签 bookmark、置顶 pin、无边框 square、锁 lock_{open,closed}。
// 适合／100% 是文字胶囊，没有图标 id（由绘制层直接出字）。
// 翻转 chevron_left / chevron_right 与滑条同属 Pager 固定骨架。
const QVector<Entry> &table()
{
    static const QVector<Entry> t = {
        { Key::Open,         "folder-open",                 Cmd::FileOpen,             Kind::Action },
        { Key::Overview,     "apps",                        nullptr,                   Kind::Action },
        { Key::List,         "list",                        nullptr,                   Kind::Action },
        { Key::ZoomOut,      "subtract",                    Cmd::ZoomOut,              Kind::Action },
        { Key::ZoomValue,    "",                            nullptr,                   Kind::Action },
        { Key::ZoomIn,       "add",                         Cmd::ZoomIn,               Kind::Action },
        { Key::Rotate,       "arrow-rotate-counterclockwise", Cmd::RotateLeft,         Kind::Action },
        { Key::RotateRight,  "arrow-rotate-clockwise",      Cmd::RotateRight,          Kind::Action },
        { Key::SaveLossless, "save",                        nullptr,                   Kind::Action },
        { Key::Fullscreen,   "full-screen-maximize",        Cmd::Fullscreen,           Kind::Action },
        { Key::Delete,       "trash",                       Cmd::FileDelete,           Kind::Action },
        { Key::Copy,         "copy",                        Cmd::CopyClipboard,        Kind::Action },
        { Key::SaveAs,       "save-edit",                   Cmd::FileSaveAs,           Kind::Action },
        { Key::Print,        "print",                       Cmd::FilePrint,            Kind::Action },
        { Key::Info,         "info",                        Cmd::InfoPanel,            Kind::Action },
        { Key::Reveal,       "folder-target",               Cmd::FileLocate,           Kind::Action },
        { Key::Resize,       "resize",                      Cmd::Resize,               Kind::Action },
        { Key::Pin,          "pin",                         Cmd::OnTop,                Kind::Action },
        { Key::Borderless,   "square",                      nullptr,                   Kind::Action },
        { Key::Bookmark,     "bookmark",                    Cmd::BookmarkToggle,       Kind::Action },
        { Key::OpenWith,     "image-edit",                  Cmd::FileOpenWithEditor,   Kind::Action },
        { Key::Separator,    "",                            nullptr,                   Kind::Separator },
        { Key::Pager,        "",                            nullptr,                   Kind::Pager },
        { Key::Lock,         "lock",                        nullptr,                   Kind::Lock },
    };
    return t;
}

} // namespace

const QVector<Entry> &entries()
{
    return table();
}

const Entry *find(const QString &key)
{
    const QString k = key.trimmed().toLower();
    for (const Entry &e : table()) {
        if (k == QLatin1String(e.key))
            return &e;
    }
    return nullptr;
}

Kind kindOf(const QString &key)
{
    const Entry *e = find(key);
    return e ? e->kind : Kind::Action;
}

QString iconId(const QString &key)
{
    const Entry *e = find(key);
    return e ? QString::fromLatin1(e->icon) : QString();
}

QString commandId(const QString &key)
{
    const Entry *e = find(key);
    return e ? QString::fromLatin1(e->cmd) : QString();
}

bool isSeparator(const QString &key)
{
    return kindOf(key) == Kind::Separator;
}

QStringList defaultOrder()
{
    // #115：克制肌肉记忆排布，出厂布局不再插入多余竖分隔线（视觉分组改由
    // 间距承担）；分隔线仍保留为可选自定义元素，用户自行添加时才绘制。
    // 顺序：打开 / 总览 / 缩略图栏 → 缩放组 → 旋转（+无损保存）→ 全屏 → 翻页组 → 锁。
    return { QString::fromLatin1(Key::Open),
             QString::fromLatin1(Key::Overview),
             QString::fromLatin1(Key::List),
             QString::fromLatin1(Key::ZoomOut),
             QString::fromLatin1(Key::ZoomValue),
             QString::fromLatin1(Key::ZoomIn),
             QString::fromLatin1(Key::Rotate),
             QString::fromLatin1(Key::SaveLossless),
             QString::fromLatin1(Key::Fullscreen),
             QString::fromLatin1(Key::Pager),
             QString::fromLatin1(Key::Lock) };
}

QStringList paletteOrder()
{
    static const QStringList keys = []() {
        QStringList out;
        for (const Entry &e : table()) {
            if (e.kind == Kind::Action || e.kind == Kind::Separator)
                out << QString::fromLatin1(e.key);
        }
        return out;
    }();
    return keys;
}

QStringList availablePalette(const QStringList &currentOrder)
{
    QSet<QString> used;
    for (const QString &key : currentOrder) {
        const Entry *e = find(key);
        if (e && e->kind == Kind::Action)
            used.insert(QString::fromLatin1(e->key));
    }
    QStringList out;
    for (const QString &key : paletteOrder()) {
        if (kindOf(key) != Kind::Action)
            continue;   // 分隔线由设置页的独立竖线控件承载，可反复添加
        if (used.contains(key))
            continue;
        out << key;
    }
    return out;
}

QStringList sanitize(const QStringList &order)
{
    QStringList out;
    QSet<QString> seen;
    bool pager = false;
    for (const QString &raw : order) {
        const QString k = raw.trimmed().toLower();
        const Entry *e = find(k);
        if (!e)
            continue;
        if (e->kind == Kind::Action) {
            if (seen.contains(k))
                continue;   // 普通动作按命令去重
            seen.insert(k);
            out << k;
        } else if (e->kind == Kind::Separator) {
            if (out.isEmpty() || out.last() == QLatin1String(Key::Separator))
                continue;   // 开头与连续多余的分隔线去掉
            out << k;
        } else if (e->kind == Kind::Pager) {
            if (pager)
                continue;
            pager = true;
            out << k;
        }
        // 锁在末尾统一补，不在这里插入
    }
    while (!out.isEmpty() && out.last() == QLatin1String(Key::Separator))
        out.removeLast();   // 末尾分隔线去掉
    if (!pager) {
        // 翻页组是底栏的骨架，缺了就补回锁之前。
        out << QString::fromLatin1(Key::Pager);
    }
    out << QString::fromLatin1(Key::Lock);
    return out;
}

QStringList sanitize(const QString &joined)
{
    return sanitize(joined.split(QLatin1Char(','), Qt::SkipEmptyParts));
}

QString serialize(const QStringList &order)
{
    return sanitize(order).join(QLatin1Char(','));
}

QStringList customOrder(const QStringList &order)
{
    if (order.isEmpty())
        return {};
    const QStringList clean = sanitize(order);
    return !hasAnyAction(clean) || clean == defaultOrder() ? QStringList() : clean;
}

bool isDefault(const QStringList &order)
{
    return sanitize(order) == defaultOrder();
}

bool hasAnyAction(const QStringList &order)
{
    for (const QString &key : order) {
        const Entry *entry = find(key);
        if (entry && entry->kind == Kind::Action)
            return true;
    }
    return false;
}

} // namespace DockLayout
