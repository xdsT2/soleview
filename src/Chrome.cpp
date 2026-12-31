#include "Chrome.h"
#include "ChromeLayoutMath.h"
#include "ChromePaint.h"
#include "Config.h"
#include "LanguageRuntime.h"
#include "UiFont.h"
#include "UiStyle.h"
#include "AppIcon.h"
#include "HudShell.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QFileInfo>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QGraphicsOpacityEffect>
#include <QIcon>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPropertyAnimation>
#include <QStringList>
#include <QTextStream>
#include <QTimer>
#include <QVariantAnimation>
#include <QToolTip>
#include <QWheelEvent>
#include <QWindow>
#include <algorithm>
#include <cmath>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif


namespace Chrome {
namespace {

enum class CaptionGlyph { Minimize, Maximize, Restore, Close };

// 仅两处保留自绘：菜单按钮三横线、窗口按钮（最小化/最大化/还原/关闭）。
// Fluent 精选包没有这两类家族，且窗口按钮属原生窗口外观；两份实现各自唯一，
// 缺口登记在 管理/SoleView-图标系统-20261118/missing-and-custom.csv。
void drawHamburger(QPainter &p, const QRectF &r, const QColor &color)
{
    if (r.isEmpty()) {
        return;
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.translate(r.x(), r.y());
    const qreal s = r.width() / 24.0;
    p.scale(s, s);
    QPen pen(color, 1.55 / qMax(0.01, s), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.drawLine(QPointF(4, 7), QPointF(20, 7));
    p.drawLine(QPointF(4, 12), QPointF(20, 12));
    p.drawLine(QPointF(4, 17), QPointF(20, 17));
    p.restore();
}

void drawCaptionGlyph(QPainter &p, CaptionGlyph glyph, const QRectF &r, const QColor &color)
{
    if (r.isEmpty()) {
        return;
    }
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.translate(r.x(), r.y());
    const qreal s = qMin(r.width(), r.height()) / 24.0;
    p.scale(s, s);
    QPen pen(color, 1.15 / qMax(0.01, s), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    switch (glyph) {
    case CaptionGlyph::Minimize:
        p.drawLine(QPointF(5, 12), QPointF(19, 12));
        break;
    case CaptionGlyph::Maximize:
        p.drawRoundedRect(QRectF(5, 5, 14, 14), 1, 1);
        break;
    case CaptionGlyph::Restore:
        // 已最大化：两层方框（后层只留右上两笔），与最小化/关闭同一线宽。
        p.drawRoundedRect(QRectF(4, 8, 12, 12), 1, 1);
        p.drawLine(QPointF(8, 8), QPointF(8, 4));
        p.drawLine(QPointF(8, 4), QPointF(20, 4));
        p.drawLine(QPointF(20, 4), QPointF(20, 16));
        p.drawLine(QPointF(20, 16), QPointF(16, 16));
        break;
    case CaptionGlyph::Close:
        p.drawLine(QPointF(6, 6), QPointF(18, 18));
        p.drawLine(QPointF(18, 6), QPointF(6, 18));
        break;
    }
    p.restore();
}


// ---------------------------------------------------------------------------
// 按钮状态画刷（标题栏 / 命令栏 / 底部胶囊共用，交接单 §7「控件状态」）
// 全部只画，不动几何：按压缩放通过 painter 变换完成，rect 本身永远不变。
// ---------------------------------------------------------------------------

// 状态底色统一取自全局反馈套系 UiStyle::feedback（hover/press/plate），不再本地维护兜底色对。

constexpr int kHoverMs = 80;               // Hover 淡入
constexpr int kPressMs = 65;               // 按下压暗
constexpr int kReleaseMs = 100;            // 松开恢复（无弹簧、无回弹）
constexpr int kCheckedMs = 120;            // 锁定/选中态切换
constexpr int kTickMs = 16;

// ---- Tooltip（交接单 §7「文字提示」）----
constexpr int kTipDelayMs = 400;  // 悬停多久出现
constexpr int kTipPadW = 24;      // 估算宽度：QSS 左右 padding 8+8 + 边框
constexpr int kTipPadH = 16;      // 估算高度：上下 padding 6+6 + 边框
constexpr int kTipEdge = 8;       // 距窗口左右最小留白
constexpr int kTipSlack = 16;     // 预留 Qt 显示时自带的偏移，保证不越出窗口

qreal stepToward(qreal cur, qreal target, qreal dt, int durationMs)
{
    if (durationMs <= 0) {
        return target;
    }
    const qreal d = dt / static_cast<qreal>(durationMs);
    return (target > cur) ? qMin(target, cur + d) : qMax(target, cur - d);
}

} // namespace

// ===========================================================================
// 按钮状态动画器（三个铬件共用）
// ===========================================================================

bool reducedMotion()
{
    static const bool reduced = []() -> bool {
        QByteArray env = qgetenv("SOLEVIEW_REDUCE_MOTION").trimmed().toLower();
        if (env.isEmpty()) {
            env = qgetenv("QUIKVIEW_REDUCE_MOTION").trimmed().toLower();
        }
        if (!env.isEmpty()) {
            return !(env == "0" || env == "false" || env == "off");
        }
#ifdef Q_OS_WIN
        BOOL animations = TRUE;
        if (::SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0)) {
            return animations == FALSE;
        }
#endif
        return false;
    }();
    return reduced;
}

ButtonFeedback::ButtonFeedback(QObject *parent)
    : QObject(parent)
{
    m_timer = new QTimer(this);
    m_timer->setTimerType(Qt::PreciseTimer);
    m_timer->setInterval(kTickMs);
    connect(m_timer, &QTimer::timeout, this, &ButtonFeedback::tick);
}

void ButtonFeedback::setHover(int index)
{
    if (m_hover == index) {
        return;
    }
    m_hover = index;
    if (index >= 0 && !m_vals.contains(index)) {
        m_vals.insert(index, BtnVisual());
    }
    start();
}

void ButtonFeedback::setPressed(int index)
{
    if (m_pressed == index) {
        return;
    }
    m_pressed = index;
    if (index >= 0 && !m_vals.contains(index)) {
        m_vals.insert(index, BtnVisual());
    }
    start();
}

void ButtonFeedback::setChecked(int index, bool on)
{
    if (index < 0) {
        return;
    }
    if (m_checked.contains(index) == on) {
        // 状态未变；但按钮列表可能重排过，保证插值条目存在。
        if (!m_vals.contains(index)) {
            m_vals.insert(index, BtnVisual());
        }
        return;
    }
    if (on) {
        m_checked.insert(index);
    } else {
        m_checked.remove(index);
    }
    if (!m_vals.contains(index)) {
        m_vals.insert(index, BtnVisual());
    }
    start();
}

void ButtonFeedback::reset()
{
    m_hover = -1;
    m_pressed = -1;
    if (m_timer->isActive()) {
        m_timer->stop();
    }
    snap();
}

BtnVisual ButtonFeedback::visual(int index) const
{
    return m_vals.value(index);
}

void ButtonFeedback::start()
{
    if (reducedMotion()) {
        snap();
        return;
    }
    if (!m_timer->isActive()) {
        m_clock.restart();
        m_timer->start();
    }
}

// 减少动画：直接落到终态，仍然保留背景色反馈
void ButtonFeedback::snap()
{
    m_vals.clear();
    if (m_hover >= 0) {
        m_vals[m_hover].hover = 1.0;
    }
    if (m_pressed >= 0) {
        m_vals[m_pressed].hover = 1.0;
        m_vals[m_pressed].press = 1.0;
    }
    for (int idx : std::as_const(m_checked)) {
        m_vals[idx].checked = 1.0;
    }
    emit changed();
}

void ButtonFeedback::tick()
{
    const qreal dt = static_cast<qreal>(qMax<qint64>(1, m_clock.restart()));
    bool busy = false;
    for (auto it = m_vals.begin(); it != m_vals.end();) {
        BtnVisual &v = it.value();
        const qreal hoverTarget = (it.key() == m_hover) ? 1.0 : 0.0;
        const qreal pressTarget = (it.key() == m_pressed) ? 1.0 : 0.0;
        const qreal checkedTarget = m_checked.contains(it.key()) ? 1.0 : 0.0;
        v.hover = stepToward(v.hover, hoverTarget, dt, kHoverMs);
        // 按下与松开各用各的时长：65ms 压暗、100ms 恢复。
        v.press = stepToward(v.press, pressTarget, dt,
                             pressTarget > v.press ? kPressMs : kReleaseMs);
        v.checked = stepToward(v.checked, checkedTarget, dt, kCheckedMs);

        const bool settled = qFuzzyCompare(v.hover + 1.0, hoverTarget + 1.0)
                          && qFuzzyCompare(v.press + 1.0, pressTarget + 1.0)
                          && qFuzzyCompare(v.checked + 1.0, checkedTarget + 1.0);
        if (settled && hoverTarget == 0.0 && pressTarget == 0.0 && checkedTarget == 0.0) {
            it = m_vals.erase(it);
            continue;
        }
        if (!settled) {
            busy = true;
        }
        ++it;
    }
    emit changed();
    if (!busy) {
        m_timer->stop();
    }
}

// ===========================================================================
// Tooltip 提示器（三个铬件共用）
// ===========================================================================

TooltipHint::TooltipHint(QWidget *host)
    : QObject(host)
    , m_host(host)
{
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, &TooltipHint::reveal);
}

void TooltipHint::hover(const QString &text, const QPoint &anchorGlobal, bool immediate)
{
    // 「不显示鼠标悬浮工具提示」总开关（键 config/view/show_tooltip，默认显示）：
    // 关闭时既不排队也不留旧提示，切换后下一次悬停立即生效，无需重启。
    if (!Config::instance().showTooltip()) {
        hideNow();
        return;
    }
    if (text.isEmpty()) {
        hideNow();
        return;
    }
    if (immediate) {
        if (!m_shown || m_text != text) {
            m_timer->stop();
            m_text = text;
            m_anchor = anchorGlobal;
            reveal();
        }
        return;
    }
    if (text == m_text) {
        if (m_shown) {
            return;                  // 同一目标继续悬停：不重排、不闪烁
        }
        if (m_timer->isActive()) {
            m_anchor = anchorGlobal; // 计时中只跟随指针
            return;
        }
    }
    if (m_shown) {
        m_shown = false;
        QToolTip::hideText();
    }
    m_text = text;
    m_anchor = anchorGlobal;
    m_timer->start(kTipDelayMs);
}

void TooltipHint::hideNow()
{
    m_timer->stop();
    m_text.clear();
    if (m_shown) {
        m_shown = false;
        QToolTip::hideText();
    }
}

void TooltipHint::reveal()
{
    if (!m_host || m_text.isEmpty()) {
        return;
    }
    const QFontMetrics fm(QToolTip::font());
    const int tipW = fm.horizontalAdvance(m_text) + kTipPadW;
    const int tipH = fm.height() + kTipPadH;

    // 默认在锚点下方、贴住铬件本体；Qt 显示时还会再加一点自身偏移，夹紧时预留 kTipSlack。
    const QRect hostRect(m_host->mapToGlobal(QPoint(0, 0)), m_host->size());
    QPoint pos(m_anchor.x() - tipW / 2, hostRect.bottom() + 8);
    if (QWidget *win = m_host->window()) {
        const QRect frame = win->frameGeometry();
        // 下方放不下就翻到铬件上方（胶囊贴窗口下缘时必然走这一支）
        if (pos.y() + tipH + kTipSlack > frame.bottom()) {
            pos.ry() = hostRect.top() - tipH - 8;
        }
        // 夹在窗口内：左右各留 8px、上下各留 4px，保证不越出窗口
        const int leftMin = frame.left() + kTipEdge;
        const int leftMax = qMax(leftMin, frame.right() - tipW - kTipEdge - kTipSlack);
        const int topMin = frame.top() + 4;
        const int topMax = qMax(topMin, frame.bottom() - tipH - 4 - kTipSlack);
        pos.setX(qBound(leftMin, pos.x(), leftMax));
        pos.setY(qBound(topMin, pos.y(), topMax));
    }
    m_shown = true;
    QToolTip::showText(pos, m_text, m_host);
}

// ===========================================================================
// 皮肤贴图兼容接口（旧布局代码仍可能引用）
// ===========================================================================

// 当前界面语言的铬件字体族栈（#57 取证用：验收探针与单测都看这一份）。
QStringList uiFontFamilies()
{
    return UiFont::familiesFor(LangRuntime::Manager::instance().effectiveCode());
}

QString skinDir()
{
    const QString base = QCoreApplication::applicationDirPath();
    const QString dirs[] = {
        base + QStringLiteral("/../resources/skin"),
        base + QStringLiteral("/../../resources/skin"),
        base + QStringLiteral("/resources/skin"),
        QStringLiteral("resources/skin"),
    };
    for (const QString &d : dirs) {
        if (QFileInfo::exists(d + QStringLiteral("/static_controlpanel.png"))) {
            return d;
        }
    }
    return QStringLiteral("resources/skin");
}

QPixmap skinPixmap(const QString &name)
{
    return QPixmap(skinDir() + QLatin1Char('/') + name);
}

QPixmap skinFrame(const QString &name, int idx)
{
    const QPixmap all = skinPixmap(name);
    if (all.isNull()) {
        return QPixmap();
    }
    const int frames = qMax(1, all.width() / qMax(1, all.height()));
    const int fw = all.width() / frames;
    return all.copy(idx * fw, 0, fw, all.height());
}

// ===========================================================================
// 顶部单行工具栏（38px）
// ===========================================================================

namespace {

// #115 顶栏 Apple HIG 融合尺寸（对齐 20261216 原型 .sv-topbar / .sv-tb-*）：
// 38px 高、左侧品牌 24 盒 + 19 图标、文字按钮高 26 圆角 6、右侧工具 28×26、
// Win 融合窗控 40px（窄档 34px）。
constexpr int kTopH = ChromeLayoutMath::kTopBarHeight;
constexpr int kTopTextH = 26;
constexpr int kTopIconW = 28;
constexpr int kTopWinBtn = 40;
constexpr int kTopWinBtnNarrow = 34;
constexpr int kTopMargin = 10;
constexpr int kTopBrandW = 24;
constexpr int kTopBrandIcon = 19;
constexpr int kTopGap = 2;
constexpr int kTopTextPadX = 8;
constexpr int kTopIconPx = 15;
constexpr int kTopIconTextGap = 5;
constexpr int kTopHdrPadX = 7;
constexpr int kTopLayersLabelId = 2;

int topTextWidth(const QString &text)
{
    return QFontMetrics(uiFont(12, QFont::Medium)).horizontalAdvance(text);
}

int topHdrWidth()
{
    return 2 * kTopHdrPadX
           + QFontMetrics(uiFont(11, QFont::DemiBold)).horizontalAdvance(QObject::tr("HDR"));
}

// 图标+文字按钮的自然宽度；纯图标态 28×26（窄档折叠文字只留图标）。
int topButtonWidth(const QString &label, bool withLabel)
{
    if (!withLabel || label.isEmpty()) {
        return kTopIconW;
    }
    return 2 * kTopTextPadX + kTopIconPx + kTopIconTextGap + topTextWidth(label);
}

QString topActionLabel(int id)
{
    switch (id) {
    case 0: return QObject::tr("打开");
    case 1: return QObject::tr("浏览");
    case 2: return QObject::tr("图层");
    default: break;
    }
    return QString();
}

} // namespace

TopBar::TopBar(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setFixedHeight(kTopH);
    // 半透明毛玻璃表面需要与父级画布混合，不能声明不透明绘制。
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(tr("顶部工具栏"));
    setAccessibleDescription(tr("打开、浏览、幻灯片、书签、编辑、复制到、图层、锁定顶栏、图片置顶与三横菜单"));
    m_feedback = new ButtonFeedback(this);
    connect(m_feedback, &ButtonFeedback::changed, this, [this]() { update(); });
    m_tip = new TooltipHint(this);
}

void TopBar::setTitle(const QString &title)
{
    if (m_title == title) {
        return;
    }
    m_title = title;
    update();
}

void TopBar::setOverlayBackground(bool on)
{
    // 兼容旧调用：总览 / 空态切换实底。统一收口到 setSolidBackground。
    setSolidBackground(on);
}

void TopBar::setSolidBackground(bool solid)
{
    if (m_solidBackground == solid && m_overlayBackground == solid) {
        return;
    }
    m_solidBackground = solid;
    m_overlayBackground = solid;
    update();
}

void TopBar::setTopLocked(bool locked)
{
    if (m_topLocked == locked) {
        return;
    }
    m_topLocked = locked;
    update();
}

void TopBar::setPinned(bool pinned)
{
    if (m_pinned == pinned) {
        return;
    }
    m_pinned = pinned;
    update();
}

void TopBar::setLayerButtonVisible(bool visible)
{
    if (m_showLayers == visible) {
        return;
    }
    m_showLayers = visible;
    m_hover = m_press = m_focus = -1;
    m_feedback->setHover(-1);
    m_feedback->setPressed(-1);
    m_tip->hideNow();
    update();
}

void TopBar::setLayerState(bool available, bool open)
{
    if (m_layersAvailable == available && m_layersOpen == open) {
        return;
    }
    m_layersAvailable = available;
    m_layersOpen = open;
    update();
}

void TopBar::setOpenPickerActive(bool active)
{
    if (m_openPickerActive == active) {
        return;
    }
    m_openPickerActive = active;
    update();
}

void TopBar::setBrowseActive(bool active)
{
    if (m_browseActive == active) {
        return;
    }
    m_browseActive = active;
    update();
}

void TopBar::setHdrActive(bool active)
{
    if (m_hdrActive == active) {
        return;
    }
    m_hdrActive = active;
    update();
}

QRect TopBar::openButtonRect() const
{
    const QVector<Btn> list = buttons();
    for (const Btn &b : list) {
        if (b.action == Action::Open) {
            return b.rect;
        }
    }
    return QRect();
}

QRect TopBar::hdrButtonRect() const
{
    const QVector<Btn> list = buttons();
    for (const Btn &b : list) {
        if (b.action == Action::Hdr) {
            return b.rect;
        }
    }
    return QRect();
}

int TopBar::idForAction(Action action)
{
    switch (action) {
    case Action::Open: return 0;
    case Action::Browse: return 1;
    case Action::Layers: return 2;
    case Action::TopLock: return 3;
    case Action::Pin: return 4;
    case Action::Menu: return 5;
    case Action::Minimize: return 6;
    case Action::Maximize: return 7;
    case Action::Close: return 8;
    default: break;
    }
    return -1;
}

TopBar::Action TopBar::actionForId(int id)
{
    switch (id) {
    case 0: return Action::Open;
    case 1: return Action::Browse;
    case 2: return Action::Layers;
    case 3: return Action::TopLock;
    case 4: return Action::Pin;
    case 5: return Action::Menu;
    case 6: return Action::Minimize;
    case 7: return Action::Maximize;
    case 8: return Action::Close;
    default: break;
    }
    return Action::None;
}

// 单行布局。分阶段收窄（与标注同序）：
//   0 全文字 + 文件名 140 ｜ 1 文件名归零 ｜ 2 浏览收成图标
//   3 图层 ｜ 4 顶栏锁 ｜ 5 置顶 ｜ 6 浏览
// 最后始终保留打开、三横菜单和 Windows 三按钮。
// 2026-11-22 顶栏入口精简：书签 / 幻灯片放映 / 编辑 / 复制到四个快捷入口已移除，
// 不再为它们留槽、也不迁入任何溢出列表；腾出的中段全部交给文件名。
QVector<TopBar::Btn> TopBar::buttons() const
{
    struct Plan {
        bool labels = true;      // 打开 / 浏览 / 图层是否显示文字
        int filenameMin = 0;     // 文件名最少保留宽度（0 = 可完全收起）
        bool browse = true;
        bool hdr = true;
        bool layers = true;
        bool topLock = true;
        bool pin = true;
    };

    const int w = width();
    const bool narrow = w <= ChromeLayoutMath::kTopNarrowBreakpoint;
    const int winW = narrow ? kTopWinBtnNarrow : kTopWinBtn;

    auto toolsWidth = [&](const Plan &p) {
        int tw = kTopIconW;   // 三横菜单常驻
        if (p.pin) tw += kTopGap + kTopIconW;
        if (p.topLock) tw += kTopGap + kTopIconW;
        return tw;
    };
    auto leftWidth = [&](const Plan &p) {
        int lw = kTopMargin + kTopBrandW + 4;
        lw += topButtonWidth(topActionLabel(0), p.labels) + kTopGap;
        if (p.browse) lw += topButtonWidth(topActionLabel(1), p.labels) + kTopGap;
        if (p.hdr) lw += topHdrWidth() + kTopGap;
        if (p.layers) lw += topButtonWidth(topActionLabel(2), p.labels) + kTopGap;
        return lw;
    };
    auto requiredFor = [&](const Plan &p) {
        const int rightW = 3 * winW + 4 + toolsWidth(p);
        const int fnW = p.filenameMin > 0 ? p.filenameMin + 16 : 0;
        return leftWidth(p) + fnW + rightW + 12;
    };
    auto makePlan = [&](int stage) {
        Plan p;
        // 窄档（≤540）直接折叠文字，只留图标；宽/中档先按文字排，挤不下再逐级折叠。
        p.labels = !narrow && stage < 2;
        p.filenameMin = (stage == 0 && !narrow) ? 120 : 0;
        p.layers = m_showLayers && stage < 3;
        p.topLock = stage < 4;
        p.pin = stage < 5;
        p.hdr = stage < 6;
        p.browse = stage < 7;
        return p;
    };

    Plan plan;
    bool fitted = false;
    const int firstStage = narrow ? 2 : 0;
    for (int stage = firstStage; stage <= 7; ++stage) {
        plan = makePlan(stage);
        if (requiredFor(plan) <= w) {
            fitted = true;
            break;
        }
    }
    if (!fitted) {
        plan = makePlan(7);
    }

    QVector<Btn> out;
    m_hiddenIds.clear();
    m_filenameRect = QRect();

    const int h = height() > 0 ? height() : kTopH;
    const int y = (h - kTopTextH) / 2;

    // —— 左组：品牌图标 → 打开 → 浏览 → HDR → 图层 → 文件名 ——
    int x = kTopMargin + kTopBrandW + 4;

    const int openW = topButtonWidth(topActionLabel(0), plan.labels);
    out.append(Btn{ Action::Open, QRect(x, y, openW, kTopTextH), topActionLabel(0),
                    !plan.labels, false, false });
    x += openW + kTopGap;

    if (plan.browse) {
        const int browseW = topButtonWidth(topActionLabel(1), plan.labels);
        out.append(Btn{ Action::Browse, QRect(x, y, browseW, kTopTextH), topActionLabel(1),
                        !plan.labels, false, false });
        x += browseW + kTopGap;
    } else {
        m_hiddenIds.append(1);
    }

    if (plan.hdr) {
        const int hdrW = topHdrWidth();
        out.append(Btn{ Action::Hdr, QRect(x, y, hdrW, kTopTextH), QObject::tr("HDR"),
                        false, false, false });
        x += hdrW + kTopGap;
    } else {
        m_hiddenIds.append(9);
    }

    if (plan.layers) {
        const int layersW = topButtonWidth(topActionLabel(2), plan.labels);
        out.append(Btn{ Action::Layers, QRect(x, y, layersW, kTopTextH), topActionLabel(2),
                        !plan.labels, false, !m_layersAvailable });
        x += layersW + kTopGap;
    } else if (m_showLayers) {
        m_hiddenIds.append(kTopLayersLabelId);
    }
    const int leftEnd = x;

    // —— 右组：顶栏锁 / 置顶 / 三横菜单 → Win 融合窗控 ———
    const int winEdge = w - 3 * winW;
    int rx = winEdge - 4;
    const int menuX = rx - kTopIconW;
    out.append(Btn{ Action::Menu, QRect(menuX, y, kTopIconW, kTopTextH), QString(), true, false, false });
    rx = menuX;
    if (plan.pin) {
        rx -= kTopGap + kTopIconW;
        out.append(Btn{ Action::Pin, QRect(rx, y, kTopIconW, kTopTextH), QString(), true, false, false });
    } else {
        m_hiddenIds.append(4);
    }
    if (plan.topLock) {
        rx -= kTopGap + kTopIconW;
        out.append(Btn{ Action::TopLock, QRect(rx, y, kTopIconW, kTopTextH), QString(), true, false, false });
    } else {
        m_hiddenIds.append(3);
    }
    const int rightStart = rx;

    // 文件名：低调左对齐、次要前景色；放不下时先省略再整段隐藏。
    const int fnLeft = leftEnd + 8;
    const int fnRight = qMax(fnLeft, rightStart - 12);
    const int fnW = fnRight - fnLeft;
    m_filenameRect = fnW >= 32 ? QRect(fnLeft, 0, fnW, h) : QRect();

    for (int i = 0; i < 3; ++i) {
        const QRect r(w - (3 - i) * winW, 0, winW, h);
        const Action a = i == 0 ? Action::Minimize : (i == 1 ? Action::Maximize : Action::Close);
        out.append(Btn{ a, r, QString(), true, false, false });
    }

    return out;
}

QVector<int> TopBar::hiddenActionIds() const
{
    buttons();
    return m_hiddenIds;
}

// 验收探针：把「实际参与命中/绘制」的按钮与文件名块原样落文本，
// 四入口移除后据此逐项核对没有残槽、文件名确实接手中段空间。
QString TopBar::layoutDump() const
{
    const QVector<Btn> list = buttons();
    QString out;
    out += QStringLiteral("width=%1 height=%2 buttons=%3 filename=%4,%5,%6,%7\n")
               .arg(width())
               .arg(height())
               .arg(list.size())
               .arg(m_filenameRect.x())
               .arg(m_filenameRect.y())
               .arg(m_filenameRect.width())
               .arg(m_filenameRect.height());
    for (const Btn &b : list) {
        out += QStringLiteral("id=%1 tip=%2 rect=%3,%4,%5,%6 iconOnly=%7 caret=%8\n")
                   .arg(idForAction(b.action))
                   .arg(tipText(b.action))
                   .arg(b.rect.x())
                   .arg(b.rect.y())
                   .arg(b.rect.width())
                   .arg(b.rect.height())
                   .arg(b.iconOnly ? 1 : 0)
                   .arg(b.caret ? 1 : 0);
    }
    return out;
}

QPoint TopBar::actionAnchorGlobal(int id) const
{
    const QVector<Btn> list = buttons();
    const Action want = actionForId(id);
    for (const Btn &b : list) {
        if (b.action == want) {
            return mapToGlobal(b.rect.center());
        }
    }
    return mapToGlobal(QPoint(width() - 3 * kTopWinBtn - 6 - kTopIconW / 2, height() / 2));
}

QPoint TopBar::menuAnchorGlobal() const
{
    return actionAnchorGlobal(5);
}

QPoint TopBar::closeAnchorGlobal() const
{
    return actionAnchorGlobal(8);
}

void TopBar::probeHover(int id)
{
    const QVector<Btn> list = buttons();
    const Action want = actionForId(id);
    int index = -1;
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].action == want) {
            index = i;
            break;
        }
    }
    m_hover = index;
    m_feedback->setHover(index);
    // 探针也模拟「悬停够久」：把 tooltip 一起亮出来，截图才能取证。
    if (index >= 0 && index < list.size()) {
        m_tip->hover(tipText(list[index].action),
                     mapToGlobal(list[index].rect.center()));
    }
    update();
}

void TopBar::probePress(int id)
{
    const QVector<Btn> list = buttons();
    const Action want = actionForId(id);
    int index = -1;
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].action == want) {
            index = i;
            break;
        }
    }
    m_press = index;
    m_feedback->setPressed(index);
    update();
}

int TopBar::hitTest(const QPoint &pos) const
{
    const QVector<Btn> list = buttons();
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].rect.contains(pos)) {
            return i;
        }
    }
    return -1;
}

QString TopBar::tipText(Action action) const
{
    switch (action) {
    case Action::Open: return tr("打开");
    case Action::Browse: return tr("浏览");
    case Action::Hdr: return tr("HDR 显示与曝光");
    case Action::Layers:
        return m_layersAvailable ? (m_layersOpen ? tr("隐藏 PSD 图层") : tr("PSD 图层"))
                                 : tr("PSD 图层（当前图片没有可用图层）");
    case Action::TopLock: return tr("保持顶部工具栏显示");
    case Action::Pin: return tr("图片窗口置顶");
    case Action::Menu: return tr("菜单");
    case Action::Minimize: return tr("最小化");
    case Action::Maximize: return (window() && window()->isMaximized()) ? tr("还原") : tr("最大化");
    case Action::Close: return tr("关闭");
    default: break;
    }
    return QString();
}

void TopBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const bool light = UiStyle::isLight();

    // #115：Unified Apple Vibrancy + Win 融合窗框。
    // 单图 = 半透毛玻璃（深 0.74 / 浅 0.80）；总览 / 空态 = 实底（0.94 / 0.95）；
    // 底部统一 1px 发丝线。
    const bool solid = m_solidBackground || m_overlayBackground;
    p.fillRect(rect(), solid ? HIG::topbarSolid(light) : HIG::topbarBg(light));
    p.setPen(QPen(HIG::hairline(light), 1));
    p.drawLine(QPointF(0, height() - 0.5), QPointF(width(), height() - 0.5));

    // 真实 SoleView 品牌图标（取 exe / 任务栏同一份资源）。
    const QRectF brandBox(kTopMargin, (height() - kTopBrandW) / 2.0, kTopBrandW, kTopBrandW);
    const QRectF logo(brandBox.center().x() - kTopBrandIcon / 2.0,
                      brandBox.center().y() - kTopBrandIcon / 2.0,
                      kTopBrandIcon, kTopBrandIcon);
    {
        static const QIcon brand(QStringLiteral(":/soleview.ico"));
        const QPixmap pm = brand.pixmap(QSize(kTopBrandIcon, kTopBrandIcon), devicePixelRatioF());
        if (!pm.isNull()) {
            p.drawPixmap(logo, pm, QRectF(pm.rect()));
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(HIG::accent(light));
            p.drawRoundedRect(logo, 5, 5);
            const QPointF c = logo.center();
            const qreal r = logo.width() * 0.26;
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(Qt::white, qMax(1.2, logo.width() * 0.10)));
            p.drawEllipse(c, r, r);
            p.drawLine(QPointF(c.x() + r * 0.72, c.y() + r * 0.72),
                       QPointF(c.x() + r * 1.30, c.y() + r * 1.30));
        }
    }

    const QVector<Btn> list = buttons();

    // 文件名：低调左对齐、次要前景色、12.5px（取 12 逻辑像素）。
    if (m_filenameRect.width() > 2) {
        const QFont f = uiFont(12, QFont::Normal);
        p.setFont(f);
        p.setPen(HIG::fg2(light));
        const QString elided = QFontMetrics(f).elidedText(m_title, Qt::ElideMiddle,
                                                         m_filenameRect.width());
        p.drawText(m_filenameRect, Qt::AlignVCenter | Qt::AlignLeft, elided);
    }

    for (int i = 0; i < list.size(); ++i) {
        const Btn &b = list.at(i);
        const bool isCaption = (b.action == Action::Minimize || b.action == Action::Maximize
                                || b.action == Action::Close);
        const bool isHdr = (b.action == Action::Hdr);
        const bool isTool = (b.action == Action::TopLock || b.action == Action::Pin
                             || b.action == Action::Menu);

        BtnState st;
        st.hover = (m_hover == i);
        st.pressed = (m_press == i);
        st.focus = (m_keyboardFocus && m_focus == i);
        st.disabled = b.disabled;
        st.danger = (b.action == Action::Close);
        st.checked = (b.action == Action::Pin && m_pinned)
                     || (b.action == Action::Layers && m_layersOpen)
                     || (b.action == Action::Open && m_openPickerActive)
                     || (b.action == Action::Browse && m_browseActive)
                     || (b.action == Action::Hdr && m_hdrActive)
                     || (b.action == Action::TopLock && m_topLocked);

        BtnVisual v = m_feedback->visual(i);
        ButtonPalette pal;
        pal.radius = isCaption ? 0 : 6;
        pal.hover = HIG::hover(light);
        pal.press = HIG::press(light);
        pal.ink = isTool || isHdr ? HIG::fg2(light) : HIG::fg(light);
        pal.checkedBg = HIG::accentSoft(light);
        pal.checkedBorder = QColor(0, 0, 0, 0);
        pal.checkedInk = HIG::accentHi(light);

        if (b.action == Action::Close) {
            pal.hover = QColor(QStringLiteral("#E81123"));
            pal.press = QColor(QStringLiteral("#C50F1F"));
            pal.ink = (st.hover || st.pressed) ? QColor(Qt::white) : HIG::fg2(light);
        } else if (b.action == Action::Minimize || b.action == Action::Maximize) {
            pal.ink = (st.hover || st.pressed) ? HIG::fg(light) : HIG::fg2(light);
        }

        const QRectF visual = QRectF(b.rect);
        beginButton(p, visual, st, v, pal);
        QColor drawInk = buttonInk(st, pal);
        if (!st.checked && !st.danger && (st.hover || st.pressed)) {
            drawInk = HIG::fg(light);
        }

        const QPointF center = b.rect.center();
        const qreal iconS = (isCaption ? 12.0 : (isTool ? 15.5 : 15.0)) * (1.0 - 0.02 * v.press);
        const QRectF icon(center.x() - iconS / 2, center.y() - iconS / 2, iconS, iconS);
        const AppIcon::Style iconStyle = (st.pressed && !st.disabled)
                                             ? AppIcon::Style::Filled
                                             : AppIcon::Style::Regular;
        QRectF textIcon = icon;
        if (!b.iconOnly && !isHdr && !isCaption) {
            textIcon = QRectF(b.rect.x() + kTopTextPadX, center.y() - iconS / 2, iconS, iconS);
        }

        switch (b.action) {
        case Action::Open:
            drawIcon(p, "folder-open", textIcon, drawInk,
                     (m_openPickerActive || st.pressed) ? AppIcon::Style::Filled
                                                        : AppIcon::Style::Regular);
            break;
        case Action::Browse: drawIcon(p, "apps", textIcon, drawInk, iconStyle); break;
        case Action::Layers:
            drawIcon(p, "stack", textIcon, drawInk,
                     (m_layersOpen || st.pressed) ? AppIcon::Style::Filled
                                                  : AppIcon::Style::Regular);
            break;
        case Action::TopLock:
            drawIcon(p, m_topLocked ? "lock-closed" : "lock-open", icon, drawInk,
                     (m_topLocked || st.pressed) ? AppIcon::Style::Filled
                                                 : AppIcon::Style::Regular);
            break;
        case Action::Pin:
            drawIcon(p, "pin", icon, drawInk,
                     (m_pinned || st.pressed) ? AppIcon::Style::Filled
                                              : AppIcon::Style::Regular);
            break;
        case Action::Menu:
            drawHamburger(p, QRectF(center.x() - 8, center.y() - 8, 16, 16), drawInk);
            break;
        case Action::Minimize:
            drawCaptionGlyph(p, CaptionGlyph::Minimize,
                             QRectF(center.x() - 6, center.y() - 6, 12, 12), pal.ink);
            break;
        case Action::Maximize:
            drawCaptionGlyph(p, window() && window()->isMaximized() ? CaptionGlyph::Restore
                                                                   : CaptionGlyph::Maximize,
                             QRectF(center.x() - 6, center.y() - 6, 12, 12), pal.ink);
            break;
        case Action::Close:
            drawCaptionGlyph(p, CaptionGlyph::Close,
                             QRectF(center.x() - 6, center.y() - 6, 12, 12), pal.ink);
            break;
        default: break;
        }

        if (isHdr) {
            QFont f = uiFont(11, QFont::DemiBold);
            f.setLetterSpacing(QFont::AbsoluteSpacing, 0.35);
            p.setFont(f);
            p.setPen(drawInk);
            p.drawText(b.rect, Qt::AlignCenter, b.label);
        } else if (!b.iconOnly && !b.label.isEmpty()) {
            const QFont f = uiFont(12, QFont::Medium);
            p.setFont(f);
            p.setPen(drawInk);
            const int textX = b.rect.x() + kTopTextPadX + kTopIconPx + kTopIconTextGap;
            const QRect textRect(textX, b.rect.y(), b.rect.right() - textX - kTopTextPadX + 1,
                                 b.rect.height());
            p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, b.label);
            if (b.caret) {
                drawIcon(p, "chevron-down",
                         QRectF(b.rect.right() - 16, center.y() - 5, 10, 10), drawInk);
            }
        }
        endButton(p);
    }
}

void TopBar::activate(Action action, const QPoint &globalPos)
{
    switch (action) {
    case Action::Open: emit openClicked(); break;
    case Action::Browse: emit browseMenuRequested(globalPos); break;
    case Action::Hdr: emit hdrClicked(); break;
    case Action::Layers:
        if (m_layersAvailable) {
            emit layersClicked();
        }
        break;
    case Action::TopLock: emit topLockToggled(); break;
    case Action::Pin: emit pinToggled(); break;
    case Action::Menu: emit menuRequested(globalPos); break;
    case Action::Minimize: emit minimizeClicked(); break;
    case Action::Maximize: emit maximizeClicked(); break;
    case Action::Close: emit closeClicked(); break;
    default: break;
    }
}

void TopBar::moveFocus(int step)
{
    const int n = buttons().size();
    if (n <= 0) {
        return;
    }
    int next = (m_focus < 0) ? (step > 0 ? 0 : n - 1) : m_focus + step;
    if (next < 0 || next >= n) {
        m_focus = -1;
        m_keyboardFocus = false;
        m_feedback->setHover(-1);
        update();
        focusNextPrevChild(step > 0);
        return;
    }
    m_focus = next;
    m_feedback->setHover(next);
    update();
}

void TopBar::mousePressEvent(QMouseEvent *e)
{
    m_tip->hideNow();
    if (e->button() == Qt::LeftButton) {
        if (m_keyboardFocus) {
            m_keyboardFocus = false;
            m_focus = -1;
        }
        m_press = hitTest(e->pos());
        m_feedback->setPressed(m_press);
        update();
        if (m_press >= 0) {
            return;
        }
        if (window() && window()->windowHandle()) {
            window()->windowHandle()->startSystemMove();
        }
        return;
    }
    QWidget::mousePressEvent(e);
}

void TopBar::mouseReleaseEvent(QMouseEvent *e)
{
    const int i = m_press;
    m_press = -1;
    m_feedback->setPressed(-1);
    update();
    if (e->button() != Qt::LeftButton || i < 0 || i != hitTest(e->pos())) {
        QWidget::mouseReleaseEvent(e);
        return;
    }
    const QVector<Btn> list = buttons();
    if (i < list.size()) {
        activate(list[i].action, e->globalPosition().toPoint());
    }
    QWidget::mouseReleaseEvent(e);
}

void TopBar::mouseMoveEvent(QMouseEvent *e)
{
    m_hover = hitTest(e->pos());
    m_feedback->setHover(m_hover);
    setPointerCursor(this, m_hover >= 0);
    if (e->buttons() != Qt::NoButton) {
        m_tip->hideNow();
    } else if (m_hover >= 0) {
        const Btn &b = buttons().at(m_hover);
        const QPoint anchor = (b.action == Action::TopLock || b.action == Action::Pin)
                                  ? mapToGlobal(b.rect.center())
                                  : e->globalPosition().toPoint();
        m_tip->hover(tipText(b.action), anchor);
    } else {
        m_tip->hideNow();
    }
    update();
    QWidget::mouseMoveEvent(e);
}

void TopBar::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton && hitTest(e->pos()) < 0) {
        emit maximizeClicked();
    }
    QWidget::mouseDoubleClickEvent(e);
}

void TopBar::contextMenuEvent(QContextMenuEvent *e)
{
    emit systemMenuRequested(e->globalPos());
    e->accept();
}

// 探针：在标题栏中部合成一次右键菜单请求，走的是与 contextMenuEvent 完全
// 相同的信号与锚点，验收「标题栏右键」入口（第 3 批两个入口之一）。
void TopBar::probeSystemMenu()
{
    emit systemMenuRequested(mapToGlobal(QPoint(width() / 2, height() / 2)));
}

void TopBar::leaveEvent(QEvent *)
{
    m_hover = -1;
    m_feedback->setHover(-1);
    setPointerCursor(this, false);
    m_tip->hideNow();
    update();
}

void TopBar::wheelEvent(QWheelEvent *e)
{
    m_tip->hideNow();
    QWidget::wheelEvent(e);
}

bool isKeyboardFocus(Qt::FocusReason reason)
{
    return reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason
        || reason == Qt::ShortcutFocusReason;
}

bool isBarActivationKey(int key)
{
    return key == Qt::Key_Space || key == Qt::Key_Return || key == Qt::Key_Enter;
}

bool acceptBarShortcut(QEvent *event)
{
    if (event->type() != QEvent::ShortcutOverride)
        return false;
    const int key = static_cast<QKeyEvent *>(event)->key();
    if (isBarActivationKey(key) || key == Qt::Key_Escape
        || key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Up || key == Qt::Key_Down) {
        event->accept();
        return true;
    }
    return false;
}

void TopBar::focusInEvent(QFocusEvent *e)
{
    const bool byKeyboard = isKeyboardFocus(e->reason());
    m_keyboardFocus = byKeyboard;
    m_focus = byKeyboard ? 0 : -1;
    if (byKeyboard) {
        m_feedback->setHover(qMax(0, m_focus));
    }
    update();
    QWidget::focusInEvent(e);
}

void TopBar::focusOutEvent(QFocusEvent *e)
{
    m_focus = -1;
    m_keyboardFocus = false;
    m_press = -1;
    m_feedback->reset();
    m_tip->hideNow();
    update();
    QWidget::focusOutEvent(e);
}

bool TopBar::event(QEvent *e)
{
    if (m_keyboardFocus && acceptBarShortcut(e))
        return true;
    return QWidget::event(e);
}

void TopBar::keyPressEvent(QKeyEvent *e)
{
    if (!m_keyboardFocus) {
        QWidget::keyPressEvent(e);
        return;
    }
    switch (e->key()) {
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
        moveFocus((e->key() == Qt::Key_Left || e->key() == Qt::Key_Up) ? -1 : 1);
        e->accept();
        return;
    case Qt::Key_Space:
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (!e->isAutoRepeat() && m_focus >= 0) {
            m_press = m_focus;
            m_feedback->setPressed(m_press);
            m_feedback->setHover(m_focus);
            update();
        }
        e->accept();
        return;
    case Qt::Key_Escape:
        clearFocus();
        e->accept();
        return;
    default:
        break;
    }
    QWidget::keyPressEvent(e);
}

void TopBar::keyReleaseEvent(QKeyEvent *e)
{
    if (m_keyboardFocus && isBarActivationKey(e->key()) && !e->isAutoRepeat()) {
        const int i = m_press;
        m_press = -1;
        m_feedback->setPressed(-1);
        update();
        const QVector<Btn> list = buttons();
        if (i >= 0 && i == m_focus && i < list.size()) {
            activate(list[i].action, mapToGlobal(list[i].rect.center()));
        }
        e->accept();
        return;
    }
    QWidget::keyReleaseEvent(e);
}

// ===========================================================================
// GIF / MNG 播放控制栏
// ===========================================================================

namespace {
constexpr int kPlayBarH = 40;
constexpr int kPlayBarBtn = 30;
constexpr int kPlayBarGap = 5;
constexpr int kPlayBarPadX = 8;
constexpr int kPlayBarSliderW = 150;
constexpr int kPlayBarSliderGap = 12;
constexpr qreal kPlayBarRadius = 14.0;
} // namespace

PlayBar::PlayBar(QWidget *parent, Kind kind)
    : QWidget(parent), m_kind(kind)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
    setFixedHeight(kind == Kind::Animation ? kPlayBarH : 60);
    setGraphicsEffect(new HudEffect(this, kPlayBarRadius));
    setAccessibleName(kind == Kind::Live ? tr("实况播放控制栏") : tr("动画播放控制栏"));
    setAccessibleDescription(kind == Kind::Gif
        ? tr("上一帧、播放暂停、下一帧、保存当前帧、结束 GIF 与帧进度滑条")
        : kind == Kind::Live
        ? tr("上一帧、播放暂停、下一帧、保存当前帧、结束实况与帧进度滑条")
        : tr("首帧、上一帧、播放暂停、下一帧、末帧、复制当前帧与帧进度滑条"));
    m_feedback = new ButtonFeedback(this);
    connect(m_feedback, &ButtonFeedback::changed, this, [this]() { update(); });
    m_tip = new TooltipHint(this);
}

int PlayBar::preferredWidth() const
{
    if (m_kind != Kind::Animation)
        return 280;
    return 2 * kPlayBarPadX + 6 * kPlayBarBtn + 5 * kPlayBarGap
           + kPlayBarSliderGap + kPlayBarSliderW;
}

void PlayBar::setState(int index, int total, bool playing)
{
    m_total = qMax(0, total);
    m_index = m_total > 0 ? qBound(0, index, m_total - 1) : 0;
    m_playing = playing;
    update();
}

QVector<PlayBar::Item> PlayBar::items() const
{
    QVector<Item> out;
    const int y = (kPlayBarH - kPlayBarBtn) / 2;
    int x = kPlayBarPadX;
    auto place = [&](Action a) {
        out.append(Item{ a, QRect(x, y, kPlayBarBtn, kPlayBarBtn) });
        x += kPlayBarBtn + kPlayBarGap;
    };
    if (m_kind != Kind::Animation) {
        place(Action::Prev);
        place(Action::Play);
        place(Action::Next);
        place(Action::SaveFrame);
        out.append({Action::Close, QRect(width() - kPlayBarPadX - kPlayBarBtn, y,
                                         kPlayBarBtn, kPlayBarBtn)});
        out.append({Action::FrameSlider, QRect(10, 36, width() - 20, 22)});
        return out;
    }
    place(Action::First);
    place(Action::Prev);
    place(Action::Play);
    place(Action::Next);
    place(Action::Last);
    place(Action::CopyFrame);
    x -= kPlayBarGap;
    out.append(Item{ Action::FrameSlider,
                     QRect(x + kPlayBarSliderGap, y, kPlayBarSliderW, kPlayBarBtn) });
    return out;
}

int PlayBar::hitIndex(const QPoint &pos) const
{
    const QVector<Item> list = items();
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].rect.contains(pos)) {
            return i;
        }
    }
    return -1;
}

QRect PlayBar::sliderRect() const
{
    const QVector<Item> list = items();
    for (const Item &it : list) {
        if (it.action == Action::FrameSlider) {
            return it.rect;
        }
    }
    return QRect();
}

QRect PlayBar::playButtonRect() const
{
    const QVector<Item> list = items();
    for (const Item &it : list) {
        if (it.action == Action::Play) {
            return it.rect;
        }
    }
    return QRect();
}

int PlayBar::frameFromX(int x) const
{
    const QRect track = sliderRect();
    if (track.isNull() || !sliderEnabled()) {
        return m_index;
    }
    const qreal left = track.left() + 7.0;
    const qreal right = track.right() - 7.0;
    const qreal ratio = qBound(0.0, (x - left) / qMax(1.0, right - left), 1.0);
    return qBound(0, qRound(ratio * (m_total - 1)), m_total - 1);
}

QString PlayBar::tipText(Action action) const
{
    switch (action) {
    case Action::First: return canJumpEnds() ? tr("首帧") : tr("首帧（帧数未知）");
    case Action::Prev: return tr("上一帧");
    case Action::Play: return m_playing ? tr("暂停") : tr("播放");
    case Action::Next: return tr("下一帧");
    case Action::Last: return canJumpEnds() ? tr("末帧") : tr("末帧（帧数未知）");
    case Action::CopyFrame: return tr("复制当前帧");
    case Action::SaveFrame: return tr("保存当前帧…");
    case Action::Close: return m_kind == Kind::Gif ? tr("结束 GIF，返回首帧 (Esc)")
                                                  : tr("结束实况，返回照片 (Esc)");
    case Action::FrameSlider:
        return sliderEnabled() ? tr("帧进度：拖动定位到帧") : tr("帧进度：帧数未知");
    default: break;
    }
    return QString();
}

QString PlayBar::layoutDump() const
{
    const QVector<Item> list = items();
    QString out;
    QTextStream ts(&out);
    ts << "index=" << m_index << " total=" << m_total << " playing=" << (m_playing ? 1 : 0)
       << " slider=" << (sliderEnabled() ? 1 : 0) << " ends=" << (canJumpEnds() ? 1 : 0) << "\n";
    for (const Item &it : list) {
        const char *name = "?";
        switch (it.action) {
        case Action::First: name = "first"; break;
        case Action::Prev: name = "prev"; break;
        case Action::Play: name = "play"; break;
        case Action::Next: name = "next"; break;
        case Action::Last: name = "last"; break;
        case Action::CopyFrame: name = "copyframe"; break;
        case Action::SaveFrame: name = "saveframe"; break;
        case Action::Close: name = "close"; break;
        case Action::FrameSlider: name = "slider"; break;
        default: break;
        }
        ts << name << " rect=" << it.rect.left() << "," << it.rect.top() << ","
           << it.rect.width() << "x" << it.rect.height() << "\n";
    }
    return out;
}

void PlayBar::activate(Action action)
{
    switch (action) {
    case Action::First:
        if (canJumpEnds()) emit firstClicked();
        break;
    case Action::Prev: emit prevClicked(); break;
    case Action::Play: emit playToggleClicked(); break;
    case Action::Next: emit nextClicked(); break;
    case Action::Last:
        if (canJumpEnds()) emit lastClicked();
        break;
    case Action::CopyFrame: emit copyFrameClicked(); break;
    case Action::SaveFrame: emit saveFrameClicked(); break;
    case Action::Close: emit closeClicked(); break;
    default: break;
    }
}

void PlayBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF capsule(0.5, 0.5, width() - 1.0, height() - 1.0);
    p.setPen(QPen((UiStyle::isLight() ? QColor(0, 0, 0, 28) : QColor(255, 255, 255, 30)), 1));
    p.setBrush(UiStyle::isLight() ? QColor(250, 250, 251, 242)
                                  : QColor(31, 32, 35, 227));
    p.drawRoundedRect(capsule, kPlayBarRadius, kPlayBarRadius);

    const QVector<Item> list = items();
    const QColor ink = QColor(QString::fromLatin1(UiStyle::pick("#d7d9dc", "#26282a")));
    const QColor accent = UiStyle::accent();

    if (m_kind != Kind::Animation) {
        const int left = kPlayBarPadX + 4 * (kPlayBarBtn + kPlayBarGap);
        const int right = width() - kPlayBarPadX - kPlayBarBtn;
        const QString counter = m_total > 0 ? QStringLiteral("%1 / %2").arg(m_index + 1).arg(m_total)
                                             : QStringLiteral("—");
        p.setFont(UiStyle::font(12));
        p.setPen(ink);
        if (right > left)
            p.drawText(QRect(left, 0, right - left, kPlayBarH), Qt::AlignCenter,
                       p.fontMetrics().elidedText(counter, Qt::ElideRight, right - left));
    }

    for (int i = 0; i < list.size(); ++i) {
        const Item &it = list.at(i);
        const QRect r = it.rect;
        BtnVisual v = m_feedback->visual(i);

        if (it.action == Action::FrameSlider) {
            p.save();
            const bool enabled = sliderEnabled();
            if (!enabled) {
                p.setOpacity(p.opacity() * 0.58);
            }
            const qreal y = r.center().y() + 0.5;
            const qreal left = r.left() + 7.0;
            const qreal right = r.right() - 7.0;
            QColor idle(QString::fromLatin1(UiStyle::pick("#626365", "#c4c8cc")));
            if (v.press > 0.004) {
                idle = blendColor(idle, QColor(0x8a, 0x8e, 0x94), 0.55 * v.press);
            }
            p.setPen(QPen(idle, 3, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(left, y), QPointF(right, y));
            const qreal ratio = enabled ? m_index / qMax(1.0, qreal(m_total - 1)) : 0.0;
            const qreal thumbX = left + ratio * (right - left);
            if (enabled) {
                const QColor fill(QString::fromLatin1(UiStyle::pick("#61b1ff", "#1688f8")));
                p.setPen(QPen(fill, 3, Qt::SolidLine, Qt::RoundCap));
                p.drawLine(QPointF(left, y), QPointF(thumbX, y));
            }
            const qreal grow = 1.0 + qMax(0.12 * v.hover, 0.22 * v.press);
            QColor thumb(QStringLiteral("#f5f5f5"));
            if (!enabled) {
                thumb = QColor(QString::fromLatin1(UiStyle::pick("#8a8e94", "#a8acb1")));
            } else if (qMax(v.hover, v.press) > 0.01) {
                thumb = blendColor(thumb, accent, qMax(v.hover, v.press));
            }
            p.setPen(Qt::NoPen);
            p.setBrush(thumb);
            p.drawEllipse(QPointF(thumbX, y), 5.5 * grow, 5.5 * grow);
            p.restore();
            continue;
        }

        const bool endsDisabled = (it.action == Action::First || it.action == Action::Last)
                                  && !canJumpEnds();
        BtnState st;
        st.hover = (m_hover == i);
        st.pressed = (m_press == i);
        st.disabled = endsDisabled;

        ButtonPalette pal;
        pal.radius = 7;
        pal.hover = UiStyle::feedback::hover();
        pal.press = UiStyle::feedback::press();
        pal.ink = ink;
        pal.checkedBg = UiStyle::feedback::plate();
        pal.checkedBorder = QColor(0, 0, 0, 0);
        pal.checkedInk = QColor(QString::fromLatin1(UiStyle::pick("#ffffff", "#101214")));

        const QPointF center = r.center();
        beginButton(p, QRectF(r), st, v, pal);
        const QColor drawInk = buttonInk(st, pal);
        const qreal iconS = 18.0 * (1.0 - 0.02 * v.press);
        const QRectF icon(center.x() - iconS / 2, center.y() - iconS / 2, iconS, iconS);
        const AppIcon::Style iconStyle = st.pressed ? AppIcon::Style::Filled
                                                    : AppIcon::Style::Regular;

        switch (it.action) {
        case Action::First: drawIcon(p, "first", icon, drawInk, iconStyle); break;
        case Action::Prev: drawIcon(p, "chevron-left", icon, drawInk, iconStyle); break;
        case Action::Play:
            if (m_playing) {
                drawIcon(p, "stop", icon, drawInk, AppIcon::Style::Regular);
            } else {
                drawIcon(p, "play", icon, drawInk, AppIcon::Style::Filled);
            }
            break;
        case Action::Next: drawIcon(p, "chevron-right", icon, drawInk, iconStyle); break;
        case Action::Last: drawIcon(p, "last", icon, drawInk, iconStyle); break;
        case Action::CopyFrame: drawIcon(p, "copy", icon, drawInk, iconStyle); break;
        case Action::SaveFrame: drawIcon(p, "save", icon, drawInk, iconStyle); break;
        case Action::Close: drawIcon(p, "x", icon, drawInk, iconStyle); break;
        default: break;
        }
        endButton(p);
    }
}

void PlayBar::mousePressEvent(QMouseEvent *e)
{
    m_tip->hideNow();
    const QVector<Item> list = items();
    const int idx = hitIndex(e->pos());
    const Action action = (idx >= 0 && idx < list.size()) ? list[idx].action : Action::None;

    if (e->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(e);
        return;
    }
    m_press = idx;
    m_feedback->setPressed(idx);
    if (action == Action::FrameSlider && sliderEnabled()) {
        m_dragging = true;
        m_pressFrame = m_index;
        const int f = frameFromX(e->pos().x());
        if (f != m_index) {
            m_index = f;
            m_previewClock.restart();
            emit framePreviewRequested(m_index);
        }
        update();
        return;
    }
    update();
    QWidget::mousePressEvent(e);
}

void PlayBar::mouseMoveEvent(QMouseEvent *e)
{
    if (m_dragging && (e->buttons() & Qt::LeftButton)) {
        m_tip->hideNow();
        const int f = frameFromX(e->pos().x());
        if (f != m_index) {
            m_index = f;
            if (!m_previewClock.isValid() || m_previewClock.elapsed() >= 60) {
                m_previewClock.restart();
                emit framePreviewRequested(m_index);
            }
            update();
        }
        return;
    }
    const QVector<Item> list = items();
    m_hover = -1;
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].rect.contains(e->pos())) {
            m_hover = i;
            break;
        }
    }
    m_feedback->setHover(m_hover);
    if (m_hover >= 0 && list[m_hover].action == Action::FrameSlider) {
        setCursor(sliderEnabled() ? Qt::SizeHorCursor : Qt::ArrowCursor);
    } else {
        setPointerCursor(this, m_hover >= 0);
    }
    if (e->buttons() != Qt::NoButton) {
        m_tip->hideNow();
    } else if (m_hover >= 0) {
        const Item &it = list.at(m_hover);
        m_tip->hover(tipText(it.action), e->globalPosition().toPoint());
    } else {
        m_tip->hideNow();
    }
    update();
    QWidget::mouseMoveEvent(e);
}

void PlayBar::mouseReleaseEvent(QMouseEvent *e)
{
    const int pressedIndex = m_press;
    m_press = -1;
    m_feedback->setPressed(-1);
    if (m_dragging) {
        m_dragging = false;
        update();
        if (pressedIndex >= 0 && pressedIndex < items().size()
            && items()[pressedIndex].action == Action::FrameSlider
            && m_index != m_pressFrame) {
            emit frameRequested(m_index);
        }
        m_pressFrame = m_index;
        QWidget::mouseReleaseEvent(e);
        return;
    }
    update();
    if (e->button() != Qt::LeftButton || pressedIndex < 0
        || pressedIndex != hitIndex(e->pos())) {
        QWidget::mouseReleaseEvent(e);
        return;
    }
    const QVector<Item> list = items();
    if (pressedIndex < list.size()) {
        activate(list[pressedIndex].action);
    }
    QWidget::mouseReleaseEvent(e);
}

void PlayBar::leaveEvent(QEvent *)
{
    m_hover = -1;
    m_feedback->setHover(-1);
    setPointerCursor(this, false);
    m_tip->hideNow();
    update();
}

void PlayBar::wheelEvent(QWheelEvent *e)
{
    m_tip->hideNow();
    const QVector<Item> list = items();
    const int idx = hitIndex(e->position().toPoint());
    const bool onSlider = (idx >= 0 && idx < list.size()
                           && list[idx].action == Action::FrameSlider);
    const int delta = e->angleDelta().y();
    if (onSlider && sliderEnabled()) {
        if (delta > 0) {
            emit prevClicked();
        } else if (delta < 0) {
            emit nextClicked();
        }
    }
    e->accept();
}


// ===========================================================================
// 状态浮层
// ===========================================================================

StatusOverlay::StatusOverlay(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
}

void StatusOverlay::setImageInfo(const QString &text)
{
    m_info = text;
    update();
}

void StatusOverlay::setCounter(const QString &text)
{
    m_counter = text;
    update();
}

void StatusOverlay::clear()
{
    m_info.clear();
    m_counter.clear();
    update();
}

void StatusOverlay::setBottomInset(int inset)
{
    const int v = qMax(0, inset);
    if (m_bottomInset == v) {
        return;
    }
    m_bottomInset = v;
    update();
}

void StatusOverlay::setSmallFont(bool small)
{
    m_smallFont = small;
    update();
}

void StatusOverlay::setDockStyle(ControlBar::Style style)
{
    if (m_dockStyle == style) {
        return;
    }
    m_dockStyle = style;
    update();
}

void StatusOverlay::setDockVisible(bool visible)
{
    if (m_dockVisible == visible) {
        return;
    }
    m_dockVisible = visible;
    update();
}

void StatusOverlay::setDockState(ControlBar::Style style, bool visible)
{
    if (m_dockStyle == style && m_dockVisible == visible) {
        return;
    }
    m_dockStyle = style;
    m_dockVisible = visible;
    update();
}

int StatusOverlay::effectiveBottomGap() const
{
    // 兼容口：旧调用方用 setBottomInset 传「额外抬升量」，按旧基线 9px + inset
    // 计算，确保 MainWindow Wave 1 的胶片栏 / 播放栏避让仍成立。
    if (m_bottomInset > 0) {
        return 9 + m_bottomInset;
    }
    return ChromeLayoutMath::statusBottomGap(
        m_dockVisible, m_dockStyle == ControlBar::Style::Edge);
}

QRegion StatusOverlay::textRegion() const
{
    // 状态层本身与画布一样大，原生 HDR 只避让实际文字及其阴影。
    const QFontMetrics fm(uiFont(m_smallFont ? 10 : 11));
    const int top = height() - effectiveBottomGap() - 15;
    QRegion result;
    if (!m_info.isEmpty())
        result += QRect(11, top - 2, fm.horizontalAdvance(m_info) + 7, 20);
    if (!m_counter.isEmpty()) {
        const int w = fm.horizontalAdvance(m_counter) + 9;
        result += QRect(width() - 11 - w, top - 2, w, 20);
    }
    return result;
}

void StatusOverlay::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const bool light = UiStyle::isLight();
    p.setFont(uiFont(m_smallFont ? 10 : 11));

    // #115：底角元信息错层——Floating/Capsule 距底 5px，Edge 距底 50px，
    // 底栏收起时落回 8px；带可读性投影（深色暗影 / 浅色亮影）。
    const int gap = effectiveBottomGap();
    const int textH = 15;
    const int top = height() - gap - textH;
    const QFontMetrics fm = p.fontMetrics();
    const int counterW = m_counter.isEmpty() ? 0 : fm.horizontalAdvance(m_counter);
    const int leftX = 14;
    const int rightX = width() - 14;
    const int infoW = qMax(0, rightX - counterW - 12 - leftX);
    const QRect infoRect(leftX, top, infoW, textH);
    const QRect counterRect(qMax(leftX, rightX - counterW - 2), top,
                            qMin(width() - leftX, counterW + 4), textH);
    const QColor shadow = HIG::statusShadow(light);
    const QColor ink = HIG::fg2(light);
    const QString info = fm.elidedText(m_info, Qt::ElideRight, qMax(0, infoRect.width()));
    p.setPen(shadow);
    p.drawText(infoRect.translated(0, 1), Qt::AlignVCenter | Qt::AlignLeft, info);
    p.drawText(counterRect.translated(0, 1), Qt::AlignVCenter | Qt::AlignRight, m_counter);
    p.setPen(ink);
    p.drawText(infoRect, Qt::AlignVCenter | Qt::AlignLeft, info);
    p.drawText(counterRect, Qt::AlignVCenter | Qt::AlignRight, m_counter);
}

// ===========================================================================
// 空状态
// ===========================================================================

EmptyState::EmptyState(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setAttribute(Qt::WA_NoSystemBackground);
}

void EmptyState::setStatus(const QString &text, bool isError)
{
    if (m_status == text && m_statusError == isError) {
        return;
    }
    m_status = text;
    m_statusError = isError;
    update();
}

void EmptyState::setOpenPickerActive(bool active)
{
    if (m_openPickerActive == active) {
        return;
    }
    m_openPickerActive = active;
    update();
}

QRect EmptyState::openButtonRect() const
{
    return primaryRect();
}

int EmptyState::contentTop() const
{
    // #115：居中无框构图——总块高 242（图标瓦片 + 标题 + 副标题 + 状态行 + 主按钮 + 快捷键）。
    // 顶栏 38px 覆盖在画布上，内容在顶栏下方的可视区垂直居中（对齐原型 .sv-empty）。
    const int topBar = ChromeLayoutMath::kTopBarHeight;
    const int avail = qMax(0, height() - topBar);
    return topBar + qMax(16, (avail - 242) / 2);
}

QRect EmptyState::primaryRect() const
{
    // 单一主按钮居中：Apple Blue 主按钮（高 34、圆角 8、图标+文字居中）。
    const QFont f = uiFont(13, QFont::DemiBold);
    const QString label = QCoreApplication::translate("EmptyState", "打开图片");
    const int textW = QFontMetrics(f).horizontalAdvance(label);
    const int w = 24 * 2 + 15 + 7 + textW;
    return QRect(width() / 2 - w / 2, contentTop() + 174, w, 34);
}

void EmptyState::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const bool light = UiStyle::isLight();
    const int top = contentTop();
    const int cx = width() / 2;

    // 暗角瓷砖图标：58×58、圆角 15、卡片底 + 细描边 + 顶部内高光 + 柔和投影。
    const QRectF tile(cx - 29, top, 58, 58);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, light ? 16 : 46));
    p.drawRoundedRect(tile.translated(0, 3).adjusted(-2, 0, 2, 0), 17, 17);
    QPainterPath tilePath;
    tilePath.addRoundedRect(tile, 15, 15);
    p.setPen(Qt::NoPen);
    p.setBrush(HIG::card(light));
    p.drawPath(tilePath);
    p.save();
    p.setClipPath(tilePath);
    p.setPen(QPen(HIG::spec(light), 1));
    p.drawLine(QPointF(tile.left() + 8, tile.top() + 1.0),
               QPointF(tile.right() - 8, tile.top() + 1.0));
    p.restore();
    p.setPen(QPen(HIG::cardBorder(light), 1));
    p.setBrush(Qt::NoBrush);
    p.drawPath(tilePath);
    p.save();
    p.setOpacity(0.85);
    drawIcon(p, "image", QRectF(cx - 14, top + 15, 28, 28), HIG::fg2(light));
    p.restore();

    // 标题 17px SemiBold。
    QFont titleFont = uiFont(17, QFont::DemiBold);
    titleFont.setLetterSpacing(QFont::AbsoluteSpacing, -0.15);
    p.setFont(titleFont);
    p.setPen(HIG::fg(light));
    p.drawText(QRect(0, top + 74, width(), 24), Qt::AlignCenter,
               QCoreApplication::translate("EmptyState", "开始查看图片"));

    // 副标题 13px 次要前景色。
    p.setFont(uiFont(13));
    p.setPen(HIG::fg2(light));
    p.drawText(QRect(0, top + 108, width(), 18), Qt::AlignCenter,
               QCoreApplication::translate("EmptyState", "把图片拖到这里，或点「打开」选择图片或文件夹"));

    // 加载 / 失败状态行（保持稳定占位，不挤动按钮与快捷键提示）。
    if (!m_status.isEmpty()) {
        p.setFont(uiFont(12, QFont::Medium));
        const QFontMetrics fm = p.fontMetrics();
        const QColor statusInk = m_statusError ? HIG::danger(light) : HIG::fg2(light);
        const int iconPx = 16;
        const int gap = 6;
        const int textW = fm.horizontalAdvance(m_status);
        const qreal groupX = (width() - (iconPx + gap + textW)) / 2.0;
        const qreal rowY = top + 144;
        const bool drew = drawIcon(p, m_statusError ? "error-circle" : "info",
                                   QRectF(groupX, rowY + 2, iconPx, iconPx), statusInk);
        p.setPen(statusInk);
        p.drawText(QRectF(groupX + (drew ? iconPx + gap : 0), rowY,
                          width() - groupX, 20),
                   Qt::AlignVCenter | Qt::AlignLeft, m_status);
    }

    // Apple Blue 主按钮（高 34、圆角 8、图标 + 文字居中）。
    const QRect primary = primaryRect();
    const QColor accent = HIG::accent(light);
    QColor btnBg = accent;
    if (m_press == 0) {
        btnBg = blendColor(accent, QColor(0, 0, 0), 0.06);
    } else if (m_hover == 0) {
        btnBg = blendColor(accent, QColor(255, 255, 255), 0.08);
    }
    const QRectF btnRect = QRectF(primary).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(accent.red(), accent.green(), accent.blue(), light ? 28 : 46));
    p.drawRoundedRect(btnRect.adjusted(-2, 1, 2, 3), 10, 10);
    QPainterPath btnPath;
    btnPath.addRoundedRect(btnRect, 8, 8);
    p.setPen(Qt::NoPen);
    p.setBrush(btnBg);
    p.drawPath(btnPath);
    p.save();
    p.setClipPath(btnPath);
    p.setPen(QPen(QColor(255, 255, 255, 71), 1));
    p.drawLine(QPointF(btnRect.left() + 8, btnRect.top() + 1.0),
               QPointF(btnRect.right() - 8, btnRect.top() + 1.0));
    p.restore();

    const QFont btnFont = uiFont(13, QFont::DemiBold);
    const QString btnLabel = QCoreApplication::translate("EmptyState", "打开图片");
    const int iconPx = 15;
    const int iconGap = 7;
    const int textW = QFontMetrics(btnFont).horizontalAdvance(btnLabel);
    const int groupW = iconPx + iconGap + textW;
    const int startX = primary.center().x() - groupW / 2;
    drawIcon(p, "folder-open",
             QRectF(startX, primary.center().y() - iconPx / 2.0, iconPx, iconPx),
             QColor(Qt::white),
             m_openPickerActive ? AppIcon::Style::Filled : AppIcon::Style::Regular);
    p.setFont(btnFont);
    p.setPen(QColor(Qt::white));
    p.drawText(QRect(startX + iconPx + iconGap, primary.y(),
                     textW + 4, primary.height()),
               Qt::AlignVCenter | Qt::AlignLeft, btnLabel);

    // 快捷键提示：<kbd> 小键帽 + 说明，整体居中。
    struct KbdGroup {
        QStringList keys;
        QString label;
    };
    const QVector<KbdGroup> groups = {
        { { QStringLiteral("F2") }, QCoreApplication::translate("EmptyState", "打开") },
        { { QStringLiteral("F11") }, QCoreApplication::translate("EmptyState", "全屏查看") },
        { { QStringLiteral("F5") }, QCoreApplication::translate("EmptyState", "设置") },
    };
    const QFont keyFont = uiFont(11, QFont::Medium);
    const QFont labelFont = uiFont(12);
    auto groupWidth = [&](const KbdGroup &g) {
        QFontMetrics kfm(keyFont);
        QFontMetrics lfm(labelFont);
        int w = 0;
        for (const QString &key : g.keys) {
            w += kfm.horizontalAdvance(key) + 12 + 5;
        }
        return w + lfm.horizontalAdvance(g.label);
    };
    int total = 0;
    for (const KbdGroup &g : groups) {
        total += groupWidth(g);
    }
    total += 16 * (groups.size() - 1);
    int x = (width() - total) / 2;
    const int sy = top + 222;
    for (const KbdGroup &g : groups) {
        for (const QString &key : g.keys) {
            QFontMetrics kfm(keyFont);
            const int kw = kfm.horizontalAdvance(key) + 12;
            const QRect kr(x, sy, kw, 20);
            const QRectF keyRect = QRectF(kr).adjusted(0.5, 0.5, -0.5, -0.5);
            QPainterPath keyPath;
            keyPath.addRoundedRect(keyRect, 5, 5);
            p.setPen(Qt::NoPen);
            p.setBrush(HIG::card(light));
            p.drawPath(keyPath);
            p.save();
            p.setClipPath(keyPath);
            p.setPen(QPen(HIG::spec(light), 1));
            p.drawLine(QPointF(keyRect.left() + 3, keyRect.top() + 1.0),
                       QPointF(keyRect.right() - 3, keyRect.top() + 1.0));
            p.restore();
            p.setPen(QPen(HIG::cardBorder(light), 1));
            p.setBrush(Qt::NoBrush);
            p.drawPath(keyPath);
            p.setFont(keyFont);
            p.setPen(HIG::fg2(light));
            p.drawText(kr, Qt::AlignCenter, key);
            x += kw + 5;
        }
        p.setFont(labelFont);
        p.setPen(HIG::fg3(light));
        QFontMetrics lfm(labelFont);
        const int lw = lfm.horizontalAdvance(g.label);
        p.drawText(QRect(x, sy, lw, 20), Qt::AlignVCenter | Qt::AlignLeft, g.label);
        x += lw + 16;
    }
}

void EmptyState::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::LeftButton) {
        if (primaryRect().contains(e->pos())) m_press = 0;
        update();
    }
    QWidget::mousePressEvent(e);
}

void EmptyState::mouseReleaseEvent(QMouseEvent *e)
{
    const int i = m_press;
    m_press = -1;
    update();
    if (e->button() == Qt::LeftButton) {
        if (i == 0 && primaryRect().contains(e->pos())) emit openClicked();
    }
    QWidget::mouseReleaseEvent(e);
}

void EmptyState::mouseMoveEvent(QMouseEvent *e)
{
    m_hover = primaryRect().contains(e->pos()) ? 0 : -1;
    setPointerCursor(this, m_hover >= 0);
    update();
    QWidget::mouseMoveEvent(e);
}

void EmptyState::leaveEvent(QEvent *)
{
    m_hover = -1;
    setPointerCursor(this, false);
    update();
}

// ===========================================================================
// Toast
// ===========================================================================

Toast::Toast(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    hide();
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, &QWidget::hide);
}

void Toast::showMessage(const QString &text, Tone tone)
{
    m_text = text;
    m_tone = tone;
    reposition();
    show();
    raise();
    m_timer->start(2000);
    update();
}

void Toast::setCorner(bool corner)
{
    m_corner = corner;
    reposition();
}

void Toast::reposition()
{
    QWidget *pw = parentWidget();
    if (!pw) {
        return;
    }
    // 右下角时抬到控制胶囊上沿之上（胶囊高 72 + 下缘 19），两种位置都不遮胶囊；
    // 顶部居中沿用旧几何（顶栏 28+34 之下 76）。
    const int y = m_corner ? (pw->height() - 91 - 56) : 76;
    setGeometry(1, y, pw->width() - 2, 56);
}

void Toast::paintEvent(QPaintEvent *)
{
    if (m_text.isEmpty()) {
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setFont(uiFont(12));
    const QFontMetrics fm = p.fontMetrics();
    // 图标 16 + 间距 8 + 左右内边距 14（定稿：通知也用同义 Fluent 图标，不再纯文本）。
    const int iconPx = 16;
    const int gap = 8;
    const int padX = 14;
    const int w = qMin(parentWidget() ? parentWidget()->width() - 40 : 360,
                       fm.horizontalAdvance(m_text) + iconPx + gap + padX * 2);
    // 右下角贴右缘 20px；顶部居中保持原位
    const qreal x = m_corner ? (width() - w - 20.0) : ((width() - w) / 2.0);
    const QRectF r(x, 0, w, 30);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(QString::fromLatin1(UiStyle::pick("#383838", "#c7c7c7"))));
    p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 7, 7);

    QColor iconInk = UiStyle::muted();
    const char *iconId = "info";
    switch (m_tone) {
    case Tone::Success:
        iconId = "checkmark-circle";
        iconInk = UiStyle::fluent::statusOkColor();
        break;
    case Tone::Warning:
        iconId = "warning";
        iconInk = UiStyle::fluent::statusWarnColor();
        break;
    case Tone::Error:
        iconId = "error-circle";
        iconInk = QColor(QString::fromLatin1(UiStyle::fluent::error()));
        break;
    case Tone::Info:
    default:
        break;
    }
    const bool drewIcon = drawIcon(
        p, iconId,
        QRectF(r.x() + padX, r.center().y() - iconPx / 2.0, iconPx, iconPx), iconInk);

    p.setPen(QColor(QString::fromLatin1(UiStyle::pick("#eeeeee", "#404040"))));
    // 图标缺失时文字仍从内边距起排，不留空洞（回退与全量缺图路径同用）。
    const qreal textX = r.x() + padX + (drewIcon ? iconPx + gap : 0);
    p.drawText(QRectF(textX, r.y(), r.right() - textX - padX, r.height()),
               Qt::AlignVCenter | Qt::AlignLeft, m_text);
}

// ===========================================================================
// ZoomBadge
// ===========================================================================

ProgressPill::ProgressPill(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
    setFixedSize(268, 34);
    hide();
}

void ProgressPill::begin(const QString &text)
{
    m_text = text;
    m_percent = 0;
    show();
    raise();
    update();
}

void ProgressPill::setProgress(int percent)
{
    const int next = qBound(0, percent, 100);
    if (next == m_percent) {
        return;
    }
    m_percent = next;
    if (isVisible()) {
        update();
    }
}

void ProgressPill::end()
{
    m_percent = 0;
    if (isVisible()) {
        hide();
    }
}

void ProgressPill::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(QString::fromLatin1(UiStyle::tipBg())));
    p.drawRoundedRect(r, 7, 7);
    // 细轨道：与文案同宽，3px 高，进度用 accent 填充（只靠形状与颜色，不加阴影）。
    const QRectF track(r.left() + 12, r.bottom() - 9, r.width() - 24, 3);
    p.setBrush(QColor(QString::fromLatin1(UiStyle::menuLine())));
    p.drawRoundedRect(track, 1.5, 1.5);
    const qreal fillW = track.width() * qBound(0, m_percent, 100) / 100.0;
    if (fillW > 0.5) {
        p.setBrush(UiStyle::accent());
        p.drawRoundedRect(QRectF(track.left(), track.top(), fillW, track.height()), 1.5, 1.5);
    }
    p.setFont(uiFont(11));
    p.setPen(QColor(QString::fromLatin1(UiStyle::tipText())));
    const QRectF textRect(r.left() + 12, r.top() + 5, r.width() - 24 - 52, 14);
    p.drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, m_text);
    p.drawText(QRectF(r.right() - 60, r.top() + 5, 48, 14), Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("%1%").arg(m_percent));
}

ZoomBadge::ZoomBadge(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    hide();
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    connect(m_timer, &QTimer::timeout, this, [this]() {
        m_fade->start();
    });
    m_opacity = new QGraphicsOpacityEffect(this);
    m_opacity->setOpacity(1.0);
    setGraphicsEffect(m_opacity);
    m_fade = new QPropertyAnimation(m_opacity, "opacity", this);
    m_fade->setDuration(320);
    m_fade->setStartValue(1.0);
    m_fade->setEndValue(0.0);
    connect(m_fade, &QPropertyAnimation::finished, this, &QWidget::hide);
}

void ZoomBadge::showText(const QString &text)
{
    m_text = text;
    m_fade->stop();
    m_opacity->setOpacity(1.0);
    const QFontMetrics fm(uiFont(11));
    setFixedSize(fm.horizontalAdvance(text) + 24, 24);
    show();
    raise();
    m_timer->start(1500);
    update();
}

void ZoomBadge::paintEvent(QPaintEvent *)
{
    if (m_text.isEmpty()) {
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(QString::fromLatin1(UiStyle::pick("#282a2d", "#dfe1e3"))));
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    p.setFont(uiFont(11));
    p.setPen(QColor(QString::fromLatin1(UiStyle::pick("#d7d9dc", "#26282a"))));
    p.drawText(rect(), Qt::AlignCenter, m_text);
}

} // namespace Chrome
