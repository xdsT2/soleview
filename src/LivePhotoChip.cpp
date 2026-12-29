#include "LivePhotoChip.h"

#include "Chrome.h"
#include "UiStyle.h"

#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>

#include <cmath>

namespace {

constexpr int kHeight = 30;
constexpr int kPadLeft = 10;
constexpr int kPadRight = 13;
constexpr int kRing = 14;
constexpr int kRingGap = 6;
constexpr qreal kBreathMs = 3600.0;   // 与原型 svLiveBreath 3.6s 同节奏

} // namespace

LivePhotoChip::LivePhotoChip(QWidget *parent)
    : QWidget(parent)
{
    // 不抢焦点：画布保持键盘焦点，←/→、+/-、Tab 等快捷键不受影响。
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);
    setGif(false);
    m_breathTimer = new QTimer(this);
    m_breathTimer->setInterval(16);
    connect(m_breathTimer, &QTimer::timeout, this, [this]() {
        m_phase += 16.0 / kBreathMs;
        if (m_phase >= 1.0) {
            m_phase -= 1.0;
        }
        update();
    });
    hide();
}

void LivePhotoChip::setGif(bool gif)
{
    if (gif == m_gif && !accessibleName().isEmpty())
        return;
    m_gif = gif;
    setToolTip(gif ? tr("播放一遍 GIF，结束后返回首帧")
                   : tr("播放这张实况照片的动态片段，并可逐帧选存（可选组件）"));
    setAccessibleName(gif ? tr("播放 GIF") : tr("实况播放"));
    if (m_active) {
        setFixedSize(sizeHint());
        update();
    }
}

QString LivePhotoChip::currentLabel() const
{
    if (m_gif)
        return tr("播放 GIF");
    return m_playing ? tr("正在加载实况…") : tr("播放实况");
}

QSize LivePhotoChip::sizeHint() const
{
    QFont f = font();
    f.setPixelSize(12);
    f.setWeight(QFont::Medium);
    const QFontMetrics fm(f);
    const int textW = fm.horizontalAdvance(currentLabel());
    return QSize(kPadLeft + kRing + kRingGap + textW + kPadRight, kHeight);
}

void LivePhotoChip::setActive(bool active)
{
    if (m_active == active) {
        return;
    }
    m_active = active;
    if (active) {
        setFixedSize(sizeHint());
        show();
        raise();
    } else {
        m_hover = false;
        m_pressed = false;
        hide();
    }
    syncBreathTimer();
}

void LivePhotoChip::setPlaying(bool playing)
{
    if (m_playing == playing) {
        return;
    }
    m_playing = playing;
    m_phase = 0.0;
    if (m_active) {
        setFixedSize(sizeHint());
    }
    syncBreathTimer();
    update();
}

void LivePhotoChip::syncBreathTimer()
{
    const bool shouldRun = m_active && m_playing && !Chrome::reducedMotion();
    if (shouldRun && !m_breathTimer->isActive()) {
        m_breathTimer->start();
    } else if (!shouldRun && m_breathTimer->isActive()) {
        m_breathTimer->stop();
    }
}

void LivePhotoChip::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const bool light = UiStyle::isLight();
    const qreal r = height() / 2.0;
    const QRectF box = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

    // #115：Apple Vibrancy 胶囊芯片；播放态切换为 Apple Blue 实底 + 白色内容。
    QColor bg = m_playing ? Chrome::HIG::accent(light) : Chrome::HIG::glass(light);
    if (m_playing) {
        bg.setAlpha(light ? 236 : 224);
    }
    if (m_hover && !m_playing) {
        bg = QColor(bg.red(), bg.green(), bg.blue(),
                    qMin(255, bg.alpha() + 16));
    } else if (m_pressed) {
        bg = QColor(bg.red(), bg.green(), bg.blue(),
                    qMin(255, bg.alpha() + 10));
    }
    QColor border = m_playing ? QColor(255, 255, 255, 56) : Chrome::HIG::hairline(light);
    QPainterPath shape;
    shape.addRoundedRect(m_pressed ? box.adjusted(0.5, 1.0, -0.5, -1.0) : box, r, r);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawPath(shape);
    // 顶部内高光（毛玻璃高光描边）。
    p.save();
    p.setClipPath(shape);
    p.setPen(QPen(m_playing ? QColor(255, 255, 255, 70) : Chrome::HIG::spec(light), 1));
    p.drawLine(QPointF(box.left() + r * 0.6, box.top() + 1.0),
               QPointF(box.right() - r * 0.6, box.top() + 1.0));
    p.restore();
    p.setPen(QPen(border, 1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(shape);

    const QColor ink = m_playing ? QColor(Qt::white) : Chrome::HIG::fg(light);
    const QPointF center(box.left() + kPadLeft + kRing / 2.0, box.center().y());

    // 实况环标：中心点 + 内环 + 外虚线环；播放态外环呼吸扩散。
    const qreal pulse = m_playing ? (0.5 + 0.5 * std::sin(2.0 * 3.14159265358979323846 * m_phase)) : 0.0;
    p.setBrush(ink);
    p.setPen(Qt::NoPen);
    p.drawEllipse(center, 2.0, 2.0);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(ink, 1.35));
    p.drawEllipse(center, 4.4, 4.4);
    QColor outerInk = ink;
    outerInk.setAlphaF(m_playing ? (0.55 + 0.35 * (1.0 - pulse)) : 0.85);
    QPen outerPen(outerInk, 1.35);
    outerPen.setDashPattern(QList<qreal>{1.8, 1.6});
    p.setPen(outerPen);
    const qreal outerR = m_playing ? (6.4 + 1.1 * pulse) : 6.4;
    p.drawEllipse(center, outerR, outerR);

    QFont f = font();
    f.setPixelSize(12);
    f.setWeight(QFont::Medium);
    p.setFont(f);
    p.setPen(ink);
    const int textX = kPadLeft + kRing + kRingGap;
    p.drawText(QRect(textX, 0, width() - textX - kPadRight, height()),
               Qt::AlignVCenter | Qt::AlignLeft, currentLabel());
}

void LivePhotoChip::mousePressEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);
        return;
    }
    m_pressed = true;
    update();
    event->accept();
}

void LivePhotoChip::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    const bool wasPressed = m_pressed;
    m_pressed = false;
    update();
    // 按下后移出再松开按取消处理，与胶囊/按钮的口径一致。
    if (wasPressed && rect().contains(event->position().toPoint())) {
        emit clicked();
    }
    event->accept();
}

void LivePhotoChip::enterEvent(QEnterEvent *event)
{
    m_hover = true;
    update();
    QWidget::enterEvent(event);
}

void LivePhotoChip::leaveEvent(QEvent *event)
{
    m_hover = false;
    m_pressed = false;
    update();
    QWidget::leaveEvent(event);
}
