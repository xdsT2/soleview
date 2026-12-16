#pragma once

#include <QColor>
#include <QGraphicsEffect>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QWidget>

#include <functional>

#include "UiStyle.h"

// #115 主界面 Apple HIG 融合层（2026-12-16 定稿原型）：
// 左右 HUD / HDR 弹层 / 右键与汉堡菜单共用的材质、文字、强调与语义色。
// 原型取值：--sv-glass-strong（深 32,32,37@0.88 / 浅 252,252,254@0.93）、
// --sv-card、--sv-hairline、--sv-hover、--sv-accent（深 #0A84FF / 浅 #007AFF）。
// 暂不直接改 UiStyle.h（只读共享头）；Wave 2 可把这组常量整体上提到 UiStyle。
namespace HudStyle {
inline bool light() { return UiStyle::isLight(); }
inline QColor rgba(int r, int g, int b, int a) { return QColor(r, g, b, a); }

inline QColor glassTint()    { return light() ? rgba(252, 252, 254, 237) : rgba(32, 32, 37, 224); }
inline QColor glassSolid()   { return light() ? rgba(250, 250, 252, 255) : rgba(26, 26, 30, 255); }
inline QColor glassBorder()  { return light() ? rgba(0, 0, 0, 22) : rgba(255, 255, 255, 23); }
inline QColor glassSpecular(){ return light() ? rgba(255, 255, 255, 210) : rgba(255, 255, 255, 40); }

inline QColor cardBg()       { return light() ? rgba(0, 0, 0, 8) : rgba(255, 255, 255, 13); }
inline QColor cardBorder()   { return light() ? rgba(0, 0, 0, 18) : rgba(255, 255, 255, 19); }
inline QColor hairline()     { return light() ? rgba(0, 0, 0, 22) : rgba(255, 255, 255, 23); }
inline QColor hover()        { return light() ? rgba(0, 0, 0, 17) : rgba(255, 255, 255, 23); }
inline QColor press()        { return light() ? rgba(0, 0, 0, 28) : rgba(255, 255, 255, 38); }

inline QColor text()         { return light() ? rgba(24, 24, 28, 235) : rgba(255, 255, 255, 235); }
inline QColor secondary()    { return light() ? rgba(24, 24, 28, 148) : rgba(245, 245, 247, 158); }
inline QColor tertiary()     { return light() ? rgba(24, 24, 28, 100) : rgba(245, 245, 247, 102); }

inline QColor accent()       { return UiStyle::color(UiStyle::pick("#0a84ff", "#007aff")); }
inline QColor accentHi()     { return UiStyle::color(UiStyle::pick("#3898ff", "#0066d6")); }
inline QColor accentSoft()   { return light() ? rgba(0, 122, 255, 36) : rgba(10, 132, 255, 51); }
inline QColor accentRing()   { return light() ? rgba(0, 122, 255, 140) : rgba(10, 132, 255, 173); }
inline QColor accentBorder() { return light() ? rgba(0, 122, 255, 115) : rgba(10, 132, 255, 120); }
inline QColor onAccent()     { return QColor(255, 255, 255); }

inline QColor danger()       { return UiStyle::color(UiStyle::pick("#ff453a", "#ff3b30")); }
inline QColor dangerSoft()   { return light() ? rgba(255, 59, 48, 31) : rgba(255, 69, 58, 41); }
inline QColor green()        { return UiStyle::color(UiStyle::pick("#30d158", "#28cd41")); }
inline QColor greenSoft()    { return light() ? rgba(40, 205, 65, 31) : rgba(48, 209, 88, 36); }
inline QColor amber()        { return UiStyle::color(UiStyle::pick("#ff9f0a", "#ff9500")); }
inline QColor purple()       { return UiStyle::color(UiStyle::pick("#bf5af2", "#af52de")); }
inline QColor blue()         { return accent(); }

inline QColor switchOff()    { return rgba(120, 120, 128, 87); }
inline QColor knob()         { return QColor(255, 255, 255); }

inline QColor menuGlass()    { return light() ? rgba(252, 252, 254, 235) : rgba(34, 34, 38, 235); }
inline QColor menuSolid()    { return light() ? rgba(251, 251, 253, 255) : rgba(30, 30, 34, 255); }
inline QColor menuBorder()   { return light() ? rgba(0, 0, 0, 31) : rgba(255, 255, 255, 36); }
inline QColor menuShortcut() { return light() ? rgba(24, 24, 28, 125) : rgba(245, 245, 247, 135); }
} // namespace HudStyle

// 画布浮层共用外壳（派单 2026-11-14「Tab 信息与 PSD 图层浮层标准统一」）。
// 以信息浮层（MetadataPanel）2026-11-13 定稿为唯一基准，三件套供两块浮层共用：
//   HudBackdrop    底板：12px 圆角 + 1px 边界自绘。磨砂材质开（UiStyle::blurMaterial，
//                  设置页「磨砂材质（右键菜单与信息浮层）」）时对画布视口做区域渲染
//                  → 盒式模糊 ≈20px → 叠 #212121@91% 染色；关/采样不可用回退实底。
//                  采样在事件循环里异步做（源每次 Paint 只标记脏 + 120ms 节流），
//                  paintEvent 里绝不递归 render。
//   HudEffect      常驻特效：静息只画缓存投影（向下 5 / 模糊 18 / 强度随主题）；
//                  progress 0→1 开启（可带左上原点 0.99→1 缩放），关闭只动 progress。
//   HudToolButton  标题栏 28×28 热区按钮（复制 / 关闭）：自绘悬停底、按下加深与
//                  键盘焦点环；焦点环只在键盘导航（Tab/Backtab/Shortcut 原因）时
//                  出现，鼠标点击不取焦点（TabFocus 策略），画布焦点得以保留。
// 开合动效（110ms 开 / 85ms 关 / 系统减少动效直切）由 hudAnimateShow /
// hudAnimateDismiss 提供，两块浮层不得各写一套。

class HudBackdrop : public QWidget
{
    Q_OBJECT
public:
    explicit HudBackdrop(QWidget *parent = nullptr);

    void setSource(QWidget *src);
    void invalidate();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void resample();

    QTimer m_resampleTimer;
    QPointer<QWidget> m_source;
    QImage m_blurred;
    QPoint m_sampleOffset;
    bool m_dirty = false;
};

class HudEffect : public QGraphicsEffect
{
    Q_OBJECT
    Q_PROPERTY(qreal opacity READ progress WRITE setProgress)
public:
    explicit HudEffect(QObject *parent = nullptr, qreal radius = -1.0);
    void setShadowOpacity(qreal opacity) { m_shadowOpacity = opacity; update(); }

    void setProgress(qreal v);
    qreal progress() const { return m_progress; }
    void setScaleOn(bool on) { m_scaleOn = on; }
    void invalidateShadow() { m_shadow = QImage(); update(); }

protected:
    QRectF boundingRectFor(const QRectF &r) const override;
    void draw(QPainter *painter) override;

private:
    void rebuildShadow(const QRectF &src, QPainter *painter);

    QImage m_shadow;
    qreal m_keyW = -1;
    qreal m_keyH = -1;
    qreal m_progress = 1.0;
    bool m_scaleOn = false;
    qreal m_pad = 0;
    qreal m_radius;
    qreal m_shadowOpacity = 1.0;
    int m_shadowAlpha = 0;
};

class HudToolButton : public QPushButton
{
    Q_OBJECT
public:
    enum Glyph { Close, Copy, Check };

    HudToolButton(Glyph glyph, const QString &tip, QWidget *parent = nullptr);
    void setGlyph(Glyph glyph);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    Glyph m_glyph;
};

// 系统「减少动效」检测（SPI_GETCLIENTAREAANIMATION）：开启时开合直切。
bool hudReduceMotion();

// 取消 panel 上还在跑的浮层动效（开/关共用一条通道，防交叉残留）。
void hudStopAnimations(QWidget *panel);

// 开启动效：110ms 透明度 0→1 + 左上原点 0.99→1 缩放；减少动效/无特效直切。
void hudAnimateShow(QWidget *panel, HudEffect *effect);

// 关闭动效：85ms 仅淡出无位移，结束后隐藏面板并把 progress 复位到 1；
// onDone 在每条完成路径（含直切）上回调，供浮层复位自身 closing 旗。
void hudAnimateDismiss(QWidget *panel, HudEffect *effect,
                       const std::function<void()> &onDone);
