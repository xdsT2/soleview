#pragma once

#include <QStringList>

#include <optional>

// 设置里的积木底栏。悬停预测、松手和键盘操作调用同一组纯函数。
// sourceIndex == -1 表示从可用区新增，其余值必须仍指向同一格（分隔线可重复）。
namespace DockEdit {

struct Item {
    QString key;
    int sourceIndex = -1;
    bool fromPalette() const { return sourceIndex == -1; }
};

struct Change {
    QStringList order;
    int selected = -1;
};

using Proposal = std::optional<Change>;

// before 是摘走源格之前的插入缝。无效落点和原位放下均返回空，不写入历史或配置。
Proposal place(const QStringList &order, const Item &item, int before);
Proposal add(const QStringList &order, const QString &key);
Proposal remove(const QStringList &order, const Item &item);
bool canRemove(const QStringList &order, int index);

// 拖放变换（#80）：只做顺序表增删，不动已有条目；结果由调用方再 sanitize
// 后落盘，这样设置页与单测共用同一份语义。
// insertAt —— 把 key 放到 index。
//   sourceIndex 指向 order 里的同一条 = 预览内移动，只摘走这一条；
//   sourceIndex < 0 = 从可用区新增：分隔线可重复、直接插入，普通动作仍按
//   key 去重（保持「拖入已有动作 = 换位」的原有行为）。
//   sourceIndex 越界或指向别的 key 时原样返回：伪造/过期的 move 不回退成插入。
QStringList insertAt(const QStringList &order, const QString &key, int index,
                     int sourceIndex = -1);
// removeAt —— 拖回可用区时只移除 index 处这一条；下标或 key 不匹配原样返回。
// 分隔线可以重复，不能按 key 全删。
QStringList removeAt(const QStringList &order, int index, const QString &key);

// 为一条新增分隔线找合法落点（从左到右的下标，插入到该下标之前）。
// 合法 = 插入后 sanitize 会保留：不在首尾、前后都不是分隔线、后面不是锁
// （锁前的分隔线会被当末尾清理）。从 preferred 起向两侧就近查找，找不到返回 -1。
int separatorSlot(const QStringList &order, int preferred);

} // namespace DockEdit
