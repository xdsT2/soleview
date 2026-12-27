#include "DockEdit.h"

#include "DockLayout.h"

namespace DockEdit {
using namespace DockLayout;
namespace {

bool validSource(const QStringList &order, const Item &item)
{
    const auto *entry = find(item.key);
    if (!entry || item.key != QLatin1String(entry->key) || entry->kind == Kind::Lock)
        return false;
    if (item.fromPalette())
        return entry->kind == Kind::Separator
               || (entry->kind == Kind::Action && !order.contains(item.key));
    return item.sourceIndex >= 0 && item.sourceIndex < order.size()
           && order.at(item.sourceIndex) == item.key;
}
} // namespace

Proposal place(const QStringList &order, const Item &item, int before)
{
    if (before < 0 || before >= order.size() || !validSource(order, item))
        return std::nullopt;
    const QStringList next = sanitize(insertAt(order, item.key, before, item.sourceIndex));
    if (next == order)
        return std::nullopt;

    // 分隔线没有唯一键。非法的首尾、相邻落点会被规范化吞掉，必须整次拒绝。
    // 合法移动只摘走一条分隔线，因此目标下标仅受源格是否在左侧影响。
    int selected = -1;
    if (isSeparator(item.key)) {
        if (next.count(item.key) != order.count(item.key) + int(item.fromPalette()))
            return std::nullopt;
        selected = before - int(!item.fromPalette() && item.sourceIndex < before);
    } else {
        selected = next.indexOf(item.key);
    }
    return Change{ next, selected };
}

Proposal add(const QStringList &order, const QString &key)
{
    // 单击新增优先放在翻页组前。翻页组被移到最前时，改放在锁前。
    const int pager = order.indexOf(QLatin1String(Key::Pager));
    int before = pager > 0 ? pager : order.size() - 1;
    if (isSeparator(key))
        before = separatorSlot(order, before);
    return place(order, { key }, before);
}

bool canRemove(const QStringList &order, int index)
{
    if (index < 0 || index >= order.size())
        return false;
    const auto *entry = find(order.at(index));
    if (!entry || entry->kind == Kind::Pager || entry->kind == Kind::Lock)
        return false;
    if (entry->kind == Kind::Separator)
        return true;
    // 配置读口不接收只含翻页组和锁的旧版坏值。编辑时保留最后一个普通按钮。
    for (int i = 0; i < order.size(); ++i) {
        const auto *other = find(order.at(i));
        if (i != index && other && other->kind == Kind::Action)
            return true;
    }
    return false;
}

Proposal remove(const QStringList &order, const Item &item)
{
    if (!canRemove(order, item.sourceIndex) || !validSource(order, item))
        return std::nullopt;
    return Change{ sanitize(removeAt(order, item.sourceIndex, item.key)), -1 };
}

} // namespace DockEdit
