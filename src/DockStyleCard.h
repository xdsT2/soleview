#pragma once

#include "UiStyle.h"

#include <QAbstractButton>
#include <QKeyEvent>
#include <QPainter>

// 三张样式卡只绘制示意图。选择与键盘焦点交给 Qt，设置持久化由页面负责。
class DockStyleCard final : public QAbstractButton
{
public:
    QString key;        // floating | capsule | edge
    QString title;
    QString desc;

    explicit DockStyleCard(QWidget *parent = nullptr) : QAbstractButton(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setCheckable(true);
        setAutoExclusive(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(kMinWidth, kMinHeight);
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
        setAttribute(Qt::WA_Hover);
    }

    QSize sizeHint() const override { return { kMinWidth, kMinHeight }; }

    int heightForWidth(int width) const override
    {
        const QFontMetricsF fm(descriptionFont(), this);
        const QRectF available(0, 0, qMax(1, width - 2 * kPad), QWIDGETSIZE_MAX);
        const int descriptionHeight = qCeil(fm.boundingRect(available, kWrap, desc).height());
        return qMax(kMinHeight, kDescriptionY + descriptionHeight + kPad);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = rect().adjusted(0.5, 0.5, -0.5, -0.5);

        // #110：原型 .ap-dock-card —— card-sub 底 + 1px 发丝描边 + 10px 圆角，
        // 选中时 1.5px 主题蓝描边 + 外发光；不再用整块白色底。
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? UiStyle::apple::accentSoftColor() : UiStyle::apple::cardSubColor());
        p.drawRoundedRect(r, 10, 10);

        if (isChecked()) {
            p.setPen(QPen(UiStyle::apple::accentSoftColor(), 3));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(-0.5, -0.5, 0.5, 0.5), 10.5, 10.5);
            p.setPen(QPen(UiStyle::apple::accentColor(), 1.5));
        } else {
            p.setPen(QPen(UiStyle::apple::cardBorderColor(), 1));
        }
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 10, 10);

        if (hasFocus() && property("kbFocus").toBool()) {
            p.setPen(QPen(UiStyle::hud::focusRing(), 1.5, Qt::DashLine));
            p.drawRoundedRect(r.adjusted(3, 3, -3, -3), 8, 8);
        }
        // 上半：底栏缩略示意图（原型内缩 11，示意高度 62）
        const QRectF glyph(kPad, kPad, width() - 2 * kPad, kGlyphH);
        drawGlyph(p, glyph);

        // 下半：标题（12.5/600）+ 说明（11/次要色）
        const QColor ink = UiStyle::apple::textColor();
        const QColor muted = UiStyle::apple::mutedColor();
        QFont f = font();
        f.setPixelSize(13);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(ink);
        const QRectF titleRect(kPad, kTitleY, width() - 2 * kPad, kTitleH);
        p.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                   p.fontMetrics().elidedText(title, Qt::ElideRight, int(titleRect.width())));
        p.setFont(descriptionFont());
        p.setPen(muted);
        const QRectF descRect(kPad, kDescriptionY, titleRect.width(), height() - kDescriptionY);
        p.drawText(descRect, kWrap, desc);

        // 选中勾选徽标（右上圆形底 + 白色对勾）
        if (isChecked()) {
            const qreal d = 18;
            const QRectF badge(rect().right() - 12 - d, 10, d, d);
            p.setPen(Qt::NoPen);
            p.setBrush(UiStyle::apple::accentColor());
            p.drawEllipse(badge);
            const QPointF c = badge.center();
            p.setPen(QPen(QColor(255, 255, 255), 1.8, Qt::SolidLine,
                          Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(QPointF(c.x() - 4.5, c.y() + 0.5), QPointF(c.x() - 1.2, c.y() + 3.8));
            p.drawLine(QPointF(c.x() - 1.2, c.y() + 3.8), QPointF(c.x() + 4.5, c.y() - 3.2));
        }
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            if (!event->isAutoRepeat())
                click();
            event->accept();
            return;
        }
        QAbstractButton::keyPressEvent(event);
    }

private:
    static constexpr int kMinWidth = 150;
    static constexpr int kMinHeight = 132;
    static constexpr int kPad = 11;
    static constexpr int kGlyphH = 62;
    static constexpr int kTitleY = kPad + kGlyphH + 8;
    static constexpr int kTitleH = 18;
    static constexpr int kDescriptionY = kTitleY + kTitleH + 2;
    static constexpr int kWrap = Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap;

    QFont descriptionFont() const
    {
        QFont f = font();
        f.setPixelSize(11);
        f.setWeight(QFont::Normal);
        return f;
    }

    void drawGlyph(QPainter &p, const QRectF &area) const
    {
        // The style cards show both the image canvas and its control bar.
        p.setPen(QPen(UiStyle::apple::lineColor(), 1));
        p.setBrush(UiStyle::apple::cardSubColor());
        p.drawRoundedRect(area, 6, 6);
        const QRectF canvas(area.center().x() - area.width() * 0.34,
                            area.top() + 10, area.width() * 0.68, 25);
        QLinearGradient image(canvas.topLeft(), canvas.bottomRight());
        image.setColorAt(0, QColor(55, 105, 132, 145));
        image.setColorAt(1, QColor(83, 73, 142, 145));
        p.setPen(QPen(QColor(120, 145, 169, 85), 1));
        p.setBrush(image);
        p.drawRoundedRect(canvas, 3, 3);
        // 窗台基线（窗口下缘示意）
        const QColor line(QString::fromLatin1(UiStyle::pick("#43464b", "#d4d7db")));
        p.setPen(QPen(line, 1, Qt::SolidLine, Qt::RoundCap));
        const qreal baseY = area.bottom() - 2;
        if (key == QLatin1String("edge"))
            p.drawLine(QPointF(area.left(), baseY - 15), QPointF(area.right(), baseY - 15));

        const QColor bar(QString::fromLatin1(UiStyle::pick("#26282b", "#3a3d42")));
        const QColor track(QString::fromLatin1(UiStyle::pick("#55585e", "#8a8e94")));
        const QColor thumb(245, 245, 245);
        const qreal barH = 12;
        const qreal barY = baseY - barH - 4;

        if (key == QLatin1String("edge")) {
            // 贴底扁平条：铺满示意宽度；操作钮 + 滑条整组水平居中。
            p.setPen(Qt::NoPen);
            p.setBrush(bar);
            p.drawRect(QRectF(area.left(), barY, area.width(), barH));
            const qreal btn = 8;
            const qreal trackW = 56;
            const qreal groupW = 3 * btn + 2 * 3 + 10 + trackW;
            qreal gx = area.center().x() - groupW / 2;
            p.setBrush(QColor(255, 255, 255, 40));
            for (int i = 0; i < 3; ++i) {
                p.drawRoundedRect(QRectF(gx, barY + 2, btn, btn), 2, 2);
                gx += btn + 3;
            }
            gx += 7;
            p.setPen(QPen(track, 3, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(gx, barY + barH / 2), QPointF(gx + trackW, barY + barH / 2));
            p.setPen(Qt::NoPen);
            p.setBrush(thumb);
            p.drawEllipse(QPointF(gx + trackW * 0.4, barY + barH / 2), 4, 4);
            return;
        }

        // 两套悬浮：短圆角岛 / 全圆长胶囊，居中悬于基线之上。
        const bool capsule = (key == QLatin1String("capsule"));
        const qreal barW = capsule ? area.width() - 24 : area.width() * 0.62;
        const QRectF barRect(area.center().x() - barW / 2, barY, barW, barH);
        p.setPen(Qt::NoPen);
        p.setBrush(bar);
        p.drawRoundedRect(barRect, capsule ? barH / 2.0 : 4.0, capsule ? barH / 2.0 : 4.0);
        // 左侧小钮组
        p.setBrush(QColor(255, 255, 255, 40));
        qreal gx = barRect.left() + 5;
        for (int i = 0; i < 3; ++i) {
            p.drawRoundedRect(QRectF(gx, barY + 2, 8, 8), 2, 2);
            gx += 11;
        }
        // 轨道 + 滑块（Capsule：原型 20261216 的凹槽长胶囊轨道 + 白色大圆球）
        const qreal trackL = gx + 4;
        const qreal trackR = barRect.right() - 12;
        if (capsule) {
            const qreal th = 5.5;
            const QRectF groove(trackL, barY + barH / 2.0 - th / 2.0, trackR - trackL, th);
            p.setPen(QPen(QColor(255, 255, 255, 26), 0.6));
            p.setBrush(UiStyle::isLight() ? QColor(214, 216, 221, 235)
                                          : QColor(14, 15, 18, 235));
            p.drawRoundedRect(groove, th / 2.0, th / 2.0);
            const QPointF c(trackL + (trackR - trackL) * 0.35, groove.center().y());
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 110));
            p.drawEllipse(c + QPointF(0, 0.6), 4.0, 4.0);
            p.setBrush(QColor(0xF5, 0xF5, 0xF7));
            p.drawEllipse(c, 3.6, 3.6);
        } else {
            p.setPen(QPen(track, 2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(trackL, barY + barH / 2), QPointF(trackR, barY + barH / 2));
            p.setPen(Qt::NoPen);
            p.setBrush(thumb);
            p.drawEllipse(QPointF(trackL + (trackR - trackL) * 0.35, barY + barH / 2), 3.5, 3.5);
        }
    }
};
