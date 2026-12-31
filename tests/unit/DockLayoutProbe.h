#pragma once

#include <QRect>
#include <QRegularExpression>
#include <QString>
#include <QVector>

// 两组测试独立核对 ControlBar::layoutDump() 输出的按钮编号与命中矩形。
namespace DockProbe {

// 岛上条目枚举序（与 ControlBar::Action 一一对应）。
enum IslandAction {
    ActOpen = 1, ActList = 2, ActGroupBy = 3, ActOverview = 4,
    ActZoomOut = 5, ActZoomValue = 6, ActZoomIn = 7, ActRotate = 8,
    ActSaveLossless = 9, ActFullscreen = 10, ActPrev = 11, ActSlider = 12,
    ActPageValue = 13, ActNext = 14, ActLock = 15, ActMore = 16,
};

struct Item {
    int act = 0;
    QRect rect;
};

inline QVector<Item> parseItems(const QString &dump)
{
    QVector<Item> out;
    static const QRegularExpression re(QStringLiteral(R"((\d+):(-?\d+),(-?\d+),(-?\d+),(-?\d+))"));
    auto it = re.globalMatch(dump);
    while (it.hasNext()) {
        const auto m = it.next();
        out.push_back({m.captured(1).toInt(),
                       QRect(m.captured(2).toInt(), m.captured(3).toInt(),
                             m.captured(4).toInt(), m.captured(5).toInt())});
    }
    return out;
}

inline const Item *findItem(const QVector<Item> &items, int act)
{
    for (const Item &it : items) {
        if (it.act == act) { return &it; }
    }
    return nullptr;
}

} // namespace DockProbe
