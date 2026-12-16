#include "Chrome.h"
#include "ChromeLayoutMath.h"
#include "Config.h"
#include "DockLayout.h"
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

// 铬件统一字体（#57）：族栈按界面语言选，拉丁仍走 Segoe UI，CJK 显式点名
// 简中 / 繁中 / 日文字体，不再把中文字形交给系统回退（详见 UiFont.h 说明）。
QFont uiFont(int pixelSize, int weight = QFont::Normal)
{
    return UiFont::font(pixelSize, static_cast<QFont::Weight>(weight),
                        LangRuntime::Manager::instance().effectiveCode());
}

// 顶栏/底岛功能图标统一走 AppIcon（图标派单 2026-11-18）。
// 这里不再保留 Chrome 自己的图形表：只把语义 id 递过去，缺资源时静默跳过，
// 不退回手绘，避免出现「手绘版 + SVG 版」两套真源（派单 §4 末段）。
bool drawIcon(QPainter &p, const char *id, const QRectF &r, const QColor &color,
              AppIcon::Style style = AppIcon::Style::Regular)
{
    if (r.isEmpty()) {
        return false;
    }
    return AppIcon::paint(p, QLatin1String(id), r, color, style);
}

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

// ---- 底部胶囊几何（交接单 §7，与原型 .control-dock 一致）----
constexpr int kDockW = 440;
constexpr int kDockH = 72;
constexpr int kDockPadX = 9;
constexpr int kDockPadTop = 6;
constexpr int kDockPadBottom = 7;
constexpr int kRowGap = 3;        // 两排之间
constexpr int kItemGap = 3;       // 同排按钮之间
constexpr int kZoomRowH = 26;
constexpr int kActionRowH = 30;
constexpr int kBtnW = 32;
constexpr int kBtnH = 30;
constexpr int kPageLabelW = 76;
constexpr int kPercentW = 44;
constexpr int kGridGap = 10;      // 缩放行两列列间距（滑杆 / 百分比）
constexpr int kSepW = 1;
constexpr int kSepH = 16;
constexpr int kSepMargin = 3;     // 分隔线左右外边距
constexpr qreal kIconSize = 17.0; // 普通图标
constexpr qreal kNavIconSize = 19.0;
constexpr qreal kNavIconStroke = 1.8;
constexpr qreal kIconStroke = 1.55;
constexpr qreal kRadius = 5.0;

// ---- Tooltip（交接单 §7「文字提示」）----
constexpr int kTipDelayMs = 400;  // 悬停多久出现
constexpr int kTipPadW = 24;      // 估算宽度：QSS 左右 padding 8+8 + 边框
constexpr int kTipPadH = 16;      // 估算高度：上下 padding 6+6 + 边框
constexpr int kTipEdge = 8;       // 距窗口左右最小留白
constexpr int kTipSlack = 16;     // 预留 Qt 显示时自带的偏移，保证不越出窗口

struct ButtonPalette {
    QColor base = QColor(0, 0, 0, 0);          // 常态底（alpha=0 表示无）
    QColor baseBorder = QColor(0, 0, 0, 0);    // 常态描边
    QColor hover = UiStyle::feedback::hover();   // Hover 底（全局反馈套系）
    QColor press = UiStyle::feedback::press();  // Pressed 底（全局反馈套系）
    QColor checkedBg = QColor(0, 0, 0, 0);      // 锁定 / 选中底（调用点覆盖为 feedback::plate()）
    QColor checkedBorder = QColor(0, 0, 0, 0);  // 锁定 / 选中描边（透明，不留蓝色兜底）
    QColor ink = QColor(0xd9, 0xda, 0xdd);     // 常态前景
    QColor checkedInk;                         // 锁定 / 选中前景（无效则用 ink）
    qreal radius = kRadius;
};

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

void TopBar::focusInEvent(QFocusEvent *e)
{
    const bool byKeyboard = (e->reason() == Qt::TabFocusReason
                             || e->reason() == Qt::BacktabFocusReason
                             || e->reason() == Qt::ShortcutFocusReason);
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
    if (e->type() == QEvent::ShortcutOverride && m_keyboardFocus) {
        auto *ke = static_cast<QKeyEvent *>(e);
        switch (ke->key()) {
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_Space:
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Escape:
            ke->accept();
            return true;
        default:
            break;
        }
    }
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
    if (m_keyboardFocus
        && (e->key() == Qt::Key_Space || e->key() == Qt::Key_Return
            || e->key() == Qt::Key_Enter)
        && !e->isAutoRepeat()) {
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
// 底部控制岛（2026-11-19 定稿：596×44 外壳、14px 圆角长矩形）
// ===========================================================================

namespace {

constexpr int kIslandH = 44;
constexpr qreal kIslandRadius = 14.0;
constexpr qreal kCapsuleRadius = kIslandH / 2.0;   // Capsule：两端全圆（22px）
constexpr int kIslandPadX = 10;      // 左右端内边距（垂直内边距 7 = 44-30 除以 2）
constexpr int kIslandBtn = 30;       // 按钮底板与点击区（含锁定）
constexpr int kIslandNavBtn = 30;    // 上一张/下一张
constexpr int kIslandY = (kIslandH - kIslandBtn) / 2;
constexpr int kIslandInnerGap = 3;
constexpr int kIslandGroupGap = 3;
constexpr int kIslandTrackWide = 120;      // Floating 定稿滑条宽 120（只有宽档带滑杆）
// #124 第二套「长胶囊」三档滑条（对齐 20261216 定稿原型）：宽 248 / 中 164 / 窄 108，
// 均使用 24px 凹槽长胶囊轨道 + 18px 白色圆球，不再画蓝色进度填充。
constexpr int kCapsuleTrackWide = 248;
constexpr int kCapsuleTrackMedium = 164;
constexpr int kCapsuleTrackNarrow = 108;
constexpr int kCapsuleTrackMin = 48;       // 极端窄窗兜底下限
constexpr qreal kCapsuleTrackHeight = 24.0;
constexpr qreal kCapsuleThumbRadius = 9.0;
constexpr qreal kCapsuleActiveThumbRadius = 10.0;
constexpr int kEdgeTrackMax = 320;         // Edge 滑条上限：最大化窗口时两侧留白，不拉到边
constexpr int kEdgeTrackMin = 48;          // Edge 窄档滑条最小可用长度（下限，不收走）
constexpr int kZoomCapsuleW = 52;   // 缩放胶囊：点击在 100% / 适合窗口 间切换
constexpr int kZoomCapsuleH = 30;   // 与按钮同高，8px 圆角（不再是全圆胶囊）
constexpr int kPageValueW = 41;
constexpr int kProgressPadX = 7;     // 进度区左右呼吸位（定稿无内嵌底）

} // namespace

ControlBar::ControlBar(QWidget *parent)
    : QWidget(parent)
{
    setMouseTracking(true);
    setFixedSize(320, kIslandH);
    setGraphicsEffect(new HudEffect(this, kIslandRadius));
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(tr("底部控制栏"));
    setAccessibleDescription(tr("打开、缩略图、缩放、旋转、全屏、上一张、进度、下一张、锁定与更多"));
    m_feedback = new ButtonFeedback(this);
    connect(m_feedback, &ButtonFeedback::changed, this, [this]() { update(); });
    m_tip = new TooltipHint(this);
    m_zoomFade = new QVariantAnimation(this);
    m_zoomFade->setDuration(100);
    m_zoomFade->setStartValue(0.0);
    m_zoomFade->setEndValue(1.0);
    m_zoomFade->setEasingCurve(QEasingCurve::OutCubic);
    connect(m_zoomFade, &QVariantAnimation::valueChanged, this, [this]() { update(); });
    connect(m_zoomFade, &QVariantAnimation::finished, this, [this]() {
        m_prevZoomText.clear();
        update();
    });
    recomputeWidth();
}

void ControlBar::setPage(int current, int total)
{
    m_pageCount = qMax(0, total);
    m_page = m_pageCount > 0 ? qBound(1, current, m_pageCount) : 1;
    update();
}

void ControlBar::setCurrentFileName(const QString &fileName)
{
    if (m_currentFileName == fileName) {
        return;
    }
    m_currentFileName = fileName;
    update();
}

void ControlBar::setLocked(bool locked)
{
    if (m_locked == locked) {
        return;
    }
    m_locked = locked;
    // 锁图标的插值按动作标识保存，与窄窗换档后的按钮位置无关。
    m_feedback->setChecked(static_cast<int>(Action::Lock), locked);
    update();
}

ControlBar::Style ControlBar::styleFromString(const QString &key)
{
    if (key == QLatin1String("capsule"))
        return Style::Capsule;
    if (key == QLatin1String("edge"))
        return Style::Edge;
    return Style::Floating;   // 未知 / 缺省一律回落悬浮，底栏不会消失
}

QString ControlBar::styleKey(Style style)
{
    switch (style) {
    case Style::Capsule: return QStringLiteral("capsule");
    case Style::Edge:    return QStringLiteral("edge");
    case Style::Floating: break;
    }
    return QStringLiteral("floating");
}

void ControlBar::setSavePending(bool pending)
{
    if (m_savePending == pending) {
        return;
    }
    m_savePending = pending;
    recomputeWidth();   // 宽档按钮入 / 出改变岛宽；中窄档只改「更多」菜单内容
    update();
}

void ControlBar::setStyle(Style style)
{
    if (m_style == style) {
        return;
    }
    m_style = style;
    // 投影只属于悬浮外壳：贴边条贴在窗口下沿，投影会被窗口边缘裁掉并与
    // 顶部条的分隔线打架。这里只把投影强度清零，不替换/删除 effect ——
    // MainWindow 持有 HudEffect 指针做显隐淡入淡出，删掉会变悬空指针。
    if (auto *fx = qobject_cast<HudEffect *>(graphicsEffect())) {
        fx->setShadowOpacity(style == Style::Edge ? 0.0 : 1.0);
        fx->invalidateShadow();
    }
    m_tierResolved = false;   // 宽度口径变了，强制按新样式重算
    recomputeWidth();
    update();
}

void ControlBar::setOverviewActive(bool active)
{
    if (m_overviewActive == active) {
        return;
    }
    m_overviewActive = active;
    update();
}

void ControlBar::setGroupingActive(bool active)
{
    if (m_groupingActive == active) {
        return;
    }
    m_groupingActive = active;
    update();
}

void ControlBar::setOpenPickerActive(bool active)
{
    if (m_openPickerActive == active) {
        return;
    }
    m_openPickerActive = active;
    update();
}

QRect ControlBar::openButtonRect() const
{
    const QVector<Item> list = items();
    for (const Item &it : list) {
        if (it.action == Action::Open) {
            return it.rect;
        }
    }
    return QRect();
}

// 总览内外同位置的那颗按钮：总览打开是「分组方式」，关闭是「缩略图栏」。
QRect ControlBar::groupButtonRect() const
{
    for (const Item &it : items()) {
        if (it.action == Action::GroupBy || it.action == Action::List) {
            return it.rect;
        }
    }
    return QRect();
}

void ControlBar::setZoomState(const QString &text, int kind)
{
    if (m_zoomText == text && m_zoomKind == kind) {
        return;
    }
    m_prevZoomText = m_zoomText;
    m_zoomText = text;
    m_zoomKind = kind;
    if (reducedMotion()) {
        m_zoomFade->stop();
        m_prevZoomText.clear();
        update();
        return;
    }
    m_zoomFade->stop();
    m_zoomFade->start();
    update();
}

void ControlBar::setWeakened(bool weakened)
{
    if (m_weakened == weakened) {
        return;
    }
    m_weakened = weakened;
    static_cast<HudEffect *>(graphicsEffect())->setShadowOpacity(weakened ? 0.45 : 1.0);
    update();
}

bool ControlBar::keepVisible() const
{
    // 判定「底岛仍在操作中」时，弹窗必须限定为底岛自己拥有的菜单。
    // QApplication::activePopupWidget() 是全局量：画布右键菜单、设置页 QComboBox
    // 下拉、顶栏三横菜单都会点亮它。旧逻辑只判 != nullptr，等价于「任何弹窗
    // 都算底岛操作中」，于是这些与底岛无关的菜单会把本该隐藏的悬浮岛唤出来。
    // 顶栏已有 isTopBarPopup 做同样的归属判定，这里与之对称、互不影响。
    bool ownPopup = false;
    for (QObject *o = QApplication::activePopupWidget(); o; o = o->parent()) {
        if (o == this || o->property("dockOwnedPopup").toBool()) {
            ownPopup = true;
            break;
        }
    }
    // 其余合法保持条件不变：鼠标真正悬停岛体 / 键盘焦点 / 滑杆拖动。
    // 底部热区与底栏锁定由 MainWindow::updateDockProximity 单独判定。
    return m_keyboardFocus || m_dragging || m_hover >= 0 || ownPopup;
}

// 档位阈值按「该档整条岛的自然宽度 + 左右各 24px 呼吸位」定，
// 这样不会出现「岛比可用宽度还宽」的挤出，也不会过早收掉低频项。
// 宽档沿用 596 定稿；中档收到页码与锁定；窄档只留上一张/下一张/更多。
// 阈值由控件与本地化文案的真实宽度算出，不是浏览器原型里的 650/383 固定值。
namespace {
constexpr int kTierBreath = 24;      // 每侧呼吸位
constexpr int kTierHysteresis = 6;   // 跨档回滞：拉宽回上一档要多出的宽度
} // namespace

int ControlBar::tierLevel() const
{
    return static_cast<int>(m_tier);
}

ControlBar::Tier ControlBar::resolveTier(int availableWidth) const
{
    // 长胶囊先压缩滑条，余量再不足时才进入收纳档。
    const int baseTrack = (m_style == Style::Capsule) ? kCapsuleTrackWide : kIslandTrackWide;
    const int wideThreshold = naturalWidthFor(Tier::Wide, baseTrack) + 2 * kTierBreath;
    const int mediumThreshold = naturalWidthFor(Tier::Medium, 0) + 2 * kTierBreath;
    // 回到更宽档要多 6 逻辑 px：阈值附近拖宽/拖窄不会来回跳档。
    if (availableWidth >= wideThreshold + (m_tier == Tier::Wide ? 0 : kTierHysteresis)) {
        return Tier::Wide;
    }
    if (availableWidth >= mediumThreshold + (m_tier == Tier::Medium ? 0 : kTierHysteresis)) {
        return Tier::Medium;
    }
    return Tier::Narrow;
}

int ControlBar::naturalWidthFor(Tier t, int trackWidth) const
{
    if (!m_layoutKeys.isEmpty()) {
        return customNaturalWidth(t, trackWidth);
    }
    const QVector<Item> list = itemsFor(t, trackWidth);
    if (list.isEmpty()) {
        return 0;
    }
    // 自然宽度只量内容左对齐排到末项右缘的宽度，不含 Edge 整组居中偏移
    // （m_groupOffset 是展示期的水平居中量，不能进档位阈值；否则上一档残留的
    // 居中偏移会把下一档阈值撑大，窄窗回落到中档时被误判成窄档）。
    return list.last().rect.right() + 1 + kIslandPadX - m_groupOffset;
}

void ControlBar::setAvailableWidth(int width)
{
    const int w = qMax(160, width);
    if (m_tierResolved && w == m_availableWidth) {
        return;
    }
    m_availableWidth = w;
    m_tierResolved = true;
    const Tier want = resolveTier(w);
    const bool changed = want != m_tier;
    m_tier = want;
    recomputeWidth();
    if (changed) {
        emit tierChanged(tierLevel());
    }
}

void ControlBar::recomputeWidth()
{
    const bool edge = (m_style == Style::Edge);
    const bool capsule = (m_style == Style::Capsule);
    m_groupOffset = 0;   // 宽度测算先按左端起排，居中偏移在末尾按自然宽反推
    // 宽档带进度滑杆；悬浮两套的中/窄档滑杆收进「更多」。Edge 窄档按口径把
    // 滑条压到最小可用长度（48）继续保留，翻页按钮保持，不整条收走。
    if (m_tier == Tier::Wide) {
        if (edge) {
            // 操作区自然宽（不含滑条）；滑条在剩余宽度内取 [下限, 上限]，
            // 最大化窗口时被上限卡住，两侧留白而不是拉伸到边。
            const int fixed = naturalWidthFor(Tier::Wide, 0);
            m_trackWidth = qBound(kIslandTrackWide, m_availableWidth - fixed, kEdgeTrackMax);
        } else if (capsule) {
            // #124 原型：宽档固定 248px；只有可用宽不足时才收缩（下限 48）。
            m_trackWidth = kCapsuleTrackWide;
        } else {
            m_trackWidth = kIslandTrackWide;
        }
    } else if (edge && m_tier == Tier::Narrow) {
        m_trackWidth = kEdgeTrackMin;
    } else if (capsule) {
        // #124：中档 164 / 窄档 108 都保留凹槽长胶囊滑条。
        m_trackWidth = (m_tier == Tier::Medium) ? kCapsuleTrackMedium
                                                : kCapsuleTrackNarrow;
    } else {
        m_trackWidth = 0;
    }
    int width = naturalWidthFor(m_tier, m_trackWidth);
    // 极窄窗：先缩短轨道（下限 48），保住翻页热区与每个按钮的点击面积。
    if (width > m_availableWidth && m_trackWidth > kCapsuleTrackMin) {
        m_trackWidth = qMax(kCapsuleTrackMin, m_trackWidth - (width - m_availableWidth));
        width = naturalWidthFor(m_tier, m_trackWidth);
    }
    m_preferredWidth = width;
    // 悬浮：任何档位都不得宽于可用宽度（宁可两侧留白，也不让岛被窗口裁掉）；
    // 贴边：外壳任何档位都铺满可用宽度，只有内部按钮组 / 滑条随档位变化并整组居中，
    // 背景板不跟着内容宽度塌成小方块。
    const bool fillWidth = edge;
    setFixedWidth(fillWidth ? m_availableWidth : qMin(width, m_availableWidth));
    // Edge：整组（操作区 + 滑条）在满宽条内水平居中；其余样式从左端起排。
    if (fillWidth) {
        const int total = naturalWidthFor(m_tier, m_trackWidth);
        m_groupOffset = qMax(0, (m_availableWidth - total) / 2 - kIslandPadX);
    }
    update();
}

QVector<ControlBar::Item> ControlBar::items() const
{
    return itemsFor(m_tier, m_trackWidth);
}

// 三档共用同一套动作与状态：换档只改「谁在岛上、谁进更多」，不改任何命令语义。
QVector<ControlBar::Item> ControlBar::itemsFor(Tier t, int trackWidth) const
{
    // 自定义布局：走通用排布（默认布局仍走下面的现行分支，逐像素不变）。
    if (!m_layoutKeys.isEmpty()) {
        return customItems(t, trackWidth);
    }
    QVector<Item> out;
    int x = kIslandPadX + m_groupOffset;
    const int y = kIslandY;
    const bool wide = t == Tier::Wide;
    const bool medium = t == Tier::Medium;
    const bool edge = (m_style == Style::Edge);
    const bool capsule = (m_style == Style::Capsule);
    // 长胶囊三档默认滑条长度（#124）：宽 248 / 中 164 / 窄 108。
    if (capsule && trackWidth <= 0) {
        trackWidth = wide ? kCapsuleTrackWide
                          : (medium ? kCapsuleTrackMedium : kCapsuleTrackNarrow);
    }

    auto place = [&](Action a, int w, int h = kIslandBtn) {
        out.append(Item{ a, QRect(x, y + (kIslandBtn - h) / 2, w, h) });
        x += w;
    };

    // —— 打开 / 总览 / 缩略图（总览内同格位切成「分组方式」）——
    if (wide) {
        place(Action::Open, kIslandBtn);
        x += kIslandInnerGap;
        // 图片总览入口紧挨缩略图条入口（2026-11-19 定稿：打开、总览、缩略图条）。
        // 总览打开后同一格位切成「分组方式」（2026-11-22 派单）：按钮尺寸不变，
        // 退出总览仍回到「缩略图栏」。
        place(Action::Overview, kIslandBtn);
        x += kIslandInnerGap;
        place(m_overviewActive ? Action::GroupBy : Action::List, kIslandBtn);
        x += kIslandGroupGap;
    }

    // —— 缩放：宽/中档保留加减与倍率胶囊；窄档整体进「更多」——
    if (wide || medium) {
        place(Action::ZoomOut, kIslandBtn);
        x += kIslandInnerGap;
        place(Action::ZoomValue, kZoomCapsuleW, kZoomCapsuleH);
        x += kIslandInnerGap;
        place(Action::ZoomIn, kIslandBtn);
        x += kIslandGroupGap;
    }

    // —— 旋转 / 全屏：只有宽档上岛 ——
    if (wide) {
        place(Action::Rotate, kIslandBtn);
        x += kIslandInnerGap;
        // #6 独立「无损保存」钮：有待保存变更时紧跟旋转钮右侧；不进工具栏排序体系。
        if (m_savePending) {
            place(Action::SaveLossless, kIslandBtn);
            x += kIslandInnerGap;
        }
        place(Action::Fullscreen, kIslandBtn);
        x += kIslandGroupGap;
    }

    // issue #44：两种翻页箭头相邻成组，统一排在进度区左侧。
    // 宽档 = Prev → Next → 滑条 → 锁定；中档 = Prev → Next → 页码；
    // 窄档沿用 Prev → Next → 更多（Edge 窄档仍保留最小长度滑条，排在两箭头右侧）。
    place(Action::Prev, kIslandNavBtn, kIslandNavBtn);
    x += kIslandInnerGap;
    place(Action::Next, kIslandNavBtn, kIslandNavBtn);
    // 进度块：宽档是滑条；中档只留页码（滑杆进更多）；窄档连页码一起收走。
    // #124 长胶囊例外：宽/中/窄三档都保留 24px 高凹槽轨道（248/164/108）。
    if (capsule) {
        x += kIslandGroupGap;
        x += kProgressPadX;
        place(Action::PageSlider, trackWidth, qRound(kCapsuleTrackHeight));
        x += 8;
    } else if (wide) {
        x += kIslandGroupGap;
        x += kProgressPadX;
        place(Action::PageSlider, trackWidth);
        // 滑条旁不再常驻张数（两套样式一致），张数改为滑条悬停提示「当前/总张数」。
        x += 8;
    } else if (medium) {
        // 中档没有滑条，页码是唯一的进度读数，保留常驻。
        x += 8;
        place(Action::PageValue, kPageValueW);
    } else if (edge) {
        // Edge 窄档：滑条压到最小长度保留（其余样式窄档整条收进「更多」），
        // 但同样排在两枚翻页箭头右侧。
        x += kIslandGroupGap;
        x += kProgressPadX;
        place(Action::PageSlider, trackWidth);
        x += 8;
    }

    // —— 锁定：宽/中档常驻；窄档收进「更多」——
    if (wide || medium) {
        x += kIslandGroupGap;
        place(Action::Lock, kIslandBtn);
    }

    // #6 待保存态：中/窄档也把「无损保存」留在岛上、与「更多」并列直接可点，
    // 不收进「更多」菜单（宽档在旋转钮右侧，见上方宽档分支）。命中区同 kIslandBtn。
    if (!wide && m_savePending) {
        x += kIslandGroupGap;
        place(Action::SaveLossless, kIslandBtn);
    }

    // —— 更多：中/窄档的兜底入口，永远排在最后 ——
    if (!wide) {
        x += kIslandGroupGap;
        place(Action::More, kIslandBtn);
    }

    return out;
}

// ==================== #9 底栏自定义布局 ====================
namespace {
// 竖分隔线：1px 线 + 两侧各 6px，作为布局元素参与排布，可重复。
constexpr int kSepWidth = 13;
} // namespace

ControlBar::Action ControlBar::actionForKey(const QString &key)
{
    using namespace DockLayout;
    if (key == QLatin1String(Key::Open))        return Action::Open;
    if (key == QLatin1String(Key::Overview))    return Action::Overview;
    if (key == QLatin1String(Key::List))        return Action::List;
    if (key == QLatin1String(Key::ZoomOut))     return Action::ZoomOut;
    if (key == QLatin1String(Key::ZoomValue))   return Action::ZoomValue;
    if (key == QLatin1String(Key::ZoomIn))      return Action::ZoomIn;
    if (key == QLatin1String(Key::Rotate))      return Action::Rotate;
    if (key == QLatin1String(Key::SaveLossless)) return Action::SaveLossless;
    if (key == QLatin1String(Key::Fullscreen))  return Action::Fullscreen;
    if (key == QLatin1String(Key::Lock))        return Action::Lock;
    return Action::Command;
}

void ControlBar::setButtonLayout(const QStringList &keys)
{
    // 空表 = 未自定义，必须留在出厂分支。注意 DockLayout::sanitize({}) 只返回
    // 「翻页组 + 锁」的骨架，若直接套用，首启（配置为空）或「恢复默认」后重启
    // 会把四钮与整组缩放抹掉，底栏只剩翻页和锁。
    if (keys.isEmpty()) {
        if (m_layoutKeys.isEmpty())
            return;
        m_layoutKeys.clear();
        m_hiddenCache.clear();
        recomputeWidth();
        update();
        return;
    }
    const QStringList clean = DockLayout::sanitize(keys);
    // 与出厂序相同 = 未自定义：存空，让 itemsFor 继续走现行分支。
    const QStringList want = DockLayout::isDefault(clean) ? QStringList() : clean;
    if (want == m_layoutKeys)
        return;
    m_layoutKeys = want;
    m_hiddenCache.clear();
    recomputeWidth();
    update();
}

QStringList ControlBar::buttonLayout() const
{
    return m_layoutKeys.isEmpty() ? DockLayout::defaultOrder() : m_layoutKeys;
}

QStringList ControlBar::hiddenKeys() const
{
    return m_layoutKeys.isEmpty() ? QStringList() : m_hiddenCache;
}

QString ControlBar::buttonLayoutDump() const
{
    QStringList keys;
    for (const Item &it : items()) {
        if (!it.key.isEmpty())
            keys << it.key;
        else if (it.action == Action::Separator)
            keys << QStringLiteral("sep");
    }
    return keys.join(QLatin1Char(','));
}

QRect ControlBar::itemRectFor(const QString &key) const
{
    for (const Item &it : items()) {
        if (it.key == key)
            return it.rect;
    }
    return QRect();
}

// 不裁剪的自然宽度：档位阈值按「整排内容」算，避免自定义后窄窗误判宽档。
int ControlBar::customNaturalWidth(Tier t, int trackWidth) const
{
    const bool wide = t == Tier::Wide;
    const bool medium = t == Tier::Medium;
    int w = kIslandPadX * 2;
    for (const QString &key : m_layoutKeys) {
        if (key == QLatin1String(DockLayout::Key::Separator)) {
            w += kSepWidth;
        } else if (key == QLatin1String(DockLayout::Key::Pager)) {
            w += wide ? (kIslandBtn + 8 + trackWidth + 8 + kIslandBtn)
                      : (medium ? (kIslandBtn + 8 + kPageValueW + 8 + kIslandBtn)
                                : (kIslandBtn + 8 + kIslandBtn));
        } else if (key == QLatin1String(DockLayout::Key::SaveLossless)) {
            if (m_savePending)
                w += kIslandBtn + kIslandInnerGap;
        } else if (key == QLatin1String(DockLayout::Key::ZoomValue)) {
            w += kZoomCapsuleW + kIslandInnerGap;
        } else {
            w += kIslandBtn + kIslandInnerGap;
        }
    }
    return w;
}

QVector<ControlBar::Item> ControlBar::customItems(Tier t, int trackWidth) const
{
    QVector<Item> out;
    m_hiddenCache.clear();
    const bool wide = t == Tier::Wide;
    const bool medium = t == Tier::Medium;
    // 中/窄档放不下的普通动作收进「更多」；翻页组与锁是骨架，优先保。
    const int budget = qMax(220, m_availableWidth - 2 * kIslandPadX);
    int x = kIslandPadX + m_groupOffset;
    const int y = kIslandY;

    auto fits = [&](int w) { return x + w + kIslandPadX <= budget; };
    auto place = [&](Action a, const QString &key, int w, int h) {
        out.append(Item{ a, QRect(x, y + (kIslandBtn - h) / 2, w, h), key });
        x += w;
    };
    auto gap = [&]() {
        if (!out.isEmpty() && out.last().action != Action::Separator)
            x += kIslandInnerGap;
    };

    for (const QString &key : m_layoutKeys) {
        if (key == QLatin1String(DockLayout::Key::Separator)) {
            // 首尾与连续多余的分隔线不画（数据层已去掉，这里再兜一次）。
            if (out.isEmpty() || out.last().action == Action::Separator)
                continue;
            if (!fits(kSepWidth))
                continue;
            place(Action::Separator, QString(), kSepWidth, kIslandBtn);
            continue;
        }

        if (key == QLatin1String(DockLayout::Key::Pager)) {
            gap();
            if (wide) {
                int track = trackWidth;
                int need = kIslandBtn + 8 + track + 8 + kIslandBtn;
                if (!fits(need)) {
                    // 先压滑条，再不行退成「上一张 / 下一张」。
                    track = qBound(48, budget - x - kIslandPadX - kIslandBtn * 2 - 16, track);
                    need = kIslandBtn + 8 + track + 8 + kIslandBtn;
                }
                if (fits(need)) {
                    place(Action::Prev, QString(), kIslandBtn, kIslandBtn);
                    x += 8;
                    place(Action::PageSlider, QString(), track, kIslandBtn);
                    x += 8;
                    place(Action::Next, QString(), kIslandBtn, kIslandBtn);
                } else {
                    place(Action::Prev, QString(), kIslandBtn, kIslandBtn);
                    x += 8;
                    place(Action::Next, QString(), kIslandBtn, kIslandBtn);
                }
            } else if (medium && fits(kIslandBtn + 8 + kPageValueW + 8 + kIslandBtn)) {
                place(Action::Prev, QString(), kIslandBtn, kIslandBtn);
                x += 8;
                place(Action::PageValue, QString(), kPageValueW, kIslandBtn);
                x += 8;
                place(Action::Next, QString(), kIslandBtn, kIslandBtn);
            } else {
                place(Action::Prev, QString(), kIslandBtn, kIslandBtn);
                x += 8;
                place(Action::Next, QString(), kIslandBtn, kIslandBtn);
            }
            continue;
        }

        const Action a = actionForKey(key);
        if (a == Action::SaveLossless && !m_savePending)
            continue;   // 条件动作：没有待保存变更时不占位

        const int w = (a == Action::ZoomValue) ? kZoomCapsuleW : kIslandBtn;
        // 底栏锁是固定末端的骨架，窄档也保留（其余普通动作窄档一律进「更多」）。
        const bool skeleton = (a == Action::Lock);
        const int gx = x;
        gap();
        if ((!fits(w) || (t == Tier::Narrow && !skeleton))) {
            if (!m_hiddenCache.contains(key))
                m_hiddenCache << key;
            x = gx;                 // 没放成，退回刚才加的间隔
            continue;
        }
        place(a, key, w, kIslandBtn);
    }

    // 有收起的项才出现「更多」。
    if (!m_hiddenCache.isEmpty()) {
        if (!out.isEmpty())
            x += kIslandGroupGap;
        if (fits(kIslandBtn))
            place(Action::More, QString(), kIslandBtn, kIslandBtn);
        else if (out.isEmpty())
            place(Action::More, QString(), kIslandBtn, kIslandBtn);
    }

    // 末尾分隔线不该出现（锁固定末端时数据层已保证）。
    while (!out.isEmpty() && out.last().action == Action::Separator)
        out.removeLast();
    return out;
}

QVector<int> ControlBar::hiddenActionIds() const
{
    QVector<int> out;
    const bool wide = m_tier == Tier::Wide;
    const bool medium = m_tier == Tier::Medium;
    const bool edge = (m_style == Style::Edge);
    if (!wide) {
        out << 0 << 1 << 2;   // 打开 / 总览 / 缩略图或分组
    }
    if (!wide && !medium) {
        out << 3 << 4 << 5;   // 缩小 / 倍率 / 放大
    }
    if (!wide) {
        out << 6 << 7;        // 旋转 / 全屏
        // 进度滑杆：Edge 窄档压到 48 保留；长胶囊三档都保留（#124）；其余样式非宽档收走。
        if (!(edge && m_tier == Tier::Narrow) && m_style != Style::Capsule)
            out << 9;
    }
    // #6 「无损保存」在中/窄档待保存态也直接上岛（见 itemsFor），不进「更多」；
    // 非待保存态该按钮本就不存在，无需藏入菜单。
    if (m_tier == Tier::Narrow) {
        out << 10 << 12;      // 页码 / 锁定
    }
    return out;
}

QRect ControlBar::moreButtonRect() const
{
    for (const Item &it : items()) {
        if (it.action == Action::More) {
            return it.rect;
        }
    }
    return QRect();
}

void ControlBar::focusMore()
{
    const QVector<Item> list = items();
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].action == Action::More) {
            // 用 TabFocusReason：菜单返回属于键盘续接，focusInEvent 才不会把
            // 焦点位打回 -1；随后把位置钉在「更多」上。
            setFocus(Qt::TabFocusReason);
            m_keyboardFocus = true;
            m_focus = i;
            m_feedback->setHover(i);
            update();
            return;
        }
    }
}

bool ControlBar::moreFocusHeld() const
{
    const QVector<Item> list = items();
    // 只看自己的键盘焦点位：离屏冒烟里窗口不是活动窗口，hasFocus() 恒为 false，
    // 但焦点环已按 m_keyboardFocus 绘出（截图可核对）。
    return m_keyboardFocus && m_focus >= 0 && m_focus < list.size()
           && list[m_focus].action == Action::More;
}

QString ControlBar::layoutDump() const{
    QStringList hidden;
    for (int id : hiddenActionIds()) {
        hidden << QString::number(id);
    }
    const QRect more = moreButtonRect();
    // 可见条目落点（枚举序 : x,y,w,h），供 #6 底栏按钮落位与点击区取证。
    QStringList itemParts;
    for (const Item &it : items()) {
        itemParts << QStringLiteral("%1:%2,%3,%4,%5")
                         .arg(static_cast<int>(it.action))
                         .arg(it.rect.x()).arg(it.rect.y())
                         .arg(it.rect.width()).arg(it.rect.height());
    }
    return QStringLiteral("style=%1 tier=%2 avail=%3 width=%4 track=%5 hidden=[%6] more=%7,%8,%9,%10 kbd=%11 focus=%12 savePending=%13 items=[%14]")
        .arg(styleKey(m_style))
        .arg(tierLevel())
        .arg(m_availableWidth)
        .arg(width())
        .arg(m_trackWidth)
        .arg(hidden.join(u','))
        .arg(more.x())
        .arg(more.y())
        .arg(more.width())
        .arg(more.height())
        .arg(m_keyboardFocus ? 1 : 0)
        .arg(m_focus)
        .arg(m_savePending ? 1 : 0)
        .arg(itemParts.join(u'|'));
}

// 进度块外框（滑杆 + 页码 + 左右内边距）。
QRect ControlBar::progressRect() const
{
    QRect track;
    QRect page;
    for (const Item &it : items()) {
        if (it.action == Action::PageSlider) {
            track = it.rect;
        } else if (it.action == Action::PageValue) {
            page = it.rect;
        }
    }
    if (track.isNull() || page.isNull()) {
        return QRect();
    }
    return QRect(track.left() - kProgressPadX, kIslandY - 3,
                 page.right() + kProgressPadX - (track.left() - kProgressPadX) + 1,
                 kIslandBtn + 6);
}

QRect ControlBar::sliderRect() const
{
    const QVector<Item> list = items();
    for (const Item &it : list) {
        if (it.action == Action::PageSlider) {
            return it.rect;
        }
    }
    return QRect();
}

int ControlBar::hitIndex(const QPoint &pos) const
{
    const QVector<Item> list = items();
    for (int i = 0; i < list.size(); ++i) {
        if (list[i].rect.contains(pos)) {
            return i;
        }
    }
    return -1;
}

int ControlBar::clampedPage(int page) const
{
    return qBound(1, page, qMax(1, m_pageCount));
}

int ControlBar::sliderPageFromX(int x) const
{
    const QRect track = sliderRect();
    if (track.isNull()) {
        return m_page;
    }
    const qreal inset = sliderInset();
    const qreal left = track.left() + inset;
    const qreal right = track.right() - inset;
    const qreal ratio = qBound(0.0, (x - left) / qMax(1.0, right - left), 1.0);
    const int maxPage = qMax(1, m_pageCount);
    return qBound(1, qRound(1.0 + ratio * (maxPage - 1)), maxPage);
}

qreal ControlBar::sliderInset() const
{
    // 长胶囊的白色圆球半径 9-10px，滑块圆心距轨道两端 12px，避免压出圆角。
    return (m_style == Style::Capsule) ? 12.0 : 7.0;
}

void ControlBar::showCapsulePageWhileDragging()
{
    // #115：三形态统一——悬停 / 拖拽进度滑条时弹出「N / Total · 文件名」浮标。
    if (m_dragging) {
        const QRect track = sliderRect();
        if (track.isValid()) {
            m_tip->hover(tipText(Action::PageSlider), mapToGlobal(track.center()), true);
        }
    }
}

QString ControlBar::tipText(Action action) const
{
    switch (action) {
    case Action::Open: return tr("打开");
    case Action::List: return tr("缩略图栏");
    case Action::GroupBy: return tr("分组方式");
    case Action::Overview: return tr("图片总览");
    case Action::ZoomOut: return m_overviewActive ? tr("缩小缩略图") : tr("缩小");
    case Action::ZoomValue:
        // 总览态（kind=3）：胶囊只显示缩略图档位，点击不循环切画布。
        if (m_zoomKind == 3) return tr("缩略图大小");
        // 提示跟着下一步操作走：100% 时点它去适合窗口，其余状态都先回原始尺寸。
        return m_zoomKind == 1 ? tr("适合窗口") : tr("查看原始尺寸（100%）");
    case Action::ZoomIn: return m_overviewActive ? tr("放大缩略图") : tr("放大");
    case Action::Rotate: return tr("旋转：左键逆时针 90°，右键顺时针 90°");
    case Action::SaveLossless: return tr("无损保存：把当前旋转 / 翻转写回原文件（不改压缩数据）");
    case Action::Fullscreen: return tr("全屏 / 还原 (F11)");
    case Action::Prev: return tr("上一张图片 (←)");
    case Action::PageSlider: {
        // #115：滑条旁不常驻数字，悬停 / 拖拽弹出「N / Total · 文件名」浮标。
        const QString base = QStringLiteral("%1 / %2")
                                 .arg(clampedPage(m_page))
                                 .arg(qMax(1, m_pageCount));
        return m_currentFileName.isEmpty()
                   ? base
                   : QStringLiteral("%1 · %2").arg(base, m_currentFileName);
    }
    case Action::PageValue: return tr("当前页码 / 总页数");
    case Action::Next: return tr("下一张图片 (→)");
    case Action::Lock: return tr("保持底部控制栏显示");
    case Action::More: return tr("更多命令");
    case Action::Command: return QString();   // 按 key 取提示，见 keyTip()
    default: break;
    }
    return QString();
}

void ControlBar::applyPageFromX(int x)
{
    const int page = sliderPageFromX(x);
    if (page == m_page) {
        return;
    }
    m_page = page;
    update();
    if (m_dragging && (!m_previewClock.isValid() || m_previewClock.elapsed() >= 60)) {
        m_previewClock.restart();
        emit pagePreviewRequested(m_page);
    }
}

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

void ControlBar::activate(Action action, Qt::MouseButton button, const QString &key)
{
    switch (action) {
    case Action::Command:
        // 自定义布局的普通动作：只上报语义 key，由宿主换算成 CommandCatalog 里
        // 已有的命令，不新增命令体系、不改命令 ID。
        if (!key.isEmpty())
            emit commandRequested(key);
        break;
    case Action::Open: emit openClicked(); break;
    case Action::List: emit listClicked(); break;
    case Action::GroupBy: emit groupByClicked(); break;
    case Action::Overview: emit overviewClicked(); break;
    case Action::ZoomIn: emit zoomInClicked(); break;
    case Action::ZoomOut: emit zoomOutClicked(); break;
    case Action::ZoomValue: emit zoomToggleClicked(); break;
    case Action::Rotate:
        if (button == Qt::RightButton) {
            emit rotateRightClicked();
        } else {
            emit rotateLeftClicked();
        }
        break;
    case Action::SaveLossless: emit saveLosslessClicked(); break;
    case Action::Fullscreen: emit fullscreenClicked(); break;
    case Action::Prev:
        if (button == Qt::RightButton) emit prev10Clicked();
        else if (button == Qt::MiddleButton) emit prevFolderClicked();
        else emit prevClicked();
        break;
    case Action::Next:
        if (button == Qt::RightButton) emit next10Clicked();
        else if (button == Qt::MiddleButton) emit nextFolderClicked();
        else emit nextClicked();
        break;
    case Action::Lock: emit lockToggled(); break;
    case Action::More: {
        const QRect r = moreButtonRect();
        emit moreClicked(r.isNull() ? mapToGlobal(QPoint(width() / 2, 0))
                                    : mapToGlobal(r.center()));
        break;
    }
    default: break;
    }
}

QString ControlBar::keyTip(const QString &key) const
{
    using namespace DockLayout;
    if (key == QLatin1String(Key::Open))         return tr("打开");
    if (key == QLatin1String(Key::Overview))     return tr("图片总览");
    if (key == QLatin1String(Key::List))         return tr("缩略图栏");
    if (key == QLatin1String(Key::ZoomOut))      return tr("缩小");
    if (key == QLatin1String(Key::ZoomValue))    return tr("缩放比例");
    if (key == QLatin1String(Key::ZoomIn))       return tr("放大");
    if (key == QLatin1String(Key::Rotate))       return tr("向左旋转 90°");
    if (key == QLatin1String(Key::RotateRight))  return tr("向右旋转 90°");
    if (key == QLatin1String(Key::SaveLossless)) return tr("无损保存");
    if (key == QLatin1String(Key::Fullscreen))   return tr("全屏 / 还原");
    if (key == QLatin1String(Key::Delete))       return tr("删除");
    if (key == QLatin1String(Key::Copy))         return tr("复制图片");
    if (key == QLatin1String(Key::SaveAs))       return tr("另存为");
    if (key == QLatin1String(Key::Print))        return tr("打印");
    if (key == QLatin1String(Key::Info))         return tr("图片信息");
    if (key == QLatin1String(Key::Reveal))       return tr("定位文件");
    if (key == QLatin1String(Key::Resize))       return tr("调整大小");
    if (key == QLatin1String(Key::Pin))          return tr("窗口置顶");
    if (key == QLatin1String(Key::Borderless))   return tr("无边框查看");
    if (key == QLatin1String(Key::Bookmark))     return tr("添加书签");
    if (key == QLatin1String(Key::OpenWith))     return tr("用图像编辑器打开");
    if (key == QLatin1String(Key::Separator))    return tr("分隔线");
    return QString();
}

void ControlBar::probeHover(int index){
    m_hover = index;
    m_feedback->setHover(index);
    const QVector<Item> list = items();
    if (index >= 0 && index < list.size()) {
        m_tip->hover(tipText(list[index].action),
                     mapToGlobal(list[index].rect.center()));
    }
    update();
}

void ControlBar::probePress(int index)
{
    m_press = index;
    m_feedback->setPressed(index);
    update();
}

void ControlBar::moveFocus(int step)
{
    const int n = items().size();
    if (n <= 0) {
        return;
    }
    const int next = (m_focus < 0) ? (step > 0 ? 0 : n - 1) : m_focus + step;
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

void ControlBar::mousePressEvent(QMouseEvent *e)
{
    m_tip->hideNow();
    const QVector<Item> list = items();
    const int idx = hitIndex(e->pos());
    const Action action = (idx >= 0 && idx < list.size()) ? list[idx].action : Action::None;

    if (e->button() == Qt::RightButton) {
        // 右键语义全部在本栏消费掉：不 accept 的话松开右键会继续向上冒泡，
        // 主窗口 contextMenuEvent 会在旋转/翻页按钮上弹出画布右键菜单。
        if (action == Action::Prev) { e->accept(); emit prev10Clicked(); return; }
        if (action == Action::Next) { e->accept(); emit next10Clicked(); return; }
        if (action == Action::Rotate) { e->accept(); emit rotateRightClicked(); return; }
    }
    if (e->button() == Qt::MiddleButton) {
        if (action == Action::Prev) { emit prevFolderClicked(); return; }
        if (action == Action::Next) { emit nextFolderClicked(); return; }
    }
    if (e->button() == Qt::LeftButton) {
        if (m_keyboardFocus) {
            m_keyboardFocus = false;
            m_focus = -1;
        }
        m_press = idx;
        m_feedback->setPressed(idx);
        if (action == Action::PageSlider && sliderEnabled()) {
            m_dragging = true;
            m_pressPage = m_page;
            m_previewClock.invalidate();
            applyPageFromX(e->pos().x());
            showCapsulePageWhileDragging();
            return;
        }
        update();
    }
    QWidget::mousePressEvent(e);
}

void ControlBar::contextMenuEvent(QContextMenuEvent *event)
{
    // 底栏任何一处右击都不该把画布右键菜单弹出来：右键在这里只表达按钮语义
    // （旋转 / 跨 10 张翻页），空白区域的右键同样静默消费。显式 accept 后
    // QWidget 不再向上转发，主窗口收不到这次 QContextMenuEvent。
    event->accept();
}

void ControlBar::mouseReleaseEvent(QMouseEvent *e)
{
    m_capsulePointer = e->position();
    const int pressedIndex = m_press;
    m_press = -1;
    m_feedback->setPressed(-1);
    if (m_dragging) {
        m_dragging = false;
        const QRect track = sliderRect();
        m_tip->hideNow();
        if (track.contains(e->pos())) {
            m_tip->hover(tipText(Action::PageSlider), mapToGlobal(track.center()));
        }
        update();
        if (pressedIndex >= 0 && pressedIndex < items().size()
            && items()[pressedIndex].action == Action::PageSlider
            && m_page != m_pressPage) {
            emit pageRequested(m_page);
        }
        m_pressPage = m_page;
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
        activate(list[pressedIndex].action, e->button(), list[pressedIndex].key);
    }
    QWidget::mouseReleaseEvent(e);
}

void ControlBar::mouseMoveEvent(QMouseEvent *e)
{
    m_capsulePointer = e->position();
    if (m_dragging && (e->buttons() & Qt::LeftButton)) {
        applyPageFromX(e->pos().x());
        showCapsulePageWhileDragging();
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
    if (m_hover >= 0 && list[m_hover].action == Action::PageSlider) {
        setCursor(sliderEnabled() ? Qt::SizeHorCursor : Qt::ArrowCursor);
    } else {
        setPointerCursor(this, m_hover >= 0);
    }
    if (e->buttons() != Qt::NoButton) {
        m_tip->hideNow();
    } else if (m_hover >= 0) {
        const Item &it = list.at(m_hover);
        // 锁 / 旋转 / 滑条：提示锚定在控件中央，滑条提示落在轨道正上方；
        // 其余按钮跟随指针。
        const bool centered = (it.action == Action::Lock || it.action == Action::Rotate
                               || it.action == Action::PageSlider);
        const QPoint anchor = centered ? mapToGlobal(it.rect.center())
                                       : e->globalPosition().toPoint();
        const QString tip = (it.action == Action::Command) ? keyTip(it.key)
                                                           : tipText(it.action);
        m_tip->hover(tip, anchor);
    } else {
        m_tip->hideNow();
    }
    update();
    QWidget::mouseMoveEvent(e);
}

void ControlBar::leaveEvent(QEvent *)
{
    m_capsulePointer = QPointF(-1, -1);
    m_hover = -1;
    m_feedback->setHover(-1);
    setPointerCursor(this, false);
    m_tip->hideNow();
    update();
}

void ControlBar::focusInEvent(QFocusEvent *e)
{
    const bool byKeyboard = (e->reason() == Qt::TabFocusReason
                             || e->reason() == Qt::BacktabFocusReason
                             || e->reason() == Qt::ShortcutFocusReason);
    m_keyboardFocus = byKeyboard;
    m_focus = byKeyboard ? 0 : -1;
    if (byKeyboard) {
        m_feedback->setHover(m_focus);
    }
    update();
    QWidget::focusInEvent(e);
}

void ControlBar::focusOutEvent(QFocusEvent *e)
{
    m_capsulePointer = QPointF(-1, -1);
    m_focus = -1;
    m_keyboardFocus = false;
    m_press = -1;
    m_dragging = false;
    m_feedback->reset();
    m_tip->hideNow();
    update();
    QWidget::focusOutEvent(e);
}

bool ControlBar::event(QEvent *e)
{
    if (e->type() == QEvent::ShortcutOverride && m_keyboardFocus) {
        auto *ke = static_cast<QKeyEvent *>(e);
        switch (ke->key()) {
        case Qt::Key_Left:
        case Qt::Key_Right:
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_Space:
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Escape:
            ke->accept();
            return true;
        default:
            break;
        }
    }
    return QWidget::event(e);
}

void ControlBar::keyPressEvent(QKeyEvent *e)
{
    if (!m_keyboardFocus) {
        QWidget::keyPressEvent(e);
        return;
    }
    if (m_focus >= 0 && m_focus < items().size()
        && items()[m_focus].action == Action::PageSlider) {
        if (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right) {
            const int step = e->key() == Qt::Key_Left ? -1 : 1;
            if (sliderEnabled()) {
                const int page = clampedPage(m_page + step);
                if (page != m_page) {
                    m_page = page;
                    update();
                    emit pageRequested(m_page);
                }
            }
            e->accept();
            return;
        }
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

void ControlBar::keyReleaseEvent(QKeyEvent *e)
{
    if (m_keyboardFocus
        && (e->key() == Qt::Key_Space || e->key() == Qt::Key_Return
            || e->key() == Qt::Key_Enter)
        && !e->isAutoRepeat()) {
        const int i = m_press;
        m_press = -1;
        m_feedback->setPressed(-1);
        update();
        const QVector<Item> list = items();
        if (i >= 0 && i == m_focus && i < list.size() && list[i].action != Action::PageSlider) {
            activate(list[i].action, Qt::LeftButton, list[i].key);
        }
        e->accept();
        return;
    }
    QWidget::keyReleaseEvent(e);
}

void ControlBar::wheelEvent(QWheelEvent *e)
{
    m_tip->hideNow();
    const QVector<Item> list = items();
    const int idx = hitIndex(e->position().toPoint());
    const bool onSlider = (idx >= 0 && idx < list.size()
                           && list[idx].action == Action::PageSlider);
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

PlayBar::PlayBar(QWidget *parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_NoSystemBackground);
    setFocusPolicy(Qt::NoFocus);
    setFixedHeight(kPlayBarH);
    setGraphicsEffect(new HudEffect(this, kPlayBarRadius));
    setAccessibleName(tr("动画播放控制栏"));
    setAccessibleDescription(tr("首帧、上一帧、播放暂停、下一帧、末帧、复制当前帧与帧进度滑条"));
    m_feedback = new ButtonFeedback(this);
    connect(m_feedback, &ButtonFeedback::changed, this, [this]() { update(); });
    m_tip = new TooltipHint(this);
}

int PlayBar::preferredWidth() const
{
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
    default: break;
    }
}

void PlayBar::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    const QRectF capsule(0.5, 0.5, width() - 1.0, kPlayBarH - 1.0);
    p.setPen(QPen((UiStyle::isLight() ? QColor(0, 0, 0, 28) : QColor(255, 255, 255, 30)), 1));
    p.setBrush(UiStyle::isLight() ? QColor(250, 250, 251, 242)
                                  : QColor(31, 32, 35, 227));
    p.drawRoundedRect(capsule, kPlayBarRadius, kPlayBarRadius);

    const QVector<Item> list = items();
    const QColor ink = QColor(QString::fromLatin1(UiStyle::pick("#d7d9dc", "#26282a")));
    const QColor accent = UiStyle::accent();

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
