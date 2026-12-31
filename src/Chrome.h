#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QPixmap>
#include <QPoint>
#include <QRect>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include "ControlBar.h"
#include "UiStyle.h"

class QTimer;
class QGraphicsOpacityEffect;
class QPropertyAnimation;
class QVariantAnimation;
class QFocusEvent;
class QKeyEvent;
class QWheelEvent;
class QContextMenuEvent;

// ---------------------------------------------------------------------------
// SoleView Windows 11 铬件。
// 全部为自绘控件：标题栏 / 命令栏 / 浮动控制胶囊 / 状态浮层 / 空状态 / 消息条。
// 视觉参数来自 Temp/soleview-win11-prototype.html。
// ---------------------------------------------------------------------------
namespace Chrome {

// ===========================================================================
// 主界面 Apple HIG 融合令牌（20261216 定稿原型 --sv-* 局部收敛）
// ---------------------------------------------------------------------------
// 颜色数值逐条对齐《SoleView-主界面Apple风格融合重设计-定稿原型-20261216.html》
// 的深/浅两套 --sv-* 变量；Wave 2 统一上提到 UiStyle.h 前先集中在这里，
// 避免 Chrome / 胶片栏 / 总览 / 实况芯片各自散写裸色。
// ===========================================================================
// 主界面 Apple HIG 融合令牌统一上提到 UiStyle::apple::main（唯一真源）；
// 这里保留 HIG 命名空间别名，Chrome.cpp / 总览 / 胶片栏 / 实况芯片调用点不变。
namespace HIG = UiStyle::apple::main;

// resources/skin 目录解析（构建树与部署树都覆盖）
QString skinDir();
QPixmap skinPixmap(const QString &name);
QPixmap skinFrame(const QString &name, int idx);

// 铬件字体族栈（按界面语言，见 UiFont.h）。验收探针与单测用这一份，避免取证
// 口径与实际绘制各说一套。
QStringList uiFontFamilies();

// 标题栏与底栏只有在键盘聚焦时才接管导航键，其他快捷键仍交给窗口。
bool acceptBarShortcut(QEvent *event);
bool isKeyboardFocus(Qt::FocusReason reason);
bool isBarActivationKey(int key);

// ===========================================================================
// 按钮状态（标题栏 / 命令栏 / 底部胶囊共用的唯一一份状态描述）
// 说明：状态与插值量只参与**绘制**，绝不改动按钮 geometry、行高或胶囊尺寸。
// ===========================================================================
struct BtnState {
    bool hover = false;      // 指针悬停
    bool pressed = false;    // 按下（鼠标按下 / 键盘 Space、Enter 按住）
    bool checked = false;    // 锁定 / 选中（淡蓝底 + 蓝描边 + 蓝图标）
    bool focus = false;      // 键盘焦点（2px 淡蓝焦点环）
    bool disabled = false;   // 降低不透明度，不响应 Hover / Pressed 动画
    bool danger = false;     // 关闭按钮：红色 Hover，不套蓝色选中态
};

// 由 ButtonFeedback 推进的绘制插值量（0..1）。
struct BtnVisual {
    qreal hover = 0.0;   // 80ms 淡入
    qreal press = 0.0;   // 65ms 按下 / 100ms 松开；绘制时压暗 + 图标缩至 98%
    qreal checked = 0.0; // 120ms 选中态切换（锁定图标交叉淡化）
};

// 系统「减少动画」：SOLEVIEW_REDUCE_MOTION（兼容 QUIKVIEW_REDUCE_MOTION）环境变量优先，其次 Windows 客户端动画设置。
// 开启时关掉缩放与淡入动画，但保留背景色反馈。
bool reducedMotion();

// 一个铬件内所有按钮共用的状态动画器。
// 单一 16ms 定时器推进所有按钮的插值，中断/连点/拖出都能收尾干净。
class ButtonFeedback : public QObject
{
    Q_OBJECT
public:
    explicit ButtonFeedback(QObject *parent = nullptr);

    void setHover(int index);      // -1 = 无悬停（会淡出）
    void setPressed(int index);    // -1 = 松开（100ms 恢复，不弹跳）
    void setChecked(int index, bool on); // 选中态目标（锁定按钮交叉淡化）
    void reset();                  // 清除悬停与按压，选中态落到目标值
    BtnVisual visual(int index) const;
    int pressedIndex() const { return m_pressed; }

signals:
    void changed();                // 插值变化，宿主调用 update()

private:
    void tick();
    void start();
    void snap();

    QHash<int, BtnVisual> m_vals;
    QSet<int> m_checked;
    int m_hover = -1;
    int m_pressed = -1;
    QTimer *m_timer = nullptr;
    QElapsedTimer m_clock;
};

// ===========================================================================
// 统一 Tooltip 提示器（标题栏 / 命令栏 / 底部胶囊共用）
// 悬停 400ms 出现；离开、按下、滚动由宿主调用 hideNow() 立即消失。
// 显示位置按文本宽度估算后夹在宿主窗口 frameGeometry 内，不越出窗口。
// ===========================================================================
class TooltipHint : public QObject
{
    Q_OBJECT
public:
    explicit TooltipHint(QWidget *host);

    // text 为空 = 取消；anchorGlobal 为指针的全局坐标。文本变化才重新计时。
    void hover(const QString &text, const QPoint &anchorGlobal, bool immediate = false);
    void hideNow();
    bool isShown() const { return m_shown; }

private:
    void reveal();

    QWidget *m_host = nullptr;
    QTimer *m_timer = nullptr;
    QString m_text;
    QPoint m_anchor;
    bool m_shown = false;
};

// ==================== 顶部单行工具栏（38px，标题与工具同一行） ====================
class TopBar : public QWidget
{
    Q_OBJECT
public:
    explicit TopBar(QWidget *parent = nullptr);

    void setTitle(const QString &title);
    QString title() const { return m_title; }

    // 三个独立状态中的两个：顶部工具栏锁定 / 图片窗口置顶。
    // 底栏锁定由 ControlBar 自己持有，三者互不代管。
    void setTopLocked(bool locked);
    // 兼容口：旧版按「总览 / 空态」切换实底。等价于 setSolidBackground(on)。
    void setOverlayBackground(bool on);
    // #115：显式控制顶栏实底态（overview / empty 用实底，单图用毛玻璃半透）。
    void setSolidBackground(bool solid);
    bool isSolidBackground() const { return m_solidBackground; }
    bool isTopLocked() const { return m_topLocked; }
    void setPinned(bool pinned);
    bool isPinned() const { return m_pinned; }
    void setLayerButtonVisible(bool visible);
    void setLayerState(bool available, bool open);
    bool layersAvailable() const { return m_layersAvailable; }
    // #115：浏览 / HDR 按钮的持续激活态（总览、双页并排或弹层打开时亮显）。
    void setBrowseActive(bool active);
    bool isBrowseActive() const { return m_browseActive; }
    void setHdrActive(bool active);
    bool isHdrActive() const { return m_hdrActive; }
    // 「打开」选择器对话框存续期间，本顶栏发起按钮保持 Filled（2026-11-25 填充态跟随生命周期单）。
    void setOpenPickerActive(bool active);
    bool isOpenPickerActive() const { return m_openPickerActive; }
    // 取证探针：Open 按钮本地矩形（找不到返回空矩形）。
    QRect openButtonRect() const;
    // 取证探针：HDR 文字入口本地矩形（窄窗收进收纳档后为空矩形）。
    QRect hdrButtonRect() const;

    // 窄窗收起探针：0打开 1浏览 2图层 3顶栏锁 4置顶 5三横菜单
    // 6最小化 7最大化 8关闭
    QVector<int> hiddenActionIds() const;
    QPoint menuAnchorGlobal() const;
    QPoint closeAnchorGlobal() const;
    QPoint actionAnchorGlobal(int id) const;

    // 冒烟取证：按 id 合成 hover / pressed，截图不必依赖真实光标。
    void probeHover(int id);
    void probePress(int id);
    // 冒烟取证：当前布局的按钮 id / 提示 / 命中区与文件名块（不含绘制态）。
    QString layoutDump() const;
    // 冒烟取证：走真实标题栏右键链路（与 contextMenuEvent 同一信号、同一锚点）。
    void probeSystemMenu();

signals:
    void openClicked();
    void browseMenuRequested(const QPoint &globalPos);
    void layersClicked();
    // 顶栏 HDR 文字入口（H1-8）：点击开合浮层，浮层本身由主窗口管理。
    void hdrClicked();
    void topLockToggled();
    void pinToggled();
    void menuRequested(const QPoint &globalPos);
    void minimizeClicked();
    void maximizeClicked();
    void closeClicked();
    void systemMenuRequested(const QPoint &globalPos);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusInEvent(QFocusEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    // 键盘焦点在顶栏时，方向键/空格必须用于按钮导航，不能被「上一张/下一张」
    // 等窗口级快捷键抢走；ShortcutOverride 是 Qt 里唯一能在快捷键分发前拦下的钩子。
    bool event(QEvent *event) override;

private:
    enum class Action {
        None, Open, Browse, Hdr, Layers, TopLock, Pin, Menu, Minimize, Maximize, Close
    };
    struct Btn {
        Action action = Action::None;
        QRect rect;
        QString label;
        bool iconOnly = true;
        bool caret = false;
        bool disabled = false;
    };
    QVector<Btn> buttons() const;
    int hitTest(const QPoint &pos) const;
    void activate(Action action, const QPoint &globalPos);
    void moveFocus(int step);
    QString tipText(Action action) const;
    static int idForAction(Action action);
    static Action actionForId(int id);

    QString m_title;
    bool m_topLocked = false;
    bool m_overlayBackground = false;
    bool m_solidBackground = false;
    bool m_pinned = false;
    bool m_showLayers = false;
    bool m_layersAvailable = false;
    bool m_layersOpen = false;
    bool m_openPickerActive = false;
    bool m_browseActive = false;
    bool m_hdrActive = false;
    int m_hover = -1;
    int m_press = -1;
    int m_focus = -1;
    bool m_keyboardFocus = false;
    ButtonFeedback *m_feedback = nullptr;
    TooltipHint *m_tip = nullptr;
    // buttons() 每次重算的布局结果（const 方法内写探针/文件名矩形）
    mutable QVector<int> m_hiddenIds;
    mutable QRect m_filenameRect;
};

// ==================== GIF / MNG 播放控制栏（40px 胶囊，贴底栏上方居中） ====================
// 六个图标钮：首帧 / 上一帧 / 播放暂停 / 下一帧 / 末帧 / 复制当前帧；右侧一条细帧进度滑条。
// 「复制当前帧」只在动图播放栏出现（本栏本就只在可播多帧时显示），点击把当前显示帧
// 送进剪贴板，不写盘、不弹确认。
// 滑条只对当前动图的帧生效，与底栏文件进度条互相独立。总帧数未知（顺序模式
// MNG，frameCount()==0）时滑条与首尾帧钮禁用，上一/下一帧保留可用。
class PlayBar : public QWidget
{
    Q_OBJECT
public:
    enum class Kind { Animation, Live, Gif };
    explicit PlayBar(QWidget *parent = nullptr, Kind kind = Kind::Animation);

    // index 0-based；total=0 表示顺序模式帧数未知。playing = 当前是否自动播放。
    void setState(int index, int total, bool playing);
    int frameIndex() const { return m_index; }
    int frameTotal() const { return m_total; }
    bool playing() const { return m_playing; }
    bool sliderEnabled() const { return m_total >= 2; }
    bool canJumpEnds() const { return m_total >= 2; }
    int preferredWidth() const;

    // 取证探针：本地几何矩形（找不到返回空矩形）。
    QRect playButtonRect() const;
    QRect sliderRect() const;
    QString layoutDump() const;

signals:
    void firstClicked();
    void prevClicked();
    void playToggleClicked();
    void nextClicked();
    void lastClicked();
    // 复制当前帧（J-4）：由主窗口把「正在显示的那一帧」放进剪贴板。
    void copyFrameClicked();
    void saveFrameClicked();
    void closeClicked();
    // 拖动松手：定位到目标帧（0-based），保持暂停；播放从该帧继续。
    void frameRequested(int index);
    // 拖动跟手预览：经过的帧即时上屏（Chrome 侧已节流），松手仍由 frameRequested 落一次。
    void framePreviewRequested(int index);

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    enum class Action {
        None, First, Prev, Play, Next, Last, CopyFrame, FrameSlider, SaveFrame, Close
    };
    struct Item {
        Action action = Action::None;
        QRect rect;
    };
    QVector<Item> items() const;
    int hitIndex(const QPoint &pos) const;
    QString tipText(Action action) const;
    int frameFromX(int x) const;
    void activate(Action action);

    const Kind m_kind;
    int m_index = 0;
    int m_total = 0;
    bool m_playing = false;
    bool m_dragging = false;
    int m_pressFrame = 0;
    int m_hover = -1;
    int m_press = -1;
    QElapsedTimer m_previewClock;
    ButtonFeedback *m_feedback = nullptr;
    TooltipHint *m_tip = nullptr;
};

// ============================ 状态浮层 ============================
// 左下图片信息、右下图片序号；始终显示，不拦截鼠标。
class StatusOverlay : public QWidget
{
    Q_OBJECT
public:
    explicit StatusOverlay(QWidget *parent = nullptr);
    void setImageInfo(const QString &text);
    void setCounter(const QString &text);
    void clear();
    // 「用小字体显示 EXIF / 文件信息」：底部信息行 11px ↔ 10px。
    void setSmallFont(bool small);
    bool smallFont() const { return m_smallFont; }
    // 兼容口：额外把信息行再向上抬 inset 像素（胶片栏 / 播放栏避让沿用）。
    void setBottomInset(int inset);
    int bottomInset() const { return m_bottomInset; }
    // #115：底角元信息错层。显式感知当前底栏形态与显隐：
    //   Floating / Capsule 可见 → 距底 5px；Edge 可见 → 距底 50px；
    //   底栏收起 → 距底 8px。底栏自身抬升 25px 由 ChromeLayoutMath 提供。
    void setDockStyle(ControlBar::Style style);
    ControlBar::Style dockStyle() const { return m_dockStyle; }
    void setDockVisible(bool visible);
    bool dockVisible() const { return m_dockVisible; }
    void setDockState(ControlBar::Style style, bool visible);
    // 当前实际生效的距底像素（兼容 inset 优先，便于探针与单测核对）。
    int effectiveBottomGap() const;
    QRegion textRegion() const;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_info;
    QString m_counter;
    bool m_smallFont = false;
    int m_bottomInset = 0;
    ControlBar::Style m_dockStyle = ControlBar::Style::Floating;
    bool m_dockVisible = false;
};

// ============================ 空状态 ============================
class EmptyState : public QWidget
{
    Q_OBJECT
public:
    explicit EmptyState(QWidget *parent = nullptr);
    // 首次打开的加载/失败反馈（连续翻页派单 §二）：画布还没有上一张图可顶时，
    // 空状态里直接给出「正在打开 …」或「无法打开 … 文件名 + 原因」。
    // 空文本隐藏该行；isError 用警示色。换图/重试由 MainWindow 调 setStatus("").
    void setStatus(const QString &text, bool isError = false);
    // 「打开」选择器对话框存续期间，空状态主按钮图标保持 Filled（2026-11-25 填充态跟随生命周期单）。
    void setOpenPickerActive(bool active);
    bool isOpenPickerActive() const { return m_openPickerActive; }
    // 取证探针：主按钮本地矩形。
    QRect openButtonRect() const;

signals:
    // 统一「打开」入口（2026-11-21）：一个按钮同时承担「选图片」与「选文件夹」，
    // 原 folderClicked 已随「打开文件夹」并入「打开」删除。
    void openClicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    QRect primaryRect() const;
    int contentTop() const;
    int m_hover = -1;
    int m_press = -1;
    QString m_status;
    bool m_statusError = false;
    bool m_openPickerActive = false;
};

// ============================ 消息提示 ============================
class Toast : public QWidget
{
    Q_OBJECT
public:
    // 静态提示按语义取 Fluent 图标（2026-11-19 定稿）：
    // Info / Checkmark Circle / Warning / Error Circle。
    enum class Tone { Info, Success, Warning, Error };

    explicit Toast(QWidget *parent = nullptr);
    void showMessage(const QString &text, Tone tone = Tone::Info);
    // 取证探针：最近一次提示文本（空串 = 尚未提示）。
    QString lastMessage() const { return m_text; }
    // 通知位置（键 config/notify_corner，默认 true）：true=右下角，false=顶部居中。
    void setCorner(bool corner);
    // 父窗口尺寸变化时重算几何（applyChromeLayout 调用）。
    void reposition();

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_text;
    Tone m_tone = Tone::Info;
    QTimer *m_timer = nullptr;
    bool m_corner = true;
};

// ==================== 冷开进度条 ====================
// #96 实测需求：超大图冷开 16–18 s 期间画布无图、无任何进度反馈。这里给一条
// 克制的胶囊进度：细轨道 + 百分比 + 一句状态文案，浮在画布下方居中。
// 只画不说：不抢焦点、不挡鼠标；切图 / 完成 / 失败 / 取消由调用方立刻 end()。
class ProgressPill : public QWidget
{
    Q_OBJECT
public:
    explicit ProgressPill(QWidget *parent = nullptr);
    void begin(const QString &text);   // 0% 出现
    void setProgress(int percent);     // 0..100（单调；只重绘不重排）
    void end();                        // 立刻隐藏（不淡出、不留残影）
    int progress() const { return m_percent; }
    QString text() const { return m_text; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_text;
    int m_percent = 0;
};

// ==================== 左下角缩放浮标 ====================
class ZoomBadge : public QWidget
{
    Q_OBJECT
public:
    explicit ZoomBadge(QWidget *parent = nullptr);
    void showText(const QString &text);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_text;
    QTimer *m_timer = nullptr;
    QGraphicsOpacityEffect *m_opacity = nullptr;
    QPropertyAnimation *m_fade = nullptr;
};

} // namespace Chrome
