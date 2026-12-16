#include "HdrPanel.h"

#include "AppIcon.h"
#include "HudShell.h"
#include "UiStyle.h"

#include <QAbstractButton>
#include <QApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QHideEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSlider>
#include <QTimer>
#include <QVarLengthArray>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

// #115 2026-12-16 原型：256px 卡片（13px 圆角，四周 8px 投影位）。
constexpr int kMargin = 8;
constexpr int kCardW = 256;
constexpr int kPanelH = 222;
constexpr int kPadX = 12;
constexpr int kContentW = kCardW - 2 * kPadX;   // 232
constexpr int kTitleY = 12;
constexpr int kTitleH = 18;
constexpr int kSegY = 40;
constexpr int kSegH = 30;
constexpr int kExpY = 86;
constexpr int kExpH = 24;
constexpr int kResetSize = 26;
constexpr int kResetY = 85;
constexpr int kSliderY = 114;
constexpr int kSliderH = 20;
constexpr int kScaleY = 136;
constexpr int kScaleH = 12;
constexpr int kDividerY = 156;
constexpr int kAutoY = 164;
constexpr int kAutoRowH = 28;
constexpr int kStatusY = 200;
constexpr int kStatusH = 14;
constexpr int kRadius = 13;

QString cssColor(const QColor &c)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

QFont panelFont(int px, QFont::Weight weight = QFont::Normal)
{
    QFont f = QApplication::font();
    f.setPixelSize(px);
    f.setWeight(weight);
    return f;
}

// 一位小数 + 正号：0.0 EV / +1.5 EV / -3.0 EV。
QString evText(double ev)
{
    const double v = qFuzzyIsNull(ev) ? 0.0 : ev;
    return QStringLiteral("%1%2 EV")
        .arg(v > 0 ? QStringLiteral("+") : (v < 0 ? QStringLiteral("-") : QString()))
        .arg(std::abs(v), 0, 'f', 1);
}

// 38×22 Apple Blue 开关（开关交互留在弹层内部，不触发 Popup 收起）。
class HdrSwitch : public QAbstractButton
{
public:
    explicit HdrSwitch(QWidget *parent = nullptr) : QAbstractButton(parent)
    {
        setCheckable(true);
        setFixedSize(38, 22);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setAttribute(Qt::WA_NoMousePropagation, true);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF track = QRectF(rect()).adjusted(0.0, 0.0, 0.0, 0.0);
        p.setPen(Qt::NoPen);
        p.setBrush(isChecked() ? HudStyle::accent() : HudStyle::switchOff());
        p.drawRoundedRect(track, 11, 11);
        const qreal knobX = isChecked() ? track.right() - 2 - 18 : track.left() + 2;
        p.setBrush(HudStyle::knob());
        p.drawEllipse(QRectF(knobX, track.top() + 2, 18, 18));
        if (hasFocus()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(HudStyle::accentRing(), 1.5));
            p.drawRoundedRect(QRectF(rect()).adjusted(-2, -2, 2, 2), 13, 13);
        }
    }
};

// 系统 HDR（Windows「使用 HDR」/ ACM 高级颜色）是否真的开着。
// 只做状态陈述用：本版渲染路径没有原生 HDR 输出，检测到也仍走 SDR 预览。
bool systemHdrActive()
{
#ifdef DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO
    static QElapsedTimer clock;
    static bool cached = false;
    static bool valid = false;
    if (valid && clock.isValid() && clock.elapsed() < 2000) {
        return cached;
    }
    cached = false;
    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) == ERROR_SUCCESS
        && pathCount > 0 && pathCount < 64) {
        QVarLengthArray<DISPLAYCONFIG_PATH_INFO, 8> paths(int(pathCount));
        QVarLengthArray<DISPLAYCONFIG_MODE_INFO, 8> modes(int(modeCount));
        if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount,
                               modes.data(), nullptr) == ERROR_SUCCESS) {
            for (UINT32 i = 0; i < pathCount; ++i) {
                DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO info{};
                info.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
                info.header.size = sizeof(info);
                info.header.adapterId = paths[i].targetInfo.adapterId;
                info.header.id = paths[i].targetInfo.id;
                if (DisplayConfigGetDeviceInfo(&info.header) != ERROR_SUCCESS) {
                    continue;
                }
                if (info.advancedColorEnabled) {
                    cached = true;
                    break;
                }
            }
        }
    }
    clock.start();
    valid = true;
    return cached;
#else
    return false;
#endif
}

} // namespace

HdrPanel::HdrPanel(QWidget *parent)
    : QWidget(parent, Qt::Popup | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoMousePropagation, true);
    setFixedSize(kCardW + 2 * kMargin, kPanelH + 2 * kMargin);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAccessibleName(tr("HDR 显示与曝光"));

    m_slider = new QSlider(Qt::Horizontal, this);
    m_slider->setRange(-6, 6);          // 半档步进：-3.0 ~ +3.0 EV
    m_slider->setSingleStep(1);
    m_slider->setPageStep(2);
    m_slider->setGeometry(kMargin + kPadX, kMargin + kSliderY, kContentW, kSliderH);
    m_slider->setFocusPolicy(Qt::StrongFocus);
    m_slider->setAttribute(Qt::WA_NoMousePropagation, true);
    m_slider->installEventFilter(this);
    connect(m_slider, &QSlider::valueChanged, this, [this](int v) {
        m_ev = v / 2.0;
        update();
        emit evPicked(m_ev);
    });

    m_resetButton = new QPushButton(this);
    m_resetButton->setGeometry(kMargin + kCardW - kPadX - kResetSize, kMargin + kResetY,
                               kResetSize, kResetSize);
    m_resetButton->setCursor(Qt::PointingHandCursor);
    m_resetButton->setFocusPolicy(Qt::TabFocus);
    m_resetButton->setAttribute(Qt::WA_NoMousePropagation, true);
    m_resetButton->installEventFilter(this);
    m_resetButton->setToolTip(tr("重置曝光（也可双击滑条）"));
    m_resetButton->setAccessibleName(tr("重置曝光"));
    connect(m_resetButton, &QPushButton::clicked, this, &HdrPanel::resetExposure);

    auto *autoSwitch = new HdrSwitch(this);
    m_autoSwitch = autoSwitch;
    autoSwitch->setGeometry(kMargin + kCardW - kPadX - 38,
                            kMargin + kAutoY + (kAutoRowH - 22) / 2, 38, 22);
    autoSwitch->setChecked(m_autoMeta);
    autoSwitch->setAccessibleName(tr("自动识别 HDR 元数据"));
    autoSwitch->installEventFilter(this);
    connect(autoSwitch, &QAbstractButton::toggled, this, [this](bool on) {
        m_autoMeta = on;
        emit autoMetadataPicked(on);
    });

    // 自动检测档要看「系统 HDR 状态」：面板开着时每 2 秒重判一次。
    m_stateTimer = new QTimer(this);
    m_stateTimer->setInterval(2000);
    connect(m_stateTimer, &QTimer::timeout, this, [this]() {
        if (isVisible()) {
            update();
        }
    });
    m_stateTimer->start();

    syncControlStyle();
}

void HdrPanel::setState(int mode, double ev, bool hdrImage)
{
    m_mode = qBound(0, mode, 2);
    m_ev = qBound(-3.0, ev, 3.0);
    m_hdrImage = hdrImage;
    if (m_slider) {
        const QSignalBlocker block(m_slider);
        m_slider->setValue(int(qRound(m_ev * 2.0)));
        m_slider->setEnabled(m_hdrImage);
    }
    if (m_resetButton) {
        m_resetButton->setEnabled(m_hdrImage);
    }
    syncControlStyle();
    update();
}

void HdrPanel::setAutoMetadata(bool on)
{
    m_autoMeta = on;
    if (m_autoSwitch && m_autoSwitch->isChecked() != on) {
        const QSignalBlocker block(m_autoSwitch);
        m_autoSwitch->setChecked(on);
    }
    update();
}

void HdrPanel::syncControlStyle()
{
    if (!m_slider || !m_resetButton) {
        return;
    }
    const QColor track = HudStyle::light() ? QColor(0, 0, 0, 35) : QColor(255, 255, 255, 38);
    const QColor accent = HudStyle::accent();
    const QColor knob = HudStyle::knob();
    const QColor knobEdge = HudStyle::light() ? QColor(0, 0, 0, 46) : QColor(0, 0, 0, 80);
    m_slider->setStyleSheet(QStringLiteral(
        "QSlider { background: transparent; }"
        "QSlider::groove:horizontal { height: 4px; border-radius: 2px; background: %1; }"
        "QSlider::sub-page:horizontal { background: %2; border-radius: 2px; }"
        "QSlider::add-page:horizontal { background: %1; border-radius: 2px; }"
        "QSlider::handle:horizontal { width: 14px; height: 14px; margin: -6px 0;"
        " border-radius: 7px; background: %3; border: 1px solid %4; }")
                                    .arg(cssColor(track), cssColor(accent),
                                         cssColor(knob), cssColor(knobEdge)));
    const QColor resetInk = m_hdrImage ? HudStyle::secondary() : HudStyle::tertiary();
    m_resetButton->setIcon(AppIcon::icon(QStringLiteral("arrow-rotate-counterclockwise"),
                                         resetInk, 15));
    m_resetButton->setIconSize(QSize(15, 15));
    m_resetButton->setStyleSheet(QStringLiteral(
        "QPushButton { background: transparent; border: 1px solid transparent;"
        " border-radius: 6px; padding: 0; }"
        "QPushButton:hover { background: %1; }"
        "QPushButton:pressed { background: %2; }"
        "QPushButton:disabled { background: transparent; }"
        "QPushButton:focus { border-color: %3; }")
                                     .arg(cssColor(HudStyle::hover()), cssColor(HudStyle::press()),
                                          cssColor(HudStyle::accentRing())));
    m_resetButton->setEnabled(m_hdrImage);
}

QRect HdrPanel::segmentRect(int index) const
{
    const int innerX = kPadX + 2;
    const int innerW = kContentW - 4;
    const int segW = innerW / 3;
    return QRect(innerX + qBound(0, index, 2) * segW, kSegY + 2, segW, kSegH - 4);
}

QRect HdrPanel::segmentGeometry(int index) const
{
    return segmentRect(qBound(0, index, 2)).translated(kMargin, kMargin);
}

int HdrPanel::segmentAt(const QPoint &pos) const
{
    const QPoint cardPos = pos - QPoint(kMargin, kMargin);
    for (int i = 0; i < 3; ++i) {
        if (segmentRect(i).contains(cardPos)) {
            return i;
        }
    }
    return -1;
}

QString HdrPanel::statusText() const
{
    if (!m_hdrImage) {
        return tr("当前图片不是 HDR／EXR，曝光不可用");
    }
    switch (m_mode) {
    case 1:
        return tr("已回退 SDR 预览：本版渲染路径没有原生 HDR 输出");
    case 2:
        return tr("已固定使用 SDR 预览");
    default:
        return systemHdrActive() ? tr("系统 HDR 已开启，本版仍输出 SDR 预览")
                                 : tr("未检测到 HDR 显示环境，使用 SDR 预览");
    }
}

void HdrPanel::resetExposure()
{
    if (!m_slider) {
        return;
    }
    if (m_slider->value() == 0) {
        update();
        return;
    }
    m_slider->setValue(0);   // valueChanged → evPicked(0)：与拖动同一条链路
}

void HdrPanel::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    p.translate(kMargin, kMargin);   // 卡片内坐标

    const bool light = HudStyle::light();
    const QRectF card(0.5, 0.5, kCardW - 1.0, kPanelH - 1.0);

    // 柔和投影（Popup 无系统阴影，在外部 8px 里自绘）。
    p.setPen(Qt::NoPen);
    for (int i = 6; i >= 1; --i) {
        const int a = (light ? 10 : 20) * (7 - i) / 10;
        p.setBrush(QColor(0, 0, 0, a));
        p.drawRoundedRect(card.adjusted(-i, -i + 2.0, i, i + 2.0), kRadius + i, kRadius + i);
    }

    QPainterPath cardPath;
    cardPath.addRoundedRect(card, kRadius, kRadius);
    p.fillPath(cardPath, UiStyle::blurMaterial() ? HudStyle::menuGlass()
                                                 : HudStyle::menuSolid());
    p.save();
    p.setClipPath(cardPath);
    p.fillRect(QRectF(card.left() + 12, card.top() + 0.5, card.width() - 24, 1.0),
               HudStyle::glassSpecular());
    p.restore();
    p.setPen(QPen(HudStyle::menuBorder(), 1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(cardPath);

    // 标题 + 右侧 HDR / SDR 状态
    p.setFont(panelFont(13, QFont::DemiBold));
    p.setPen(HudStyle::text());
    p.drawText(QRect(kPadX, kTitleY, kContentW, kTitleH),
               Qt::AlignLeft | Qt::AlignVCenter, tr("HDR 色调映射"));
    p.setFont(panelFont(10));
    p.setPen(m_hdrImage ? HudStyle::accentHi() : HudStyle::secondary());
    p.drawText(QRect(kPadX, kTitleY, kContentW, kTitleH),
               Qt::AlignRight | Qt::AlignVCenter, m_hdrImage ? tr("16-bit HDR 活跃")
                                                             : tr("SDR 兼容"));

    // Apple 分段控件：轨道 + 中性高亮选中胶囊
    const QRectF track(kPadX, kSegY, kContentW, kSegH);
    p.setPen(QPen(HudStyle::cardBorder(), 1));
    p.setBrush(HudStyle::cardBg());
    p.drawRoundedRect(track, 8, 8);
    const QStringList labels{ tr("自动检测"), tr("开启"), tr("关闭") };
    for (int i = 0; i < 3; ++i) {
        const QRectF seg = QRectF(segmentRect(i));
        const bool on = (m_mode == i);
        if (on) {
            p.setPen(QPen(light ? QColor(0, 0, 0, 18) : QColor(255, 255, 255, 22), 1));
            p.setBrush(light ? QColor(255, 255, 255) : QColor(255, 255, 255, 36));
            p.drawRoundedRect(seg.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        } else if (m_hoverSegment == i) {
            p.setPen(Qt::NoPen);
            p.setBrush(HudStyle::hover());
            p.drawRoundedRect(seg, 6, 6);
        }
        p.setFont(panelFont(12, on ? QFont::DemiBold : QFont::Normal));
        p.setPen(on ? HudStyle::text() : HudStyle::secondary());
        p.drawText(seg, Qt::AlignCenter, labels.at(i));
    }

    // 曝光行：标签 + 当前 EV（重置按钮为子控件，右对齐到其左侧）
    p.setFont(panelFont(12));
    p.setPen(m_hdrImage ? HudStyle::secondary() : HudStyle::tertiary());
    p.drawText(QRect(kPadX, kExpY, 60, kExpH), Qt::AlignLeft | Qt::AlignVCenter, tr("曝光"));
    QFont evFont = panelFont(13, QFont::DemiBold);
    p.setFont(evFont);
    p.setPen(m_hdrImage ? HudStyle::text() : HudStyle::tertiary());
    p.drawText(QRect(kPadX + 50, kExpY, kContentW - 50 - kResetSize - 6, kExpH),
               Qt::AlignRight | Qt::AlignVCenter, evText(m_ev));

    // 滑条标尺：-3 / 0 / +3 与 0 刻度
    p.setFont(panelFont(10));
    p.setPen(HudStyle::tertiary());
    const int grooveL = kPadX + 5;
    const int grooveR = kCardW - kPadX - 5;
    p.drawText(QRect(grooveL, kScaleY, 40, kScaleH), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("-3"));
    p.drawText(QRect(grooveR - 40, kScaleY, 40, kScaleH), Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("+3"));
    const int centerX = (grooveL + grooveR) / 2;
    p.drawText(QRect(centerX - 20, kScaleY, 40, kScaleH), Qt::AlignCenter, QStringLiteral("0"));
    p.setPen(QPen(HudStyle::tertiary(), 1));
    p.drawLine(QPointF(centerX, kScaleY - 3.0), QPointF(centerX, kScaleY - 0.5));

    // 分隔线 + 自动识别 HDR 元数据开关行（开关子控件画在右侧）
    p.setPen(QPen(HudStyle::hairline(), 1));
    p.drawLine(QPointF(kPadX, kDividerY + 0.5), QPointF(kCardW - kPadX, kDividerY + 0.5));
    p.setFont(panelFont(12));
    p.setPen(HudStyle::text());
    p.drawText(QRect(kPadX, kAutoY, kContentW - 52, kAutoRowH),
               Qt::AlignLeft | Qt::AlignVCenter, tr("自动识别 HDR 元数据"));

    // 底部真实输出状态说明（克制次要文字，超长右省略）
    p.setFont(panelFont(10));
    p.setPen(HudStyle::secondary());
    const QFontMetrics fm(p.font());
    p.drawText(QRect(kPadX, kStatusY, kContentW, kStatusH), Qt::AlignLeft | Qt::AlignVCenter,
               fm.elidedText(statusText(), Qt::ElideRight, kContentW));
}

void HdrPanel::mousePressEvent(QMouseEvent *event)
{
    // 只有卡片内部才算弹层内交互。外部点击必须交回 QWidget 的 Qt::Popup
    // 默认处理：它会关掉弹层并把点击透传给下方控件。此前无条件 accept()
    // 会吞掉图片区点击，弹出层既关不掉又一直占着鼠标/键盘抓取，表现为
    // 整个查看器无响应，只能点桌面让窗口失活后被动收起。
    const QRect cardRect(kMargin, kMargin, kCardW, kPanelH);
    if (!cardRect.contains(event->position().toPoint())) {
        QWidget::mousePressEvent(event);
        return;
    }
    if (event->button() == Qt::LeftButton) {
        const int seg = segmentAt(event->pos());
        if (seg >= 0 && seg != m_mode) {
            m_mode = seg;
            update();
            emit modePicked(m_mode);
        }
    }
    event->accept();
}

void HdrPanel::mouseReleaseEvent(QMouseEvent *event)
{
    const QRect cardRect(kMargin, kMargin, kCardW, kPanelH);
    if (!cardRect.contains(event->position().toPoint())) {
        QWidget::mouseReleaseEvent(event);
        return;
    }
    event->accept();
}

void HdrPanel::mouseDoubleClickEvent(QMouseEvent *event)
{
    const QRect cardRect(kMargin, kMargin, kCardW, kPanelH);
    if (!cardRect.contains(event->position().toPoint())) {
        QWidget::mouseDoubleClickEvent(event);
        return;
    }
    event->accept();
}

void HdrPanel::mouseMoveEvent(QMouseEvent *event)
{
    const int seg = segmentAt(event->pos());
    if (seg != m_hoverSegment) {
        m_hoverSegment = seg;
        update();
    }
    event->accept();
}

void HdrPanel::leaveEvent(QEvent *event)
{
    if (m_hoverSegment != -1) {
        m_hoverSegment = -1;
        update();
    }
    QWidget::leaveEvent(event);
}

bool HdrPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Escape) {
            hide();
            ke->accept();
            return true;   // 焦点在子控件（滑条/开关）时同样只收起弹层并归还焦点
        }
    }
    if (watched == m_slider && event->type() == QEvent::MouseButtonDblClick) {
        resetExposure();
        return true;   // 吃掉双击，别让 QSlider 再跳一次位置
    }
    return QWidget::eventFilter(watched, event);
}

void HdrPanel::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        hide();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void HdrPanel::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    // Qt::Popup 收起后焦点留在这个已隐藏的窗口上；统一发 closed() 让宿主交回画布。
    emit closed();
}
