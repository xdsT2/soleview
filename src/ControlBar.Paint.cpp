#include "ControlBar.h"

#include "Chrome.h"
#include "ChromePaint.h"
#include "ControlBarMetrics.h"
#include "DockLayout.h"

#include <QPainter>
#include <QPainterPath>
#include <QVariantAnimation>

namespace Chrome {
using namespace DockMetrics;

void ControlBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (m_weakened) {
        p.setOpacity(0.45);
    }
    const bool light = UiStyle::isLight();

    // #115：三形态统一切换为 Apple Vibrancy 毛玻璃 + 发丝描边 + 顶部内高光。
    if (m_style == Style::Edge) {
        // 贴底工具条：贴紧窗口最底边，满宽、无圆角，仅保留顶部发丝线与内高光。
        p.setPen(Qt::NoPen);
        p.setBrush(HIG::glass(light));
        p.drawRect(QRectF(0, 0, width(), kIslandH));
        p.setPen(QPen(HIG::hairline(light), 1));
        p.drawLine(QPointF(0, 0.5), QPointF(width(), 0.5));
        p.setPen(QPen(HIG::spec(light), 1));
        p.drawLine(QPointF(0, 1.5), QPointF(width(), 1.5));
    } else {
        const bool capsule = (m_style == Style::Capsule);
        const qreal radius = capsule ? kCapsuleRadius - 0.5 : kIslandRadius;
        const QRectF shell = capsule
                                 ? QRectF(0.5, 0.5, width() - 1.0, kIslandH - 1.0)
                                 : QRectF(0.5, 0.5, width() - 1.0, kIslandH - 1.0);
        QPainterPath shape;
        shape.addRoundedRect(shell, radius, radius);
        p.setPen(Qt::NoPen);
        p.setBrush(HIG::glass(light));
        p.drawPath(shape);
        // 顶部 0.5px 内高光（原型 box-shadow: inset 0 0.5px 0 var(--sv-spec)）。
        p.save();
        p.setClipPath(shape);
        p.setPen(QPen(HIG::spec(light), 1));
        p.drawLine(QPointF(shell.left() + radius * 0.5, shell.top() + 1.0),
                   QPointF(shell.right() - radius * 0.5, shell.top() + 1.0));
        p.restore();
        p.setPen(QPen(HIG::hairline(light), 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(shape);
    }

    const QVector<Item> list = items();
    const QColor ink = HIG::fg(light);
    const QColor accent = HIG::accent(light);

    for (int i = 0; i < list.size(); ++i) {
        const Item &it = list.at(i);
        const QRect r = it.rect;
        BtnVisual v = m_feedback->visual(i);

        if (it.action == Action::Separator) {
            // 竖分隔线：布局元素，不参与悬停/命中；颜色收淡为发丝线。
            p.setPen(QPen(HIG::hairline(light), 1));
            const qreal cx = r.center().x() + 0.5;
            p.drawLine(QPointF(cx, r.top() + 8), QPointF(cx, r.bottom() - 8));
            continue;
        }

        if (it.action == Action::PageSlider) {
            if (m_style == Style::Capsule) {
                p.save();
                const bool enabled = sliderEnabled();
                if (!enabled) {
                    p.setOpacity(p.opacity() * 0.58);
                }
                // #124 第二套长胶囊：24px 凹槽长圆角轨道（无蓝色进度条），
                // 18px 白色圆球；悬停/拖拽时放大到 20px 并加深投影。
                const QRectF groove = QRectF(r.left(), r.center().y() - kCapsuleTrackHeight / 2.0 + 0.5,
                                             r.width(), kCapsuleTrackHeight);
                const qreal gr = kCapsuleTrackHeight / 2.0;
                QPainterPath gp;
                gp.addRoundedRect(groove, gr, gr);
                p.setPen(Qt::NoPen);
                p.setBrush(light ? QColor(214, 216, 221, 235) : QColor(14, 15, 18, 235));
                p.drawPath(gp);
                p.save();
                p.setClipPath(gp);
                // 顶部内阴影（原型 inset 0 1px 2px rgba(0,0,0,.55)）。
                QLinearGradient inner(groove.topLeft(), QPointF(groove.left(), groove.top() + 4.5));
                inner.setColorAt(0.0, QColor(0, 0, 0, light ? 46 : 140));
                inner.setColorAt(1.0, QColor(0, 0, 0, 0));
                p.fillRect(QRectF(groove.left(), groove.top(), groove.width(), 4.5), inner);
                // 底部 1px 外高光（原型 0 1px 0 rgba(255,255,255,.08)）。
                p.setPen(QPen(QColor(255, 255, 255, light ? 150 : 22), 1));
                p.drawLine(QPointF(groove.left() + gr, groove.bottom() - 0.5),
                           QPointF(groove.right() - gr, groove.bottom() - 0.5));
                p.restore();
                p.setPen(QPen(light ? QColor(0, 0, 0, 40) : QColor(255, 255, 255, 26), 1));
                p.setBrush(Qt::NoBrush);
                p.drawPath(gp);

                const qreal inset = sliderInset();
                const qreal left = groove.left() + inset;
                const qreal right = groove.right() - inset;
                const qreal ratio = enabled ? (m_page - 1) / qMax(1.0, qreal(m_pageCount - 1)) : 0.0;
                const qreal thumbX = left + ratio * (right - left);
                const QPointF center(thumbX, groove.center().y());
                const QPointF offset = m_capsulePointer - center;
                const qreal hitR = kCapsuleActiveThumbRadius + 2.0;
                const bool nearThumb = offset.x() * offset.x() + offset.y() * offset.y()
                                       <= hitR * hitR;
                const bool hot = m_dragging || m_hover == i || nearThumb;
                const qreal thumbR = hot ? kCapsuleActiveThumbRadius : kCapsuleThumbRadius;
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 0, 0, light ? 44 : 110));
                p.drawEllipse(center + QPointF(0, 1.2), thumbR + 0.3, thumbR + 0.3);
                if (!enabled) {
                    p.setBrush(QColor(light ? 0xB8 : 0x98, light ? 0xBA : 0x9A,
                                      light ? 0xBF : 0xA0));
                } else {
                    p.setBrush(QColor(0xF5, 0xF5, 0xF7));
                }
                p.drawEllipse(center, thumbR, thumbR);
                p.setPen(QPen(QColor(0, 0, 0, light ? 30 : 60), 0.5));
                p.setBrush(Qt::NoBrush);
                p.drawEllipse(center, thumbR - 0.25, thumbR - 0.25);
                p.restore();
                continue;
            }
            p.save();
            const bool enabled = sliderEnabled();
            if (!enabled) {
                p.setOpacity(p.opacity() * 0.58);
            }
            const qreal y = r.center().y() + 0.5;
            const qreal inset = sliderInset();
            const qreal left = r.left() + inset;
            const qreal right = r.right() - inset;
            const qreal trackW = 3.5;
            p.setPen(QPen(HIG::track(light), trackW, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(left, y), QPointF(right, y));
            const qreal ratio = enabled ? (m_page - 1) / qMax(1.0, qreal(m_pageCount - 1)) : 0.0;
            const qreal thumbX = left + ratio * (right - left);
            if (enabled) {
                p.setPen(QPen(accent, trackW, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(left, y), QPointF(thumbX, y));
            }
            const QPointF center(thumbX, y);
            const QPointF offset = m_capsulePointer - center;
            const bool nearThumb = offset.x() * offset.x() + offset.y() * offset.y() <= 81.0;
            const bool hot = m_dragging || m_hover == i || nearThumb;
            const qreal thumbR = hot ? 7.0 : 6.0;
            if (!enabled) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(HIG::fg3(light)));
                p.drawEllipse(center, thumbR - 0.5, thumbR - 0.5);
            } else {
                // 轻投影 + 白色圆点滑块。
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(0, 0, 0, light ? 36 : 80));
                p.drawEllipse(center + QPointF(0, 1.0), thumbR, thumbR);
                p.setBrush(HIG::thumb(light));
                p.drawEllipse(center, thumbR, thumbR);
            }
            p.restore();
            continue;
        }

        if (it.action == Action::ZoomValue) {
            // 缩放胶囊：默认卡片底 + 细描边；非「适合」态走 Apple Blue 柔底 + 强调字。
            const bool zoomed = m_zoomKind != 2;
            QColor bg = zoomed ? HIG::accentSoft(light) : HIG::card(light);
            QColor border = zoomed ? QColor(HIG::accent(light)) : HIG::cardBorder(light);
            if (zoomed) {
                border.setAlpha(light ? 90 : 90);
            }
            const qreal over = qMax(v.hover, v.press);
            if (over > 0.004) {
                bg = blendColor(bg, zoomed ? HIG::accentSoft(light) : HIG::hover(light),
                                over);
            }
            if (v.press > 0.004) {
                bg = blendColor(bg, HIG::press(light), v.press);
            }
            const QRectF cap(r);
            // #124：缩放胶囊保持 8px 圆角（底栏按钮仍是圆角胶囊，16px 圆角）。
            const qreal capRadius = 8.0;
            p.setPen(QPen(border, 1));
            p.setBrush(bg);
            p.drawRoundedRect(cap.adjusted(0.5, 0.5, -0.5, -0.5), capRadius, capRadius);
            if (m_keyboardFocus && m_focus == i) {
                p.setPen(QPen(HIG::accentRing(light), 2));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(cap.adjusted(1.5, 1.5, -1.5, -1.5),
                                  capRadius, capRadius);
            }
            const QColor zoomInk = zoomed ? HIG::accentHi(light) : ink;
            const qreal fadeT = m_zoomFade->state() == QAbstractAnimation::Running
                                    ? m_zoomFade->currentValue().toReal() : 1.0;
            if (!m_prevZoomText.isEmpty() && fadeT < 0.999) {
                QColor prevInk = zoomInk;
                prevInk.setAlphaF(prevInk.alphaF() * (1.0 - fadeT));
                drawTabularText(p, cap, m_prevZoomText, prevInk, 12);
                QColor curInk = zoomInk;
                curInk.setAlphaF(curInk.alphaF() * fadeT);
                drawTabularText(p, cap, m_zoomText, curInk, 12);
            } else {
                drawTabularText(p, cap, m_zoomText, zoomInk, 12);
            }
            continue;
        }
        if (it.action == Action::PageValue) {
            const QString text = m_pageCount > 0
                                     ? tr("%1 / %2").arg(m_page).arg(m_pageCount)
                                     : QStringLiteral("– / –");
            drawTabularText(p, QRectF(r), text, HIG::fg2(light), 12);
            continue;
        }

        BtnState st;
        st.hover = (m_hover == i);
        st.pressed = (m_press == i);
        st.focus = (m_keyboardFocus && m_focus == i);
        st.checked = (it.action == Action::Lock && m_locked)
                     || (it.action == Action::Overview && m_overviewActive)
                     || (it.action == Action::GroupBy && m_groupingActive)
                     || (it.action == Action::Open && m_openPickerActive)
                     || (it.action == Action::SaveLossless && m_savePending);

        ButtonPalette pal;
        pal.radius = (m_style == Style::Capsule) ? 15.0 : 8.0;
        pal.hover = HIG::hover(light);
        pal.press = HIG::press(light);
        pal.ink = ink;
        pal.checkedBg = HIG::accentSoft(light);
        pal.checkedBorder = QColor(0, 0, 0, 0);
        pal.checkedInk = HIG::accentHi(light);

        const QPointF center = r.center();

        if (it.action == Action::Lock) {
            // #115：锁定态 = 温和半透明 Apple Blue 胶囊 + Filled 锁图标（取代刺眼纯白方块）。
            const qreal chk = m_feedback->visual(static_cast<int>(Action::Lock)).checked;
            const qreal lockS = 18.0 * (1.0 - 0.02 * v.press);
            if (chk < 0.999) {
                p.save();
                p.setOpacity(p.opacity() * (1.0 - chk));
                BtnState stU = st;
                stU.checked = false;
                beginButton(p, QRectF(r), stU, v, pal);
                drawIcon(p, "lock-open",
                         QRectF(center.x() - lockS / 2, center.y() - lockS / 2, lockS, lockS),
                         buttonInk(stU, pal),
                         stU.pressed ? AppIcon::Style::Filled : AppIcon::Style::Regular);
                endButton(p);
                p.restore();
            }
            if (chk > 0.001) {
                p.save();
                p.setOpacity(p.opacity() * chk);
                QColor capsuleBg = HIG::accentSoft(light);
                if (st.hover || st.pressed) {
                    capsuleBg = blendColor(capsuleBg, HIG::accentSoft(light), 0.65);
                    capsuleBg.setAlpha(qMin(255, capsuleBg.alpha() + (st.pressed ? 46 : 24)));
                }
                p.setPen(Qt::NoPen);
                p.setBrush(capsuleBg);
                p.drawRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5),
                                  (r.height() - 1) / 2.0, (r.height() - 1) / 2.0);
                drawIcon(p, "lock-closed",
                         QRectF(center.x() - lockS / 2, center.y() - lockS / 2, lockS, lockS),
                         HIG::accentHi(light),
                         AppIcon::Style::Filled);
                p.restore();
            }
            continue;
        }

        beginButton(p, QRectF(r), st, v, pal);
        const QColor drawInk = buttonInk(st, pal);
        const qreal iconS = 18.0 * (1.0 - 0.02 * v.press);
        const QRectF icon(center.x() - iconS / 2, center.y() - iconS / 2, iconS, iconS);
        const AppIcon::Style iconStyle = st.pressed ? AppIcon::Style::Filled
                                                    : AppIcon::Style::Regular;

        switch (it.action) {
        case Action::Open:
            drawIcon(p, "folder-open", icon, drawInk,
                     (m_openPickerActive || st.pressed) ? AppIcon::Style::Filled
                                                         : AppIcon::Style::Regular);
            break;
        case Action::List: drawIcon(p, "list", icon, drawInk, iconStyle); break;
        case Action::GroupBy:
            drawIcon(p, "sort", icon, drawInk,
                     (m_groupingActive || st.pressed) ? AppIcon::Style::Filled
                                                      : AppIcon::Style::Regular);
            break;
        case Action::Overview:
            drawIcon(p, "apps", icon, drawInk,
                     (m_overviewActive || st.pressed) ? AppIcon::Style::Filled
                                                      : AppIcon::Style::Regular);
            break;
        case Action::ZoomOut: drawIcon(p, "subtract", icon, drawInk, iconStyle); break;
        case Action::ZoomIn: drawIcon(p, "add", icon, drawInk, iconStyle); break;
        case Action::Rotate:
            drawIcon(p, "arrow-rotate-counterclockwise", icon, drawInk, iconStyle);
            break;
        case Action::SaveLossless: {
            drawIcon(p, "save", icon, drawInk, iconStyle);
            // 未保存旋转 / 翻转：右上角 5px Apple Blue 小圆点提醒。
            p.setPen(Qt::NoPen);
            p.setBrush(accent);
            p.drawEllipse(QPointF(r.right() - 7.5, r.top() + 7.5), 2.5, 2.5);
            break;
        }
        case Action::Fullscreen: drawIcon(p, "full-screen-maximize", icon, drawInk, iconStyle); break;
        case Action::Prev: drawIcon(p, "chevron-left", icon, drawInk, iconStyle); break;
        case Action::Next: drawIcon(p, "chevron-right", icon, drawInk, iconStyle); break;
        case Action::More: drawIcon(p, "dots", icon, drawInk, iconStyle); break;
        case Action::Lock: drawIcon(p, "lock-open", icon, drawInk, iconStyle); break;
        case Action::Command: {
            const QString id = DockLayout::iconId(it.key);
            if (!id.isEmpty())
                AppIcon::paint(p, id, icon, drawInk, iconStyle);
            break;
        }
        default: break;
        }
        endButton(p);
    }
}

} // namespace Chrome
