#pragma once

#include <QFontMetrics>

// 测宽、绘制、截断提示和设置预览必须同时预留文字与快捷键之间的空隙。
// 只分配本行实际使用的列，避免一次鼠标移动遍历整张菜单判断是否存在快捷键。
struct MenuRowColumns {
    static constexpr int arrowWidth = 11;
    static constexpr int markWidth = 18;
    static constexpr int gap = 6;

    MenuRowColumns(const QFontMetrics &keys, const QString &shortcut, bool hasArrow, bool hasMark)
        : shortcutWidth(shortcut.isEmpty() ? 0 : qMax(76, keys.horizontalAdvance(shortcut) + 10))
        , arrowSpace(hasArrow ? arrowWidth + gap : 0)
        , trailingWidth(arrowSpace + shortcutWidth + (hasMark ? markWidth : gap))
    {}

    int labelWidth(qreal left, qreal right) const { return qMax(0, int(right - left) - trailingWidth); }
    qreal shortcutLeft(qreal right) const { return right - arrowSpace - shortcutWidth; }
    qreal markCenter(qreal right) const { return shortcutLeft(right) - markWidth / 2.0; }

    const int shortcutWidth;
    const int arrowSpace;
    const int trailingWidth;
};
