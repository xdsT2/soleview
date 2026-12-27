#pragma once

#include "AppIcon.h"
#include "UiStyle.h"

namespace Chrome {

struct BtnState;
struct BtnVisual;

// 主窗口各栏共用的绘制原语。状态颜色和动画不参与命中计算。
struct ButtonPalette {
    QColor base = QColor(0, 0, 0, 0);          // 常态底（alpha=0 表示无）
    QColor baseBorder = QColor(0, 0, 0, 0);    // 常态描边
    QColor hover = UiStyle::feedback::hover();   // Hover 底（全局反馈套系）
    QColor press = UiStyle::feedback::press();  // Pressed 底（全局反馈套系）
    QColor checkedBg = QColor(0, 0, 0, 0);      // 锁定 / 选中底（调用点覆盖为 feedback::plate()）
    QColor checkedBorder = QColor(0, 0, 0, 0);  // 锁定 / 选中描边（透明，不留蓝色兜底）
    QColor ink = QColor(0xd9, 0xda, 0xdd);     // 常态前景
    QColor checkedInk;                         // 锁定 / 选中前景（无效则用 ink）
    qreal radius = 5.0;
};

QFont uiFont(int pixelSize, int weight = QFont::Normal);
bool drawIcon(QPainter &p, const char *id, const QRectF &r, const QColor &color,
              AppIcon::Style style = AppIcon::Style::Regular);
void setPointerCursor(QWidget *widget, bool pointer);
QColor blendColor(const QColor &a, const QColor &b, qreal t);
QRectF beginButton(QPainter &p, const QRectF &rect, const BtnState &s,
                   const BtnVisual &v, const ButtonPalette &pal);
void endButton(QPainter &p);
QColor buttonInk(const BtnState &s, const ButtonPalette &pal);
void drawTabularText(QPainter &p, const QRectF &r, const QString &text,
                     const QColor &color, int pixelSize);

} // namespace Chrome
