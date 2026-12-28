#include "ChromePaint.h"

#include "Chrome.h"
#include "LanguageRuntime.h"
#include "UiFont.h"

#include <QPainter>

namespace Chrome {

// 铬件统一字体（#57）：族栈按界面语言选，拉丁仍走 Segoe UI，CJK 显式点名
// 简中 / 繁中 / 日文字体，不再把中文字形交给系统回退（详见 UiFont.h 说明）。
QFont uiFont(int pixelSize, int weight)
{
    return UiFont::font(pixelSize, static_cast<QFont::Weight>(weight),
                        LangRuntime::Manager::instance().effectiveCode());
}

// 顶栏/底岛功能图标统一走 AppIcon（图标派单 2026-11-18）。
// 这里不再保留 Chrome 自己的图形表：只把语义 id 递过去，缺资源时静默跳过，
// 不退回手绘，避免出现「手绘版 + SVG 版」两套真源（派单 §4 末段）。
bool drawIcon(QPainter &p, const char *id, const QRectF &r, const QColor &color,
              AppIcon::Style style)
{
    if (r.isEmpty()) {
        return false;
    }
    return AppIcon::paint(p, QLatin1String(id), r, color, style);
}

void setPointerCursor(QWidget *w, bool pointer)
{
    if (!w) {
        return;
    }
    if (pointer) {
        w->setCursor(Qt::PointingHandCursor);
    } else {
        w->unsetCursor();
    }
}

QColor blendColor(const QColor &a, const QColor &b, qreal t)
{
    // 2026-12-16 #124：四个通道一起插值。此前只插值 RGB、恒输出 alpha=255，
    // 半透明白底 rgba(255,255,255,0.09) 被画成不透明纯白块（顶栏/底栏悬停白块根因）。
    t = qBound(0.0, t, 1.0);
    return QColor(qRound(a.red() + (b.red() - a.red()) * t),
                  qRound(a.green() + (b.green() - a.green()) * t),
                  qRound(a.blue() + (b.blue() - a.blue()) * t),
                  qRound(a.alpha() + (b.alpha() - a.alpha()) * t));
}

// 开始绘制一个按钮：底色 / 描边 / 焦点环按状态出图，内容随后用同一坐标绘制。
// 按钮几何永不因状态改动（命中区域 = 绘制区域）；按下只压暗，不放大不上浮，
// 图标的轻微缩放（98%）由调用方按 v.press 处理。
QRectF beginButton(QPainter &p, const QRectF &rect, const BtnState &s,
                   const BtnVisual &v, const ButtonPalette &pal)
{
    p.save();
    if (s.disabled) {
        p.setOpacity(p.opacity() * 0.42);
    }

    const QRectF r = rect.adjusted(0.5, 0.5, -0.5, -0.5);
    const qreal amt = s.disabled ? 0.0 : qMax(v.hover, v.press);
    const bool checked = s.checked && !s.danger;

    p.setPen(Qt::NoPen);
    if (pal.base.alpha() > 0) {
        p.setBrush(pal.base);
        p.drawRoundedRect(r, pal.radius, pal.radius);
    }

    if (checked) {
        QColor bg = pal.checkedBg;
        bg.setAlphaF(qMin(1.0, bg.alphaF() * (1.0 + 0.9 * v.hover)));
        p.setBrush(bg);
        p.drawRoundedRect(r, pal.radius, pal.radius);
        // 选中态按下：压暗而不是盖掉蓝色底
        if (v.press > 0.004) {
            QColor dim = pal.press;
            dim.setAlphaF(0.45 * v.press);
            p.setBrush(dim);
            p.drawRoundedRect(r, pal.radius, pal.radius);
        }
    } else if (amt > 0.004) {
        QColor bg = blendColor(pal.hover, pal.press, v.press);
        bg.setAlphaF(qMin(1.0, bg.alphaF() * amt));
        p.setBrush(bg);
        p.drawRoundedRect(r, pal.radius, pal.radius);
    }

    QColor border = QColor(0, 0, 0, 0);
    // 2026-11-22 全局交互统一：悬停/按下/开启一律不再画外圈描边，
    // 只靠中性底板深浅分层；开启态由 Filled 图标表达（图一）。
    // 仅保留两处：常态自带描边（pal.baseBorder，窗口三键等）与键盘焦点环。
    if (!checked && pal.base.alpha() > 0) {
        border = pal.baseBorder;
    }
    if (border.alpha() > 0) {
        p.setPen(QPen(border, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, pal.radius, pal.radius);
    }

    // 键盘焦点环：2px Apple Blue，只在键盘进入时出现，和 Hover 明确区分
    if (s.focus && !s.disabled) {
        p.setPen(QPen(HIG::accentRing(UiStyle::isLight()), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(rect.adjusted(1.5, 1.5, -1.5, -1.5),
                          pal.radius + 0.5, pal.radius + 0.5);
    }
    return rect;
}

void endButton(QPainter &p)
{
    p.restore();
}

QColor buttonInk(const BtnState &s, const ButtonPalette &pal)
{
    if (s.checked && !s.danger) {
        return pal.checkedInk.isValid() ? pal.checkedInk : pal.ink;
    }
    return pal.ink;
}

// 等宽数字：逐字符按最宽数字排版，百分比变化时整体宽度与居中都不抖。
void drawTabularText(QPainter &p, const QRectF &r, const QString &text,
                     const QColor &color, int pixelSize)
{
    const QFont f = uiFont(pixelSize);
    p.setFont(f);
    const QFontMetricsF fm(f);
    qreal digitW = 0.0;
    for (int d = 0; d <= 9; ++d) {
        digitW = qMax(digitW, fm.horizontalAdvance(QString::number(d)));
    }
    qreal total = 0.0;
    for (const QChar &ch : text) {
        total += ch.isDigit() ? digitW : fm.horizontalAdvance(QString(ch));
    }
    qreal x = r.center().x() - total / 2.0;
    p.setPen(color);
    for (const QChar &ch : text) {
        const qreal w = ch.isDigit() ? digitW : fm.horizontalAdvance(QString(ch));
        p.drawText(QRectF(x, r.top(), w, r.height()), Qt::AlignCenter, QString(ch));
        x += w;
    }
}

} // namespace Chrome
