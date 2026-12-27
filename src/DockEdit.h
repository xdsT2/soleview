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

} // namespace DockEdit
