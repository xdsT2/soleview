#include "DockDragController.h"

#include "AppIcon.h"
#include "DockLabels.h"
#include "DockPalette.h"
#include "DockPreviewBar.h"
#include "UiStyle.h"

#include <QPainter>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>

namespace {
// 预览和可用区都可能被滚动视口裁剪，屏外部分不能构成落点。
bool inside(const QWidget *widget, QPoint global)
{
    for (auto *w = widget; w; w = w->parentWidget()) {
        if (!w->isVisible() || !w->rect().contains(w->mapFromGlobal(global)))
            return false;
        if (w->isWindow())
            break;
    }
    return true;
}
} // namespace

DockDragController::DockDragController(QScrollArea *scroll, DockPreviewBar *preview, DockPalette *palette)
    : SettingsDrag(scroll, QStringLiteral("dockDragGhost"), QPoint(0, -32))
    , m_scroll(scroll), m_preview(preview), m_palette(palette)
{
    preview->onPress = [this](QPoint global, const DockEdit::Item &item) {
        press(m_preview, global, item, false);
    };
    palette->onPress = [this](QToolButton *button, QPoint global, const QString &key) {
        press(button, global, { key }, true);
    };
    hover = [this](const DockEdit::Item &item, QPoint global) {
        m_item = item;
        m_point = global;
        target(item, global, true);
        updatePan(global);
    };
    clear = [this]() { clearFeedback(); };
    drop = [this](const DockEdit::Item &item, QPoint global) {
        // 松手坐标可能与最后一次移动不同，重算命中，不复用上一帧的预测。
        if (const auto next = target(item, global, false); next && m_preview->onChange)
            m_preview->onChange(*next);
    };

    m_pan.setInterval(24);
    connect(&m_pan, &QTimer::timeout, this, [this]() {
        auto *bar = m_scroll->horizontalScrollBar();
        const int old = bar->value();
        bar->setValue(old + m_step);
        if (bar->value() == old)
            m_pan.stop();
        target(m_item, m_point, true);
    });
}

DockEdit::Proposal DockDragController::target(const DockEdit::Item &item, QPoint global, bool feedback)
{
    const auto &order = m_preview->state().order;
    DockEdit::Proposal next;
    int before = -1;
    if (inside(m_preview, global)) {
        before = m_preview->insertionAt(m_preview->mapFromGlobal(global));
        next = DockEdit::place(order, item, before);
    } else if (!item.fromPalette() && inside(m_palette, global)) {
        next = DockEdit::remove(order, item);
    }
    if (feedback) {
        m_preview->feedback(item.sourceIndex, next ? before : -1);
        m_palette->showRemoval(next && before < 0 ? item.key : QString());
    }
    return next;
}

void DockDragController::updatePan(QPoint global)
{
    const auto *viewport = m_scroll->viewport();
    m_step = 0;
    if (inside(viewport, global)) {
        const int x = viewport->mapFromGlobal(global).x();
        constexpr int edge = 32;
        if (x < edge)
            m_step = -qBound(3, (edge - x) / 2, 16);
        else if (x >= viewport->width() - edge)
            m_step = qBound(3, (x - viewport->width() + edge) / 2, 16);
    }
    if (m_step == 0)
        m_pan.stop();
    else if (!m_pan.isActive())
        m_pan.start();
}

void DockDragController::clearFeedback()
{
    m_pan.stop();
    m_palette->clearDrag();
    m_preview->clearDrag();
}

QPixmap DockDragController::badge(const DockEdit::Item &item, QWidget *source) const
{
    const QString title = dockKeyLabel(item.key);
    const QFont font = UiStyle::font(12);
    const QSize size(QFontMetrics(font).horizontalAdvance(title) + 44, 32);
    const qreal dpr = source->devicePixelRatioF();
    QPixmap image(size * dpr);
    image.setDevicePixelRatio(dpr);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setBrush(UiStyle::color(UiStyle::apple::windowBg()));
    p.setPen(QPen(UiStyle::apple::accentColor(), 1));
    p.drawRoundedRect(QRectF(0.5, 0.5, size.width() - 1, 31), 8, 8);
    const QColor ink = UiStyle::apple::textColor();
    p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap));
    if (DockLayout::isSeparator(item.key)) {
        p.drawLine(QPointF(18, 9), QPointF(18, 23));
    } else if (item.key == QLatin1String(DockLayout::Key::Pager)) {
        AppIcon::paint(p, QStringLiteral("chevron-left"), QRectF(7, 10, 12, 12), ink);
        AppIcon::paint(p, QStringLiteral("chevron-right"), QRectF(17, 10, 12, 12), ink);
    } else if (item.key == QLatin1String(DockLayout::Key::ZoomValue)) {
        p.setFont(font);
        p.drawText(QRect(10, 0, 18, 32), Qt::AlignCenter, QStringLiteral("%"));
    } else {
        AppIcon::paint(p, DockLayout::iconId(item.key), QRectF(10, 7, 18, 18), ink);
    }
    p.setFont(font);
    p.drawText(QRect(32, 0, size.width() - 36, 32), Qt::AlignLeft | Qt::AlignVCenter, title);
    p.end();
    return image;
}
