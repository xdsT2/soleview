#include "PopupComboBox.h"
#include "SettingsDialog.h"
#include "SettingsDialogWidgets.h"
#include "SettingsNavigation.h"
#include "SettingsStyle.h"
#include "SettingsWindowGeometry.h"

#include "AppMenuPreview.h"
#include "Chrome.h"
#include "CommandCatalog.h"
#include "DecodeService.h"
#include "DirectoryLoader.h"
#include "LanguageRuntime.h"
#include "PanoExtension.h"
#include "LivePhotoExtension.h"
#include "PerfBudget.h"
#include "TileStore.h"

#include "sole_config_keys.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QFileInfo>
#include <QTextStream>
#include <QToolTip>
#include <QCursor>
#include <QDateTime>
#include <QTime>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QElapsedTimer>

#include <cstdio>
#include <functional>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QMessageBox>
#include <QMouseEvent>
#include <QDrag>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QToolButton>
#include <QPalette>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QSet>
#include <QSizePolicy>
#include <QShowEvent>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QAbstractItemView>
#include <QFont>
#include <QStyle>
#include <QStyleHints>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>
#include <QVBoxLayout>
#include <QWidget>
#include <QWheelEvent>
#include <functional>
#include <algorithm>
#include <memory>
#include <cmath>
#include <shobjidl.h>
#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

#include "Config.h"
#include "MainWindow.h"
#include "MenuCatalog.h"
#include "MenuIcons.h"
#include "PillToggle.h"
#include "Theme.h"
#include "UpdateChecker.h"
#include "UiStyle.h"
#include "AppIcon.h"

#include <QOperatingSystemVersion>

namespace {

// 2026-11-17 注释精简：把原本占第二行的说明搬到整行 tooltip。
// 传开关 / 下拉 / 行控件都可以：传行控件时 tooltip 就落在行上，传控件时落在它所在的行上。
// 行高仍由「有没有第二行」决定（applyPageRhythm 的 38 / 44），不改版式。
void descToRowTip(QWidget *control, const QString &text)
{
    if (!control)
        return;
    const bool isRow = control->objectName() == QLatin1String("settingRow");
    QWidget *target = isRow ? control : control->parentWidget();
    (target ? target : control)->setToolTip(text);
}

} // namespace

// ---------------------------------------------------------------------------
// 输入来源追踪（v2 焦点可见性，2026-11-11 修订规格）
// 鼠标点击控件时不得出现蓝色焦点框，再次点击已聚焦控件也要隐藏；只有
// Tab / Shift+Tab 等键盘导航显示 2px #1688F8 环并留 2px 外距。这里不改任何
// 控件的 FocusPolicy（保留 StrongFocus、Tab 顺序与高对比模式），只用一条应用级
// 过滤器记录最近一次输入来源，把结果写成每个控件的 kbFocus 动态属性；
// QSS 与 PillToggle 自绘都只在「有焦点 且 kbFocus」时画环。
// 菜单 Esc 返回是 KeyPress，自然延续键盘模式；程序性恢复焦点由 Qt 的
// focusChanged 触发 refresh，继承同一份模式状态。
// ---------------------------------------------------------------------------
class InputModeWatcher : public QObject
{
public:
    explicit InputModeWatcher(SettingsDialog *dialog)
        : QObject(dialog), m_dialog(dialog)
    {
    }

    bool keyboardMode() const { return m_keyboard; }

    // 焦点变化 / 切页 / 打开菜单后按当前焦点重刷一次属性。
    void refresh()
    {
        if (!m_dialog)
            return;
        QWidget *host = m_dialog->window();
        if (!host)
            return;
        QWidget *focus = host->focusWidget();
        // focusProxy 链：QKeySequenceEdit / 可编辑 QComboBox 的实际焦点在内层
        // QLineEdit 上，环要画在真正可见的那个控件上。
        QSet<QWidget *> ringTargets;
        for (QWidget *f = focus; f; f = f->focusProxy())
            ringTargets.insert(f);
        const QList<QWidget *> widgets = host->findChildren<QWidget *>();
        for (QWidget *w : widgets) {
            const bool on = m_keyboard && ringTargets.contains(w);
            if (w->property("kbFocus").toBool() != on) {
                w->setProperty("kbFocus", on);
                w->update();
            }
        }
        // focusWidget 可能尚未进入 findChildren（首次显示 / 刚切页）。
        for (QWidget *f : ringTargets) {
            if (f->property("kbFocus").toBool() != m_keyboard) {
                f->setProperty("kbFocus", m_keyboard);
                f->update();
            }
        }
    }

protected:
    bool eventFilter(QObject *obj, QEvent *event) override
    {
        switch (event->type()) {
        case QEvent::KeyPress: {
            auto *ke = static_cast<QKeyEvent *>(event);
            // 单独按修饰键不算导航，避免 Ctrl 起手的组合键先闪一下环。
            if (ke->key() != Qt::Key_Shift && ke->key() != Qt::Key_Control
                && ke->key() != Qt::Key_Alt && ke->key() != Qt::Key_Meta) {
                setKeyboardMode(true);
            }
            break;
        }
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::Wheel:
        case QEvent::TouchBegin:
            setKeyboardMode(false);
            break;
        default:
            break;
        }
        return QObject::eventFilter(obj, event);
    }

private:
    void setKeyboardMode(bool keyboard)
    {
        if (m_keyboard == keyboard)
            return;
        m_keyboard = keyboard;
        refresh();
    }

    SettingsDialog *m_dialog = nullptr;
    bool m_keyboard = false;
};

namespace {

// ---------------------------------------------------------------------------
// 设置窗口标准尺寸 1068 × 784，最小 900 × 660。
// 其余十页沿用 2026-11-11 的 kPage* 节奏，取值不变。
// ---------------------------------------------------------------------------
// 2026-11-12 用户纠偏：窗口随内容收紧（参考 macOS 设置窗口），默认逻辑宽
// 920（原 1068 让卡片两侧留出大片无用空白），侧栏 208，卡片最大 640，
// 超出继续拉宽时额外空间均分两侧、卡片不再变宽。实测：卡片 638、左右留白
// 36/37；125% 下物理 1150 × 980。
constexpr int kDlgW = 1068;   // 2026-11-16 开关层级修订：按设计稿恢复到 1068（覆盖 11-12 的 920 定档）
constexpr int kDlgH = 784;
constexpr int kDlgMinW = 900;
constexpr int kDlgMinH = 660;
// #110 定稿原型没有独立标题栏：窗口顶部 50px 是正文页头（.ap-topbar），侧栏顶部
// 46px 是品牌区（.ap-win-chrome）。无边框窗的拖动 / 双击区域就是这两条。
constexpr int kTopBarH = 50;       // 原型 .ap-topbar height 50
constexpr int kBrandH = 46;        // 原型 .ap-win-chrome height 46
constexpr int kNavW = 232;         // 调整窗口大小、切页与折叠菜单时保持导航栏宽度不变
constexpr int kFooterH = 46;       // 原型 .ap-footer height 46
// #110：页内控件高统一 28（原型 .ap-btn / .ap-pop-btn / .ap-input 都是 28）。
// QSS 里按内容盒写 26（+1px 上下边框 = 28 总高）。
constexpr int kComboH = 28;
// 其余十页的设置行节奏（既有实现，不变）
constexpr int kRowMinH = 44;
constexpr int kRowPadX = 11;
constexpr int kRowPadY = 9;   // #110 原型 .ap-row padding 9px 14px
constexpr int kGroupTop = 16;
// #110 原型：首组上距 = .ap-scroll padding-top 18，组间 = .ap-col gap 18；
// 行高不分单行 / 双行，.ap-row 一律 min-height 44。
constexpr int kPageFirstGap = 18;
constexpr int kPageGroupGap = 18;
constexpr int kPageRowH = 44;        // 标题+说明
constexpr int kPageCtlW = 190;

// —— 「设置 › 一般」v2 母版专用尺寸 ——
// 标准 1068×784：卡片列居中最大 660（原型 .ap-col max-width 660）、组间距 18、
// 行高按内容撑开、导航行 32 / 行距 1、控件高 28。
// 窄窗 900×660 仅压缩正文的组间距和行高，左栏沿用标准尺寸。
constexpr int kGenContentMaxW = 660;   // 原型 .ap-col max-width 660
constexpr int kGenColumnPadX = 26;     // 原型 .ap-scroll padding 18px 26px 28px
constexpr int kGenCompactPadX = 24;
constexpr int kGenPaneTop = 0;         // 页头已独立成 50px 顶栏，正文不再留上距
constexpr int kGenPaneBottom = 28;     // 原型 .ap-scroll padding-bottom 28
constexpr int kGenFirstGap = 18;       // 原型 .ap-scroll padding-top 18
constexpr int kGenGroupGap = 18;       // 原型 .ap-col gap 18
constexpr int kGenRowH = 44;   // #110 原型 .ap-row min-height 44（说明行由内容撑高）
constexpr int kGenRowPadX = 14;
constexpr int kGenTextGap = 16;
constexpr int kGenNavRowH = 32;
constexpr int kGenCtrlH = 28;  // #110 原型按钮 / 输入框 / 下拉统一 28 高
constexpr int kGenNavSpacing = 1;      // 原型 .ap-nav-list gap 1px
// 紧凑档（窗口宽 < 920 时启用）
constexpr int kGenCompactGroupGap = 12;
constexpr int kGenCompactRowH = 38;
constexpr int kGenCompactFirstGap = 12;
constexpr int kGenCompactPaneTop = 0;
constexpr int kGenCompactThreshold = 920;   // 小于默认宽度才进紧凑档
// 侧栏 5 组之间的留白高度（原型 .ap-nav-gap = 10px，正中一条 1px 发丝线；紧凑档
// 也保持 10px，压到 6px 会把 1px 线挤没，5 组就变成一片留白）
constexpr int kGenNavGroupGap = 10;

// ---------------------------------------------------------------------------
// QSettings 便捷读写（统一 config/ 前缀）
// ---------------------------------------------------------------------------
QString sGet(const char *key, const QString &def = QString())
{
    return Config::instance().settings().value(QStringLiteral("config/") + key, def).toString();
}
bool bGet(const char *key, bool def)
{
    return Config::instance().settings().value(QStringLiteral("config/") + key, def).toBool();
}
int iGet(const char *key, int def)
{
    return Config::instance().settings().value(QStringLiteral("config/") + key, def).toInt();
}

// 13 个页签的图标（顺序必须与 addPage 调用顺序一致；漏项会让其后全部错一格）
// 通用 / 浏览 / 主题与材质 / 底栏与工具栏 / 画面信息 / 渲染与画质 / 缓存与载入 /
// 键盘 / 鼠标与滚轮 / 查看器右键菜单 / Windows 集成 / 扩展 / 关于。
NavGlyph navGlyphFor(int index)
{
    static const NavGlyph glyphs[] = { NavGlyph::Gear,        NavGlyph::Eye,
                                       NavGlyph::Image,       NavGlyph::Dock,
                                       NavGlyph::Picture,     NavGlyph::Doc,
                                       NavGlyph::Cache,       NavGlyph::Keyboard,
                                       NavGlyph::Mouse,       NavGlyph::ContextMenu,
                                       NavGlyph::Link,        NavGlyph::More,
                                       NavGlyph::Info };
    return (index >= 0 && index < int(sizeof(glyphs) / sizeof(glyphs[0])))
               ? glyphs[index]
               : NavGlyph::Menu;
}

// ---------------------------------------------------------------------------
// 语言下拉按已安装的界面语言填充。
void populateLanguageCombo(QComboBox *combo)
{
    combo->addItem(QObject::tr("跟随系统"), QStringLiteral("system"));
    combo->addItem(QStringLiteral("中文(简体)"), QStringLiteral("zh_CN"));
    combo->addItem(QStringLiteral("中文(繁體)"), QStringLiteral("zh_TW"));
    combo->addItem(QStringLiteral("English"), QStringLiteral("en_US"));
    combo->addItem(QStringLiteral("日本語"), QStringLiteral("ja_JP"));
    combo->addItem(QStringLiteral("한국어"), QStringLiteral("ko_KR"));
    combo->addItem(QStringLiteral("Français"), QStringLiteral("fr_FR"));
    combo->addItem(QStringLiteral("Deutsch"), QStringLiteral("de_DE"));
    combo->addItem(QStringLiteral("Español"), QStringLiteral("es_ES"));
    combo->addItem(QStringLiteral("Русский"), QStringLiteral("ru_RU"));
    // 批次23 验收钩子：SOLEVIEW_TEST_LANG_EXTRA=1（兼容 QUIKVIEW_TEST_LANG_EXTRA=1）
    if (!qEnvironmentVariableIsEmpty("SOLEVIEW_TEST_LANG_EXTRA")
        || !qEnvironmentVariableIsEmpty("QUIKVIEW_TEST_LANG_EXTRA"))
        combo->addItem(QStringLiteral("Italiano"), QStringLiteral("it_IT"));
}

} // namespace

namespace {

// 设置窗构建分段计时（验收探针）：SOLEVIEW_SETTINGS_PROBE=<path>（兼容 QUIKVIEW_SETTINGS_PROBE）时
// 每次构建追加一行 "stage,ms"。未设置环境变量时每个打点只做一次静态判断，零开销。
inline QElapsedTimer &probeClock()
{
    static QElapsedTimer t;
    static bool started = false;
    if (!started) {
        t.start();
        started = true;
    }
    return t;
}

void probeMark(const char *stage, qint64 us)
{
    static const QByteArray probePath = []() {
        QByteArray p = qgetenv("SOLEVIEW_SETTINGS_PROBE");
        return p.isEmpty() ? qgetenv("QUIKVIEW_SETTINGS_PROBE") : p;
    }();
    if (probePath.isEmpty())
        return;
    if (FILE *f = std::fopen(probePath.constData(), "a")) {
        std::fprintf(f, "%s,%.1f\n", stage, us / 1000.0);
        std::fclose(f);
    }
}

} // namespace

namespace {

// 侧栏顶品牌标（原型 .ap-app-squircle）：19px、圆角 5、145° 渐变
// #38BDF8 → #0A84FF(55%) → #5856D6，中间一枚白色 700 的 S。
class BrandMark : public QWidget
{
public:
    explicit BrandMark(QWidget *parent)
        : QWidget(parent)
    {
        setFixedSize(19, 19);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        QIcon(QStringLiteral(":/soleview.ico")).paint(&p, rect());
    }
};

// 页头状态胶囊（原型 .ap-live-chip）：11px/500、内边距 2px 8px、圆角 999、
// 6px 圆点（绿 = 即时生效 / 琥珀 = 改绑需保存 / 灰 = 只读）。
class ModeChip : public QWidget
{
public:
    enum Tone { Live, Amber, Gray };

    explicit ModeChip(QWidget *parent)
        : QWidget(parent)
    {
        setFixedHeight(18);
    }

    void setState(Tone tone, const QString &text)
    {
        m_tone = tone;
        m_text = text;
        QFont f = font();
        f.setPixelSize(11);
        f.setWeight(QFont::Medium);
        setFont(f);
        // 左右内边距 8 + 圆点 6 + 间距 5 + 文字
        setFixedWidth(8 + 6 + 5 + QFontMetrics(f).horizontalAdvance(text) + 8);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(Qt::NoPen);
        p.setBrush(UiStyle::apple::hoverColor());
        p.drawRoundedRect(QRectF(rect()), 9, 9);
        const QColor dot = m_tone == Amber ? UiStyle::apple::warnColor()
                                          : m_tone == Gray ? UiStyle::apple::dimColor()
                                                           : UiStyle::apple::okColor();
        p.setBrush(dot);
        p.drawEllipse(QRectF(8, (height() - 6) / 2.0, 6, 6));
        p.setPen(UiStyle::apple::mutedColor());
        p.drawText(QRectF(19, 0, width() - 27, height()), Qt::AlignVCenter | Qt::AlignLeft,
                   m_text);
    }

private:
    Tone m_tone = Live;
    QString m_text;
};

} // namespace

// ===========================================================================
// 构造：深色三栏骨架 + 逐页构建
// ===========================================================================

SettingsDialog::SettingsDialog(QWidget *parent)
    : QDialog(parent)
{
    const auto mark = [](const char *stage) {
        probeMark(stage, probeClock().nsecsElapsed() / 1000);
    };
    mark("ctor-start");
    setWindowTitle(tr("设置"));
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setAttribute(Qt::WA_TranslucentBackground, true);
    // 非模态（2026-11-09）：原来 setModal(true) + exec() 会把主窗口在 Win32 层
    // disable，主窗口收不到鼠标消息、标题栏拖不动——需求池「设置打开时主窗口
    // 无法拖动」的成因。设置页是即时写盘，不需要模态来保证一致性；关闭收尾由
    // MainWindow::finishSettings() 负责。设置窗口自身拖动见 mousePressEvent。
    setModal(false);
    resize(kDlgW, kDlgH);
    setMinimumSize(kDlgMinW, kDlgMinH);
    setFont(UiStyle::font(12));
    setStyleSheet(SettingsStyle::sheet());
    // #110 标记：设置窗是唯一走 Apple HIG 语义层（UiStyle::apple）的窗口，
    // 共用控件（如 PopupComboBox 的弹层绘制）按这枚属性决定用苹果配色还是原样式。
    setProperty("appleHig", true);

    // Qt's Windows geometry check consults height-for-width even with SetNoConstraint.
    // Scrollable pages can fit in the configured minimum without growing the window.
    class SettingsLayout : public QVBoxLayout
    {
    public:
        using QVBoxLayout::QVBoxLayout;
        int minimumHeightForWidth(int) const override { return kDlgMinH; }
    };
    auto *root = new SettingsLayout(this);
    root->setContentsMargins(1, 1, 1, 1);
    root->setSpacing(0);
    // 允许窗口缩到 900x660：布局最小高（约 716）不得反向撑住窗口，
    // 超出部分由右侧内容区滚动承担（v2 窄窗口径）。
    root->setSizeConstraint(QLayout::SetNoConstraint);

    // #110 定稿原型没有独立标题栏：窗口顶只有正文页头（50px）+ 侧栏品牌区（46px）。
    // —— 主体：导航 | 竖分隔 | 内容 ——
    auto *body = new QWidget(this);
    auto *bl = new QHBoxLayout(body);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(0);

    auto *nav = new QFrame(body);
    nav->setObjectName(QStringLiteral("navRail"));
    nav->setFixedWidth(kNavW);
    m_navRail = nav;
    m_navLayout = new QVBoxLayout(nav);
    m_navLayout->setContentsMargins(10, 0, 10, 16);
    m_navLayout->setSpacing(kGenNavSpacing);   // 原型 .ap-nav-list gap 1px

    // 侧栏顶品牌区（原型 .ap-win-chrome 46px）：S 标 + SoleView，没有红绿灯（win-chrome）。
    auto *brand = new QWidget(nav);
    brand->setObjectName(QStringLiteral("navBrand"));
    brand->setFixedHeight(kBrandH);
    auto *brl = new QHBoxLayout(brand);
    brl->setContentsMargins(4, 0, 4, 0);   // 侧栏内边距 10 + 4 = 原型 padding 0 14px
    brl->setSpacing(7);
    brl->addWidget(new BrandMark(brand));
    auto *brandText = new QLabel(QStringLiteral("SoleView"), brand);
    brandText->setObjectName(QStringLiteral("navBrandText"));
    brl->addWidget(brandText);
    brl->addStretch(1);
    m_navLayout->addWidget(brand);

    // 侧栏搜索（2026-11-07 排版统一）：按设置名匹配，命中页签保留并跳转；
    // 清空恢复全部导航，无匹配给明确反馈。原型 .ap-search：30px、圆角 8、
    // 左侧 13px 放大镜、12.5px 字。
    m_search = new QLineEdit(nav);
    m_search->setObjectName(QStringLiteral("navSearch"));
    m_search->setPlaceholderText(tr("搜索设置…"));
    m_search->setClearButtonEnabled(true);
    m_search->setFixedHeight(30);
    m_search->setAccessibleName(tr("搜索设置"));
    m_search->addAction(AppIcon::icon(QStringLiteral("search"),
                                      UiStyle::apple::mutedColor(), 13),
                        QLineEdit::LeadingPosition);
    m_navLayout->addWidget(m_search);
    m_navLayout->addSpacing(10);
    m_navLayout->addWidget(m_searchEmpty = new QLabel(tr("没有匹配的设置"), nav));
    m_searchEmpty->setObjectName(QStringLiteral("navEmpty"));
    m_searchEmpty->setVisible(false);
    bl->addWidget(nav);

    // 2026-11-17 去线：导航栏与正文之间不再画 1px 竖线。宽度 1px 的占位仍然留着
    // （updateContentColumnWidth() 的列宽算式按它扣了 1px，删掉会连带改列宽），
    // 只把它的底色改成导航底色 → 线与导航栏同色，视觉上不再有分隔线。
    auto *rail = new QFrame(body);
    rail->setObjectName(QStringLiteral("navRailSeam"));
    rail->setFixedWidth(1);
    bl->addWidget(rail);

    auto *content = new QFrame(body);
    content->setObjectName(QStringLiteral("contentPane"));
    // 正文外壳接收列外留白的滚轮：列居中限宽后两侧留白不属于页内滚动区，
    // 事件冒泡到这里由 eventFilter 转交给当前页的滚动区（派单 2026-11-22）。
    m_contentPane = content;
    content->installEventFilter(this);
    auto *cl = new QVBoxLayout(content);
    // 外壳：页头顶栏 50px + 内容列（updateContentColumnWidth() 居中限宽到
    // kGenContentMaxW，底部留 .ap-scroll 的 28px）。
    cl->setContentsMargins(0, 0, 0, 0);
    cl->setSpacing(0);
    m_contentLay = cl;

    // —— 正文页头（原型 .ap-topbar）：50px、左右 22px、标题 16px/650 左对齐、
    //    右侧「恢复本页默认」+ 28×28 圆角 7 的 ✕，底边 1px 发丝线 ——
    auto *topBar = new QFrame(content);
    topBar->setObjectName(QStringLiteral("pageTopBar"));
    topBar->setFixedHeight(kTopBarH);
    auto *tbl = new QHBoxLayout(topBar);
    tbl->setContentsMargins(22, 0, 22, 0);
    tbl->setSpacing(10);
    m_pageTitle = new QLabel(tr("通用"), topBar);
    m_pageTitle->setObjectName(QStringLiteral("pageTitle"));
    tbl->addWidget(m_pageTitle);
    m_modeChip = new ModeChip(topBar);
    tbl->addWidget(m_modeChip);
    tbl->addStretch(1);
    auto *topRight = new QWidget(topBar);
    auto *trl = new QHBoxLayout(topRight);
    trl->setContentsMargins(0, 0, 0, 0);
    trl->setSpacing(8);
    m_pageActionHost = new QWidget(topRight);
    auto *ha = new QHBoxLayout(m_pageActionHost);
    ha->setContentsMargins(0, 0, 0, 0);
    ha->setSpacing(8);
    m_pageActionHost->setVisible(false);
    // 页级恢复默认：每页只动本页登记的键，不再只能整库重置。
    // 查看器右键菜单页另有语义更细的「恢复默认菜单」，由 selectPage 按页切换。
    m_btnResetPage = new QPushButton(tr("恢复本页默认"), m_pageActionHost);
    m_btnResetPage->setObjectName(QStringLiteral("btnResetPage"));
    m_btnResetPage->setFixedHeight(kGenCtrlH);
    m_btnResetPage->setCursor(Qt::PointingHandCursor);
    connect(m_btnResetPage, &QPushButton::clicked, this, &SettingsDialog::onResetPage);
    ha->addWidget(m_btnResetPage);
    trl->addWidget(m_pageActionHost);
    auto *btnClose = new QPushButton(QStringLiteral("\u2715"), topRight);
    btnClose->setObjectName(QStringLiteral("topCloseBtn"));
    btnClose->setCursor(Qt::PointingHandCursor);
    btnClose->setFixedSize(28, 28);
    btnClose->setToolTip(tr("关闭"));
    connect(btnClose, &QPushButton::clicked, this, [this]() { reject(); });
    trl->addWidget(btnClose);
    tbl->addWidget(topRight);
    cl->addWidget(topBar);

    // #110 原型：滚动区铺满正文（滚动条贴正文右缘），内容列在滚动区内部居中限宽。
    // 每页自己的内容列在 addPage() 里建，这里只放页面栈。
    m_stack = new QStackedWidget(content);
    cl->addWidget(m_stack, 1);
    bl->addWidget(content, 1);

    root->addWidget(body, 1);

    // —— 页面（每页一个 QScrollArea，内容 widget 存 m_pages）——
    // 十三页（2026-12-10 左侧分类拆分）：通用 / 浏览 / 主题与材质 / 底栏与工具栏 /
    // 画面信息 / 渲染与画质 / 缓存与载入 / 键盘 / 鼠标与滚轮 / 查看器右键菜单 /
    // Windows 集成 / 扩展 / 关于。配置键一律不变，只改页归属。
    // 首屏只建「通用」页：其余页登记构建器，首次进入（或首次搜索）时才构建。
    {
        QWidget *generalPage = addPage(tr("通用"), QString());
        const int chkFrom = m_chkBinds.size();
        const int comboFrom = m_comboBinds.size();
        const int keyFrom = m_keyRows.size();
        const int mouseFrom = m_mouseRows.size();
        m_buildPage = generalPage;   // 页专属键的 registerPageKey 归宿
        buildGeneralPage(generalPage);
        m_buildPage = nullptr;
        collectPageKeys(0, chkFrom, comboFrom, keyFrom, mouseFrom);
        m_pageBuilt[0] = true;
    }
    addLazyPage(tr("浏览"), QString(), &SettingsDialog::buildViewPage);
    // 原「外观与显示」拆三页：主题与材质 / 底栏与工具栏 / 画面信息。
    m_themePageIndex = m_pages.size();
    addLazyPage(tr("主题与材质"), QString(), &SettingsDialog::buildThemeMaterialPage);
    addLazyPage(tr("底栏与工具栏"), QString(), &SettingsDialog::buildDockToolbarPage);
    addLazyPage(tr("画面信息"), QString(), &SettingsDialog::buildPictureInfoPage);
    // 原「图像处理」拆两页：渲染与画质 / 缓存与载入。
    addLazyPage(tr("渲染与画质"), QString(), &SettingsDialog::buildRenderQualityPage);
    addLazyPage(tr("缓存与载入"), QString(), &SettingsDialog::buildCacheLoadPage);
    // 键盘页不显示 pageDesc：页首说明由 m_keyHint 承担（默认/录入两态切换），
    // 避免标题下出现两条近似文案（设计图 04/05 只有一行）。
    m_keyboardPageIndex = m_pages.size();
    addLazyPage(tr("键盘"), QString(), &SettingsDialog::buildKeyboardPage);
    addLazyPage(tr("鼠标与滚轮"), QString(), &SettingsDialog::buildMousePage);
    // 查看器右键菜单：SoleView 内的右键菜单，独立一页，与 Windows 侧集成分开。
    m_appMenuPage = addLazyPage(tr("查看器右键菜单"), QString(),
                                &SettingsDialog::buildAppMenuSections);
    // 索引在构造期就定位：列宽/页头动作位等判断不依赖该页是否已构建。
    m_appMenuPageIndex = m_pages.indexOf(m_appMenuPage);
    m_tabs.at(m_appMenuPageIndex)->setProperty("quickSlotCount", Config::instance().appMenuQuickMax());
    // Windows 集成页要查资源管理器注册状态（四次注册表探测），放首屏最不划算。
    addLazyPage(tr("Windows 集成"), QString(), &SettingsDialog::buildWindowsPage);
    addLazyPage(tr("扩展"), QString(), &SettingsDialog::buildExtensionsPage);
    m_extPageIndex = m_pages.size() - 1;
    // 关于（2026-11-22 派单）：原侧栏底部的「关于 SoleView」弹窗入口改为普通
    // 设置页，排在「扩展」下一行，选中态 / 行高 / 键盘焦点与其他页完全同一套。
    addLazyPage(tr("关于"), QString(), &SettingsDialog::buildAboutPage);
    m_aboutPageIndex = m_pages.size() - 1;

    // 页面内容不足一屏时，多余空间落在末尾弹簧上（否则各 section 会被均匀拉开）。
    // 弹簧必须在页面内容构建之后加（延后构建的页在 ensurePageBuilt 里补），
    // 否则先加的弹簧会把后建的内容顶到底部。首屏只有「通用」页需要。
    finishPageLayout(0);
    mark("pages");

    // 导航底部：弹簧把全部页签顶到上方。2026-11-22 起「关于」已是普通页，
    // 底部不再有分隔线 + 「关于 SoleView」独立入口。
    m_navLayout->addStretch(1);

    // —— footer（原型 .ap-footer）：46px，左「全部恢复默认」+ 11.5px 说明，
    //    右「取消」+ 主题蓝主按钮「完成」——
    auto *footer = new QFrame(this);
    footer->setObjectName(QStringLiteral("dlgFooter"));
    footer->setFixedHeight(kFooterH);
    m_footer = footer;
    auto *fl = new QHBoxLayout(footer);
    fl->setContentsMargins(18, 0, 18, 0);
    fl->setSpacing(8);

    m_btnReset = new QPushButton(tr("全部恢复默认"), footer);
    m_btnReset->setObjectName(QStringLiteral("btnSubtle"));
    m_btnReset->setCursor(Qt::PointingHandCursor);
    m_btnReset->setFixedHeight(kGenCtrlH);
    connect(m_btnReset, &QPushButton::clicked, this, &SettingsDialog::onReset);
    fl->addWidget(m_btnReset);
    fl->addSpacing(2);   // 按钮与说明间距 10（原型 .ap-footer-left gap 10）

    // 常驻说明（原型 #footerNote 默认文案）；有未保存热键改绑 / 冲突时由
    // updatePendingNote() 换成琥珀色的临时文案。
    auto *note = new QLabel(tr("普通设置修改后立即生效；仅热键改绑需要点击保存"), footer);
    note->setObjectName(QStringLiteral("footerNote"));
    m_footerNote = note;
    fl->addWidget(note);
    fl->addStretch(1);

    auto *btnCancel = new QPushButton(tr("取消"), footer);
    btnCancel->setObjectName(QStringLiteral("genNeutral"));
    btnCancel->setCursor(Qt::PointingHandCursor);
    btnCancel->setFixedHeight(kGenCtrlH);
    connect(btnCancel, &QPushButton::clicked, this, [this]() { reject(); });
    fl->addWidget(btnCancel);

    m_btnOk = new QPushButton(tr("完成"), footer);
    m_btnOk->setObjectName(QStringLiteral("btnPrimary"));
    m_btnOk->setCursor(Qt::PointingHandCursor);
    m_btnOk->setFixedHeight(kGenCtrlH);
    m_btnOk->setMinimumWidth(72);
    m_btnOk->setDefault(true);
    // 保存按钮只走 accept()：校验与写盘都在 accept()/onAccepted() 里统一处理，
    // 冲突时不关闭窗口（P0-1）。
    connect(m_btnOk, &QPushButton::clicked, this, [this]() { accept(); });
    fl->addWidget(m_btnOk);

    root->addWidget(footer);

    // 同页下拉统一宽度（按最长选项）+ 搜索索引；再回填配置与待保存基线。
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_pageBuilt.value(i))
            levelComboWidths(m_pages.at(i));
    }
    buildSearchIndex();
    connect(m_search, &QLineEdit::textChanged, this, [this](const QString &text) {
        // 搜索要匹配全部页文案；未构建的页没有控件可匹配，首次搜索时一次性补齐。
        // 这是用户主动操作，付一次构建耗时换「搜得到」。
        if (!text.trimmed().isEmpty())
            ensureAllPagesBuilt();
        filterNavigation(text);
    });

    loadFromConfig();
    mark("load-config");
    selectPage(0);
    mark("select-page0");
    capturePendingBaseline();
    // 批次05：图像处理/外观五项在进入设置时快照档位（取消、Esc、✕ 回滚用）。
    captureImgProcBaseline();
    updatePendingNote();
    // 即时项在加载完控件后再接信号：避免开窗时的 setChecked 触发一次写盘。
    connectLiveChecks();
    connectInstantSignals();
    // 「通用」页在构造函数里直接构建（不走 ensurePageBuilt），补调一次以接上 m_editorPath 等页专属控件。
    connectPageWidgets(m_pages.at(0));
    // 全部控件建完后再放开一次：QDialog 默认会把布局最小高写成窗口最小高，
    // 导致 900×660 窄窗被撑到 716。放最后确保覆盖默认约束。
    layout()->setSizeConstraint(QLayout::SetNoConstraint);
    mark("ctor-end");

    // v2 焦点可见性：应用级追踪最近一次输入来源。窗口首次打开没有主动键盘
    // 输入，全部控件保持无环；Tab 之后才由 kbFocus 属性点亮当前焦点控件。
    m_inputMode = new InputModeWatcher(this);
    qApp->installEventFilter(m_inputMode);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *) {
        if (m_inputMode)
            m_inputMode->refresh();
    });

    // 设置窗内的轻提示：直接复用 Chrome::Toast（与主窗同一套外观/图标/时长），
    // 只是把父控件换成设置窗，这样导出/导入结果能贴着当前窗口显示。
    m_toast = new Chrome::Toast(this);
    m_toast->setCorner(true);
}

SettingsDialog::~SettingsDialog()
{
    if (m_inputMode) {
        qApp->removeEventFilter(m_inputMode);
        // 关闭时清理追踪状态，避免下一次打开沿用上一次的键盘模式。
        m_inputMode = nullptr;
    }
}

bool SettingsDialog::keyboardInputMode() const
{
    return m_inputMode && m_inputMode->keyboardMode();
}

void SettingsDialog::refreshFocusVisibility()
{
    if (m_inputMode)
        m_inputMode->refresh();
}

// ===========================================================================
// 页面骨架
// ===========================================================================

QWidget *SettingsDialog::addPage(const QString &title, const QString &desc)
{
    const int index = m_pages.size();

    auto *scroll = new QScrollArea(m_stack);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // 稳定滚动条占位：竖向滚动条常驻（不需要时 handle 透明），长页与短页切换
    // 时内容列可用宽度一致，等效 CSS scrollbar-gutter: stable，不产生横向跳动。
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    auto *verticalBar = scroll->verticalScrollBar();
    const auto updateScrollBar = [verticalBar](int minimum, int maximum) {
        const bool hasRange = maximum > minimum;
        verticalBar->setEnabled(hasRange);
        verticalBar->setStyleSheet(hasRange ? QString() : QStringLiteral(
            "QScrollBar, QScrollBar::handle { background: transparent; border: none; }"));
    };
    connect(verticalBar, &QScrollBar::rangeChanged, scroll, updateScrollBar);
    updateScrollBar(verticalBar->minimum(), verticalBar->maximum());

    // #110 原型：滚动区铺满正文（滚动条贴正文右缘，等效 scrollbar-gutter: stable），
    // 内容列是滚动区里的一个居中限宽 widget——构建器拿到的是内容列，不是宿主。
    auto *host = new QWidget;
    auto *hostLay = new QHBoxLayout(host);
    hostLay->setContentsMargins(0, 0, 0, 0);
    hostLay->setSpacing(0);
    scroll->setWidget(host);

    auto *page = new QWidget(host);
    page->setObjectName(QStringLiteral("contentColumn"));
    // 所有页面共用 v2 外壳：卡片 / 行 / 字号 / 控件列都由这枚标记命中。
    page->setProperty("fluent", QStringLiteral("v2"));
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, kGenPaneBottom);
    v->setSpacing(0);
    // 宽度由 updateContentColumnWidth() 按窗口逐页固定到 colW（标准 660），
    // 多出来的空间均分到两侧；窗口继续拉宽时卡片不变宽，只有两侧留白变大。
    hostLay->addWidget(page, 0, Qt::AlignHCenter);
    m_stack->addWidget(scroll);

    m_pages.append(page);
    m_pageColumns.append(page);
    m_pageTitles.append(title);
    m_pageDescs.append(desc);
    m_pageBuilders.append(std::function<void()>());
    m_pageBuilt.append(false);
    m_pageKeys.append(QStringList());

    // 侧栏 5 组：组首之前插一枚可隐藏的 10px 留白，留白正中画 1px 发丝线
    // （基础 / 外观 / 图像与性能 / 交互 / 系统与关于），不写组标题（#110 定稿）。
    if (index == 2 || index == 5 || index == 7 || index == 10) {
        auto *gap = new QFrame(m_navLayout->parentWidget());
        gap->setObjectName(QStringLiteral("navGroupGap"));
        gap->setFixedHeight(kGenNavGroupGap);
        m_navLayout->addWidget(gap);
        m_navGroupGaps.insert(index, gap);
    }
    auto *btn = new NavItemButton(title, navGlyphFor(index), m_navLayout->parentWidget(),
                                  false, index);
    btn->setObjectName(QStringLiteral("navItem"));
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->ensurePolished();
    btn->setFixedHeight(kGenNavRowH);
    connect(btn, &QPushButton::clicked, this, [this, index]() { selectPage(index); });
    m_navLayout->addWidget(btn);
    m_tabs.append(btn);

    return page;
}

QWidget *SettingsDialog::addLazyPage(const QString &title, const QString &desc,
                                    void (SettingsDialog::*builder)(QWidget *))
{
    QWidget *page = addPage(title, desc);
    const int index = m_pages.size() - 1;
    m_pageBuilders[index] = [this, builder, page]() { (this->*builder)(page); };
    return page;
}

void SettingsDialog::finishPageLayout(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    // 键盘页例外：热键表自带滚动区，尾部弹簧会把表压成半屏（2026-11-16）。
    // 拆页后下标会漂移，统一按构造期登记的 m_keyboardPageIndex 判断。
    if (index == m_keyboardPageIndex)
        return;
    // 查看器右键菜单页同理：大纲列表自己是一个滚动区，要 stretch 吃满高度；
    // 尾部再加弹簧会与它平分剩余空间，列表只占半屏、下面空一截（2026-11-16）。
    if (index == m_appMenuPageIndex)
        return;
    if (auto *pv = qobject_cast<QVBoxLayout *>(m_pages.at(index)->layout()))
        pv->addStretch(1);
}

void SettingsDialog::ensurePageBuilt(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    if (m_pageBuilt.value(index, true))   // 已建或越界：直接返回
        return;
    m_pageBuilt[index] = true;

    // 记录本次新增绑定的起点：构建后只回填/连接这一段，避免覆盖其它页的
    // 在编草稿（热键 / 语言是待保存项，重放会把手上的改动抹掉）。
    const int chkFrom = m_chkBinds.size();
    const int comboFrom = m_comboBinds.size();
    const int keyFrom = m_keyRows.size();
    const int mouseFrom = m_mouseRows.size();
    const int liveFrom = m_liveChecks.size();
    const int liveComboFrom = m_liveCombos.size();

    QElapsedTimer pageTimer;
    pageTimer.start();
    m_buildPage = m_pages.at(index);
    if (m_pageBuilders.at(index))
        m_pageBuilders.at(index)();
    m_buildPage = nullptr;

    // 归集本页配置键（页级「恢复本页默认」用）：绑定表在本函数里按新增段
    // 自动收集，页专属控件在 build 过程中用 registerPageKey 补登。
    collectPageKeys(index, chkFrom, comboFrom, keyFrom, mouseFrom);

    QWidget *page = m_pages.at(index);
    loadBindingsFromConfig(chkFrom, comboFrom, keyFrom, mouseFrom);
    loadPageWidgets(page);
    levelComboWidths(page);
    finishPageLayout(index);
    rebuildPageSearchIndex(index);
    connectLiveChecks(liveFrom);
    connectLiveCombos(liveComboFrom);
    connectInstantSignals(chkFrom, comboFrom, keyFrom, mouseFrom);
    connectPageWidgets(page);
    capturePendingBaseline(keyFrom);
    if (m_compact)
        applyCompactMetricsToPage(page);   // 窄窗后建的页也要落到紧凑档
    updatePendingNote();
    updateContentColumnWidth();
    probeMark((QByteArrayLiteral("page") + QByteArray::number(index)).constData(),
              pageTimer.nsecsElapsed() / 1000);
}

void SettingsDialog::collectPageKeys(int index, int chkFrom, int comboFrom, int keyFrom,
                                     int mouseFrom)
{
    if (index < 0 || index >= m_pageKeys.size())
        return;
    QStringList keys;
    for (int i = qMax(0, chkFrom); i < m_chkBinds.size(); ++i)
        keys << QString::fromUtf8(m_chkBinds.at(i).key);
    for (int i = qMax(0, comboFrom); i < m_comboBinds.size(); ++i)
        keys << QString::fromUtf8(m_comboBinds.at(i).key);
    for (int i = qMax(0, mouseFrom); i < m_mouseRows.size(); ++i)
        keys << m_mouseRows.at(i).key;
    for (int i = qMax(0, keyFrom); i < m_keyRows.size(); ++i) {
        const KeyRow &r = m_keyRows.at(i);
        if (!r.action.isEmpty()) {
            keys << QStringLiteral("keyboard/%1_key").arg(r.action)
                 << QStringLiteral("keyboard/%1_enabled").arg(r.action);
        }
        if (!r.cmd.isEmpty()) {
            keys << QStringLiteral("keyboard/%1_keys").arg(r.cmd)
                 << QStringLiteral("keyboard/%1_keys_set").arg(r.cmd)
                 << QStringLiteral("keyboard/%1_enabled").arg(r.cmd);
        }
    }
    for (const QString &k : m_pageKeys.value(index)) {
        if (!k.isEmpty() && !keys.contains(k))
            keys << k;
    }
    m_pageKeys[index] = keys;
}

void SettingsDialog::ensureAllPagesBuilt()
{
    if (m_allPagesBuilt)
        return;
    m_allPagesBuilt = true;
    for (int i = 0; i < m_pages.size(); ++i)
        ensurePageBuilt(i);
    buildSearchIndex();
}

void SettingsDialog::selectPage(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    ensurePageBuilt(index);   // 延后构建：首次进入该页时才建内容
    m_stack->setCurrentIndex(index);
    // 查看器右键菜单页（原型 .ap-scroll.ctx-mode）：外层不滚动、不留滚动条槽，
    // 由页内「吸顶区 + 独立滚动大纲 + 常驻预览」三块各自占位；其余页保持常驻
    // 竖向滚动条槽，切页 0px 横向跳动。
    const bool ctxPage = m_appMenuPageIndex >= 0 && index == m_appMenuPageIndex;
    if (auto *pageScroll = qobject_cast<QScrollArea *>(m_stack->currentWidget())) {
        pageScroll->setVerticalScrollBarPolicy(ctxPage ? Qt::ScrollBarAlwaysOff
                                                       : Qt::ScrollBarAlwaysOn);
        if (ctxPage)
            pageScroll->verticalScrollBar()->setValue(0);
    }
    m_pageTitle->setText(m_pageTitles.at(index));
    for (int i = 0; i < m_tabs.size(); ++i)
        m_tabs.at(i)->setChecked(i == index);

    // 页头状态胶囊（原型 renderChromeBars）：键盘页琥珀「勾选即时生效 · 改绑需保存」，
    // 右键菜单页「支持拖拽排序与跨级升降」，关于页灰点「只读信息」，其余页绿点「修改即时生效」。
    const bool appMenu = m_appMenuPageIndex >= 0 && index == m_appMenuPageIndex;
    const bool about = m_aboutPageIndex >= 0 && index == m_aboutPageIndex;
    const bool keyboard = m_keyboardPageIndex >= 0 && index == m_keyboardPageIndex;
    if (m_modeChip) {
        auto *chip = static_cast<ModeChip *>(m_modeChip);
        if (keyboard)
            chip->setState(ModeChip::Amber, tr("勾选即时生效 · 改绑需保存"));
        else if (appMenu)
            chip->setState(ModeChip::Live, tr("支持拖拽排序与跨级升降"));
        else if (about)
            chip->setState(ModeChip::Gray, tr("只读信息"));
        else
            chip->setState(ModeChip::Live, tr("修改即时生效"));
    }
    updateContentColumnWidth();

    // 页头右侧动作位：右键菜单页只给「恢复默认菜单」，其余可配置页给「恢复本页默认」，
    // 关于页只读，两个都不给。
    if (m_btnResetPage)
        m_btnResetPage->setVisible(!appMenu && !about);
    if (m_btnResetAppMenu)
        m_btnResetAppMenu->setVisible(appMenu);
    if (m_pageActionHost)
        m_pageActionHost->setVisible(!about);
}

void SettingsDialog::updateGeneralHeaderSpacing()
{
    // #110：页标题已移到独立的 50px 页头，正文列里不再有标题与分隔线。
    for (QWidget *column : m_pageColumns) {
        if (column && column->layout())
            column->layout()->invalidate();
    }
}

QRect SettingsDialog::currentColumnRect() const
{
    const int index = m_stack ? m_stack->currentIndex() : -1;
    QWidget *column = m_pageColumns.value(index, nullptr);
    if (!column || !m_contentPane)
        return {};
    return QRect(column->mapTo(m_contentPane, QPoint(0, 0)), column->size());
}

void SettingsDialog::updateContentColumnWidth(bool fullLayout)
{
    // 构造中途可能已经收到 resize（resize() 在控件齐备前就调过），缺件直接跳过，
    // 由构造末尾与 showEvent 后的那次重排兜住。
    if (!m_contentLay || !m_navRail || !m_footer)
        return;
    // 内容列：宽度封顶到 kGenContentMaxW，靠 QBoxLayout 的居中把多出来的
    // 空间均分到两侧（align=AlignHCenter 已在外壳上设好）。窗口继续拉宽时
    // 卡片不变宽，只有两侧留白变大；窗口变窄时列跟着收，不再叠第二层内边距。
    const bool outline = m_appMenuPageIndex >= 0 && m_stack->currentIndex() == m_appMenuPageIndex;
    // 13 个导航项在最小窗仍能完整显示。换肤可能重设按钮的最小高度，
    // 仅在约束被样式改写时恢复，不按窗口高度或宽度改变导航尺寸。
    const int navW = m_navRail->width();
    for (auto *button : m_tabs) {
        if (button->minimumHeight() != kGenNavRowH || button->maximumHeight() != kGenNavRowH)
            button->setFixedHeight(kGenNavRowH);
    }
    const int padX = m_compact ? kGenCompactPadX : kGenColumnPadX;
    int colW = qMin(kGenContentMaxW, qMax(0, width() - navW - 1 - 2 * padX));
    if (outline) {
        // 在最小窗保留可用列宽，过渡到常规窗的 33px 两侧留白。
        // 三栏（大纲 + 间隙 24 + 常驻一级预览）放宽到 1160，与图 01 的
        // 「大纲约 880 / 预览 256」对齐；窄窗先压大纲，预览最后才收窄。
        colW = width() - navW - 1;
        constexpr int kColumnPadding = 18 * 2 + 14 * 2;
        const int previewW = qBound(200, colW - kColumnPadding - 360, 280);
        if (auto *scroll = m_appMenuPage
                               ? m_appMenuPage->findChild<QScrollArea *>(
                                     QStringLiteral("appMenuPreviewScroll"))
                               : nullptr) {
            scroll->setFixedWidth(previewW);
        }
        if (m_appMenuPreview) {
            m_appMenuPreview->setMinimumWidth(160);
        }
        if (auto *cap = m_appMenuPage ? m_appMenuPage->findChild<QWidget *>(
                               QStringLiteral("appMenuPreviewCaption"))
                                      : nullptr) {
            cap->hide();
        }
        // 大纲列宽重建会重算整张树（13 页里最贵的一页）：拖动中跳过，
        // 等停手后 finishResize 用 fullLayout=true 补一次。
        if (fullLayout)
            m_layoutAppMenuOutline(qMax(240, colW - kColumnPadding - previewW));
    }
    const int regularWidth = qMin(kGenContentMaxW, qMax(0, width() - navW - 1 - 2 * padX));
    for (int i = 0; i < m_pageColumns.size(); ++i) {
        if (QWidget *column = m_pageColumns.at(i)) {
            if (i == m_appMenuPageIndex) {
                if (outline)
                    column->setFixedWidth(colW);
            } else {
                column->setFixedWidth(regularWidth);
            }
        }
    }
    m_contentLay->setContentsMargins(0, m_compact ? kGenCompactPaneTop : kGenPaneTop,
                                    0, 0);
}

// ---------------------------------------------------------------------------
// 正文外侧留白的滚轮转交（派单 2026-11-22）
// 页内容列居中限宽（kGenContentMaxW），页内滚动区只覆盖这一列；窗口拉宽后
// 两侧留白既不属于卡片列，也不属于页内滚动区，滚轮/触控板事件被沿途控件
// 逐个忽略后冒泡到正文外壳。这里按视口坐标把事件重放给当前页自己的滚动区：
// 沿用它的滚动位置、上下边界与滚动量，卡片宽度不参与滚轮范围。只转发事件，
// 不改任何控件值；已在其它滚动区（页内列表、常驻预览、下拉弹层）消费掉的
// 事件不会走到这里，因此不存在重复消费。
// ---------------------------------------------------------------------------
QScrollArea *SettingsDialog::wheelTarget(const QPoint &contentPos) const
{
    if (!m_stack || !m_contentPane)
        return nullptr;
    auto *page = qobject_cast<QScrollArea *>(m_stack->currentWidget());
    if (!page)
        return nullptr;

    // 「查看器右键菜单」页：大纲与常驻预览保留各自的滚动行为，正文列外留白
    // 跟随大纲。指针落在预览列的标题/说明等非滚动部位时也归预览列自己。
    if (m_appMenuPageIndex >= 0 && m_stack->currentIndex() == m_appMenuPageIndex) {
        if (auto *preview = page->findChild<QScrollArea *>(
                QStringLiteral("appMenuPreviewScroll"))) {
            const QRect previewRect(preview->mapTo(m_contentPane, QPoint(0, 0)),
                                    preview->size());
            if (previewRect.contains(contentPos))
                return preview;
        }
        if (auto *outline = qobject_cast<QScrollArea *>(m_appMenuOutline))
            return outline;
    }
    return page;
}

bool SettingsDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_contentPane && event->type() == QEvent::Wheel && !m_wheelForwarding) {
        auto *wheel = static_cast<QWheelEvent *>(event);
        if (QScrollArea *target = wheelTarget(wheel->position().toPoint())) {
            QWidget *viewport = target->viewport();
            const QPointF local =
                viewport->mapFrom(m_contentPane, wheel->position().toPoint());
            QWheelEvent replay(local, viewport->mapToGlobal(local), wheel->pixelDelta(),
                               wheel->angleDelta(), wheel->buttons(), wheel->modifiers(),
                               wheel->phase(), wheel->inverted(), wheel->source());
            // 滚动区滚到上下边界时会忽略事件并继续向上冒泡，用标志挡住二次转发。
            m_wheelForwarding = true;
            QApplication::sendEvent(viewport, &replay);
            m_wheelForwarding = false;
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void SettingsDialog::applyCompactLayout(bool compact)
{
    if (m_compact == compact)
        return;
    m_compact = compact;

    // 所有已构建页：组间距与行高按档位收放（字号与控件尺寸不变）。
    // 未构建的页在 ensurePageBuilt() 里按 m_compact 补一次。
    for (int i = 0; i < m_pages.size(); ++i) {
        if (m_pageBuilt.value(i))
            applyCompactMetricsToPage(m_pages.at(i));
    }
    updateGeneralHeaderSpacing();
    updateContentColumnWidth();
}

void SettingsDialog::applyCompactMetricsToPage(QWidget *page)
{
    if (!page)
        return;
    const bool compact = m_compact;
    {
        int index = 0;
        if (auto *lay = page->layout()) {
            for (int i = 0; i < lay->count(); ++i) {
                QWidget *sec = lay->itemAt(i) ? lay->itemAt(i)->widget() : nullptr;
                if (!sec || sec->objectName() != QLatin1String("pageSection"))
                    continue;
                if (auto *v = qobject_cast<QVBoxLayout *>(sec->layout())) {
                    const int gap = index == 0
                        ? (compact ? kGenCompactFirstGap : kGenFirstGap)
                        : (compact ? kGenCompactGroupGap : kGenGroupGap);
                    v->setContentsMargins(0, gap, 0, 0);
                    for (int k = 0; k < v->count(); ++k) {
                        if (auto *sp = v->itemAt(k)->spacerItem())
                            sp->changeSize(0, compact ? 4 : 6);
                    }
                }
                ++index;
            }
        }
        for (QWidget *row : page->findChildren<QWidget *>(QStringLiteral("settingRow"))) {
            row->setMinimumHeight(compact ? kGenCompactRowH : kGenRowH);
            if (auto *h = qobject_cast<QHBoxLayout *>(row->layout())) {
                const int padY = compact ? 2 : kRowPadY;
                h->setContentsMargins(kGenRowPadX, padY, kGenRowPadX, padY);
                if (auto *left = qobject_cast<QVBoxLayout *>(h->itemAt(0)->layout()))
                    left->setSpacing(compact ? 1 : 2);
            }
        }
    }
}

QSize SettingsDialog::minimumSizeHint() const
{
    return QSize(kDlgMinW, kDlgMinH);
}

void SettingsDialog::resizeEvent(QResizeEvent *event)
{
    QDialog::resizeEvent(event);
    if (m_toast)
        m_toast->reposition();
    // 2026-12-14 撕裂治理：无边框半透明窗在拖动改尺寸时，Windows 先把窗口矩形
    // 改掉、Qt 后补绘制，单帧越重露底越明显。旧实现每个 WM_SIZE 都同步跑
    // applyCompactLayout（逐行改最小高）+ 两次 updateContentColumnWidth，
    // 拖动时每帧整页重排，肉眼就是边缘撕裂。
    // 现在分两段：拖动中（WM_ENTERSIZEMOVE 置位）只按 60Hz 刷外壳宽度；
    // 档位切换 / 大纲列宽 / 滚动锚点统一等停手后由 finishResize 补一次。
    if (m_liveResize) {
        if (!m_frameTimer) {
            m_frameTimer = new QTimer(this);
            m_frameTimer->setSingleShot(true);
            m_frameTimer->setTimerType(Qt::PreciseTimer);
            connect(m_frameTimer, &QTimer::timeout, this,
                    [this]() { updateContentColumnWidth(false); });
        }
        if (!m_frameTimer->isActive())
            m_frameTimer->start(16);
        scheduleResizeFinish();
        return;
    }
    // 程序化改尺寸（最大化 / 还原 / 跨屏 DPI / 首窗定尺）不走拖动窗口，
    // 一次到位重排，避免看到半成品。
    finishResize();
}

void SettingsDialog::scheduleResizeFinish()
{
    if (!m_settleTimer) {
        m_settleTimer = new QTimer(this);
        m_settleTimer->setSingleShot(true);
        connect(m_settleTimer, &QTimer::timeout, this, &SettingsDialog::finishResize);
    }
    // 拖动中只要还有新的 WM_SIZE 就一直顺延；真正停手由 WM_EXITSIZEMOVE
    // 立刻触发，这里只是兜底（比如拖动被系统打断没有收到 EXITSIZEMOVE）。
    m_settleTimer->start(200);
}

void SettingsDialog::finishResize()
{
    if (m_frameTimer && m_frameTimer->isActive())
        m_frameTimer->stop();
    if (m_settleTimer && m_settleTimer->isActive())
        m_settleTimer->stop();
    // 右键菜单页大纲滚动锚点：拖动时不动，停手后一次保存/恢复。
    std::function<void()> restore;
    if (m_saveAppMenuScroll && m_appMenuPage && m_appMenuPage->isVisible())
        restore = m_saveAppMenuScroll();
    applyCompactLayout(width() < kGenCompactThreshold);
    updateContentColumnWidth(true);
    if (restore) {
        restore();
        QTimer::singleShot(0, this, restore);
    }
    if (m_toast)
        m_toast->reposition();
}

void SettingsDialog::toggleMaximized()
{
    if (isMaximized())
        showNormal();
    else
        showMaximized();
    // 最大化/还原本身也触发 resizeEvent，这里立刻补一次完整重排，
    // 不等 200ms 去抖（否则会看到先旧后新的二次跳）。
    finishResize();
}

// ===========================================================================
// 控件工厂
// ===========================================================================

// ---------------------------------------------------------------------------
// 分组头：分组图标 + 名称 + 状态摘要。
// 折叠交互已按用户实测反馈停用（点标题会误收起），卡片始终展开，这里只保留
// 标题行本身——不响应鼠标、不给焦点、不画 chevron。将来若要恢复折叠，在
// mouseReleaseEvent 里接回切换即可。标题沿用 sectionTitle 的样式与左边线，
// 图标落在同一 11px 起始位。
// ---------------------------------------------------------------------------
class SectionHeader : public QWidget
{
public:
    SectionHeader(const QString &title, const QString &iconName, QWidget *parent)
        : QWidget(parent)
    {
        setMinimumHeight(26);

        auto *h = new QHBoxLayout(this);
        h->setContentsMargins(kRowPadX, 0, kRowPadX, 0);
        h->setSpacing(8);

        if (!iconName.isEmpty()) {
            auto *icon = new QLabel(this);
            icon->setFixedSize(16, 16);
            icon->setPixmap(MenuIcons::pixmap(iconName, UiStyle::fluent::textColor(), 16));
            h->addWidget(icon, 0, Qt::AlignVCenter);
        }

        auto *t = new QLabel(title, this);
        t->setObjectName(QStringLiteral("sectionTitle"));
        // 左边线由 header 的 11px 内边距承担，applyPageRhythm 不再二次缩进。
        t->setProperty("collapseHead", true);
        h->addWidget(t, 0, Qt::AlignVCenter);
        h->addStretch(1);

        m_summary = new QLabel(this);
        m_summary->setVisible(false);
        h->addWidget(m_summary, 0, Qt::AlignVCenter);
    }

    // 状态摘要：已开启 / 总数；全开绿、全关灰、部分橙（与开关态同源）。
    void setSummary(int on, int total)
    {
        if (total <= 0) {
            m_summary->setVisible(false);
            return;
        }
        m_summary->setVisible(true);
        m_summary->setText(QStringLiteral("%1/%2").arg(on).arg(total));
        const QColor c = (on == total) ? UiStyle::fluent::statusOkColor()
                        : (on == 0)    ? UiStyle::fluent::descColor()
                                       : UiStyle::fluent::statusWarnColor();
        m_summary->setStyleSheet(QStringLiteral("font-size:11px;color:%1;")
                                     .arg(c.name(QColor::HexRgb)));
    }

private:
    QLabel *m_summary = nullptr;
};

// ---------------------------------------------------------------------------
// 父项行末端的展开箭头：指向右 = 子项已收起，指向下 = 已展开。
// 纯绘制、不接收鼠标（点击交给整行判断），颜色每次重绘现取，深浅色切换不残留。
// ---------------------------------------------------------------------------
class RowChevron : public QWidget
{
public:
    explicit RowChevron(QWidget *parent) : QWidget(parent)
    {
        setFixedSize(16, 16);
        setAttribute(Qt::WA_TransparentForMouseEvents, true);
    }
    void setExpanded(bool on)
    {
        if (m_expanded == on)
            return;
        m_expanded = on;
        setProperty("expanded", on);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(UiStyle::fluent::descColor(), 1.4, Qt::SolidLine,
                      Qt::RoundCap, Qt::RoundJoin));
        p.translate(width() / 2.0, height() / 2.0);
        if (m_expanded)
            p.rotate(90);
        p.drawLine(QPointF(-1.8, -3.0), QPointF(1.6, 0.0));
        p.drawLine(QPointF(1.6, 0.0), QPointF(-1.8, 3.0));
    }

private:
    bool m_expanded = true;
};

// ---------------------------------------------------------------------------
// 行点击转发：父项行本身、标题、说明、图标都不吃鼠标事件，这里统一收左键
// 单击（按下与抬起位移 ≤4px 才算点击），交给回调切换子项显隐。
// 开关是子控件且自己接收事件，点开关不会走到这里。
// ---------------------------------------------------------------------------
class RowClickRelay : public QObject
{
public:
    RowClickRelay(std::function<void()> onClick, QObject *parent)
        : QObject(parent), m_onClick(std::move(onClick))
    {
    }

protected:
    bool eventFilter(QObject *, QEvent *e) override
    {
        if (e->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(e);
            if (me->button() == Qt::LeftButton) {
                m_pressPos = me->position().toPoint();
                m_pressed = true;
            }
            return false;   // 不拦截，行照常收到 hover/重绘
        }
        if (e->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(e);
            if (m_pressed && me->button() == Qt::LeftButton) {
                m_pressed = false;
                if ((me->position().toPoint() - m_pressPos).manhattanLength() <= 4) {
                    if (m_onClick)
                        m_onClick();
                    return true;
                }
            }
        }
        return false;
    }

private:
    std::function<void()> m_onClick;
    QPoint m_pressPos;
    bool m_pressed = false;
};

QWidget *SettingsDialog::beginCollapsibleSection(QWidget *page, const QString &title,
                                                 const QString &iconName, int topGap)
{
    auto *pageLay = qobject_cast<QVBoxLayout *>(page->layout());
    if (!pageLay)
        return page;

    auto *sec = new QWidget(page);
    sec->setObjectName(QStringLiteral("pageSection"));
    auto *v = new QVBoxLayout(sec);
    v->setContentsMargins(0, topGap >= 0 ? topGap : kGroupTop, 0, 0);
    v->setSpacing(0);

    auto *card = new QFrame(sec);
    card->setObjectName(QStringLiteral("setGroup"));
    auto *cardLay = new QVBoxLayout(card);
    cardLay->setContentsMargins(0, 0, 0, 0);
    cardLay->setSpacing(0);

    auto *head = new SectionHeader(title, iconName, sec);
    head->setObjectName(QStringLiteral("sectionHeader"));
    v->addWidget(head);
    v->addSpacing(6);
    v->addWidget(card);
    // 卡片常显：折叠交互已停用，标题行只承载图标与摘要，点它不会收起内容。

    pageLay->addWidget(sec);
    return sec;
}

QWidget *SettingsDialog::beginSection(QWidget *page, const QString &title, int topGap,
                                      QWidget *headerRight)
{
    auto *pageLay = qobject_cast<QVBoxLayout *>(page->layout());
    if (!pageLay)
        return page;

    auto *sec = new QWidget(page);
    // 标记分组壳：applyPageRhythm() 按页面顺序统一首组 / 组间距，不再逐页传参。
    sec->setObjectName(QStringLiteral("pageSection"));
    auto *v = new QVBoxLayout(sec);
    v->setContentsMargins(0, topGap >= 0 ? topGap : kGroupTop, 0, 0);
    v->setSpacing(0);

    if (!title.isEmpty()) {
        auto *t = new QLabel(title, sec);
        t->setObjectName(QStringLiteral("sectionTitle"));
        if (headerRight) {
            // #110：原型 .ap-sec-hd 右侧动作（如「恢复默认」）与标题同一行，
            // 行内左右各内缩 12，标题不再自带边距。
            auto *headRow = new QWidget(sec);
            headRow->setObjectName(QStringLiteral("sectionHeaderRow"));
            auto *hl = new QHBoxLayout(headRow);
            hl->setContentsMargins(12, 0, 12, 0);
            hl->setSpacing(8);
            t->setProperty("headerInRow", true);
            hl->addWidget(t);
            hl->addStretch(1);
            hl->addWidget(headerRight, 0, Qt::AlignVCenter);
            v->addWidget(headRow);
        } else {
            // 与行文案共用左边线（卡片内行左内边距 14、分组标题 12）。
            t->setContentsMargins(12, 0, 0, 0);
            v->addWidget(t);
        }
        v->addSpacing(6);
    }

    auto *card = new QFrame(sec);
    card->setObjectName(QStringLiteral("setGroup"));
    auto *cardLay = new QVBoxLayout(card);
    cardLay->setContentsMargins(0, 0, 0, 0);
    cardLay->setSpacing(0);
    v->addWidget(card);

    pageLay->addWidget(sec);
    return sec;
}

QWidget *SettingsDialog::groupCard(QWidget *section) const
{
    return section ? section->findChild<QFrame *>(QStringLiteral("setGroup")) : nullptr;
}

void SettingsDialog::applyPageRhythm(QWidget *page, int firstGap, int groupGap,
                                    int rowH, int ctlW)
{
    if (!page)
        return;

    // v2 母版：所有设置页共用同一套卡片 / 行 / 字号 / 控件列。每个页面在
    // addPage 时已打上 fluent=v2，这里再把本页生成的控件逐类打标，供
    // extraQss 的属性选择器命中。参数留空即用 v2 默认 16/12/47/154。
    const int fg = firstGap >= 0 ? firstGap : kPageFirstGap;
    const int gg = groupGap >= 0 ? groupGap : kPageGroupGap;
    const int rh = rowH >= 0 ? rowH : kPageRowH;
    const int rowWithDesc = rowH >= 0 ? rowH : kPageRowH;
    const int cw = ctlW >= 0 ? ctlW : kPageCtlW;
    const bool isFirstPage = !m_pages.isEmpty() && m_pages.at(0) == page;

    const char *marks[] = { "setGroup", "rowLine", "settingRow", "rowLabel",
                            "rowDesc", "sectionTitle", "setNote" };
    for (const char *name : marks) {
        for (QWidget *w : page->findChildren<QWidget *>(QLatin1String(name)))
            w->setProperty("fluent", QStringLiteral("v2"));
    }
    // 2026-11-17 去描边先只落「一般」页（首块验收页），其他页等内容样式确认后再推广：
    // 本页卡片单独打 genEdge=none，QSS 用属性选择器压掉外圈描边，其余页保持原样。
    if (isFirstPage) {
        for (QWidget *w : page->findChildren<QWidget *>(QStringLiteral("setGroup")))
            w->setProperty("genEdge", QStringLiteral("none"));
    }
    for (QPushButton *b : page->findChildren<QPushButton *>()) {
        if (b->objectName() == QLatin1String("miniBtn")
            || b->objectName() == QLatin1String("appleSwatch"))
            continue;   // 迷你按钮保持 22 高，不套 30 高控件规格
        b->setProperty("fluent", QStringLiteral("v2"));
    }
    for (QComboBox *c : page->findChildren<QComboBox *>())
        c->setProperty("fluent", QStringLiteral("v2"));
    for (QCheckBox *cb : page->findChildren<QCheckBox *>())
        cb->setProperty("fluent", QStringLiteral("v2"));

    // 分组顶部间距：首组 fg，其余 gg。
    int index = 0;
    if (auto *lay = page->layout()) {
        for (int i = 0; i < lay->count(); ++i) {
            QLayoutItem *item = lay->itemAt(i);
            QWidget *sec = item ? item->widget() : nullptr;
            if (!sec || sec->objectName() != QLatin1String("pageSection"))
                continue;
            if (auto *v = qobject_cast<QVBoxLayout *>(sec->layout()))
                v->setContentsMargins(0, index == 0 ? fg : gg, 0, 0);
            ++index;
        }
    }

    // 行高、卡片内边距 14、文案与控件相隔 16；控件列整页同宽并右对齐。
    // 一般页（首块验收页）控件列固定 154；其他页先量后设，避免杂项路径输入
    // 或上下文菜单长状态被 154 挤扁。
    QList<QWidget *> rows;
    int ctlWidth = cw;
    for (QWidget *row : page->findChildren<QWidget *>(QStringLiteral("settingRow"))) {
        rows.append(row);
        if (isFirstPage)
            continue;
        row->ensurePolished();
        if (auto *ctl = row->findChild<QWidget *>(QStringLiteral("rowControls"))) {
            ctl->ensurePolished();
            ctlWidth = qMax(ctlWidth, ctl->sizeHint().width() + 8);
        }
    }
    for (QWidget *row : rows) {
        // #110 原型 .ap-row 一律 min-height 44（不再分单行 / 双行）；说明换行或
        // 多行内容仍由文字自然撑高，不做封顶、不删说明。
        row->setMinimumHeight(rowWithDesc);
        if (auto *h = qobject_cast<QHBoxLayout *>(row->layout())) {
            h->setContentsMargins(kGenRowPadX, kRowPadY, kGenRowPadX, kRowPadY);
            h->setSpacing(kGenTextGap);
        }
        if (auto *ctl = row->findChild<QWidget *>(QStringLiteral("rowControls"))) {
            ctl->setFixedWidth(ctlWidth);
            if (auto *hl = qobject_cast<QHBoxLayout *>(ctl->layout()))
                hl->insertStretch(0, 1);
        }
    }

    for (QLabel *t : page->findChildren<QLabel *>(QStringLiteral("sectionTitle"))) {
        t->setProperty("variant", QStringLiteral("page"));
        // 折叠头的标题已经落在 header 的 11px 内边距上（前面还有分组图标），
        // 再套一次左边距会和图标错位。分组标题按原型 .ap-sec-hd 左内缩 12；
        // 带右侧动作的标题已经装在 sectionHeaderRow 里，边距由那一行给。
        if (!t->property("collapseHead").toBool()
            && !t->property("headerInRow").toBool())
            t->setContentsMargins(12, 0, 12, 0);
    }
    for (QLabel *n : page->findChildren<QLabel *>(QStringLiteral("setNote")))
        n->setContentsMargins(12, 6, 12, 0);
}

SettingsDialog::SettingRowParts SettingsDialog::addSettingRow(QWidget *section,
                                                              const QString &label,
                                                              const QString &desc)
{
    SettingRowParts out;
    auto *card = groupCard(section);
    if (!card)
        return out;

    // 行间 1px 分隔：组卡片里已有内容才插，避免出现首行顶线。
    if (auto *cardLay = qobject_cast<QVBoxLayout *>(card->layout())) {
        if (cardLay->count() > 0) {
            auto *line = new QFrame(card);
            line->setObjectName(QStringLiteral("rowLine"));
            line->setFixedHeight(1);
            cardLay->addWidget(line);
        }
    }

    auto *row = new QWidget(card);
    row->setObjectName(QStringLiteral("settingRow"));
    // 整行悬停：WA_Hover 让行（含子控件的祖先链）收到 HoverEnter/Leave，
    // QSS `#settingRow:hover` 只提亮行底，不改变任何控件尺寸。
    row->setAttribute(Qt::WA_Hover, true);
    row->setMinimumHeight(kRowMinH);
    auto *h = new QHBoxLayout(row);
    h->setContentsMargins(kGenRowPadX, kRowPadY, kGenRowPadX, kRowPadY);
    h->setSpacing(kGenTextGap);

    auto *left = new QVBoxLayout;
    left->setContentsMargins(0, 0, 0, 0);
    // #110 原型 .ap-row-text：标题 13px + 说明 11.5px，间距 2。
    left->setSpacing(2);
    out.label = new QLabel(label, row);
    out.label->setObjectName(QStringLiteral("rowLabel"));
    out.label->setWordWrap(true);
    left->addStretch(1);
    left->addWidget(out.label);
    if (!desc.isEmpty()) {
        out.desc = new QLabel(desc, row);
        out.desc->setObjectName(QStringLiteral("rowDesc"));
        out.desc->setWordWrap(true);
        left->addWidget(out.desc);
    }
    left->addStretch(1);
    h->addLayout(left, 1);

    auto *ctlHost = new QWidget(row);
    ctlHost->setObjectName(QStringLiteral("rowControls"));
    auto *ctl = new QHBoxLayout(ctlHost);
    ctl->setContentsMargins(0, 0, 0, 0);
    ctl->setSpacing(8);
    out.controls = ctl;
    h->addWidget(ctlHost, 0, Qt::AlignVCenter);

    if (auto *cardLay = qobject_cast<QVBoxLayout *>(card->layout()))
        cardLay->addWidget(row);
    out.row = row;
    return out;
}

QHBoxLayout *SettingsDialog::addRow(QWidget *section, const QString &label,
                                    const QString &desc)
{
    return addSettingRow(section, label, desc).controls;
}

QCheckBox *SettingsDialog::addCheck(QWidget *section, const QString &text, const char *key,
                                    bool inverted, bool def)
{
    return addSwitchRow(section, text, QString(), key, inverted, def);
}

// 页面拆分用包装：一行转发到匿名空间助手，供 SettingsDialog.Pages.cpp 调用。
namespace {
QString setioTr(const char *text);
QString themeMode(const QString &setting);
} // namespace

void SettingsDialog::pageDescToRowTip(QWidget *control, const QString &text)
{
    descToRowTip(control, text);
}

void SettingsDialog::pagePopulateLanguageCombo(QComboBox *combo)
{
    populateLanguageCombo(combo);
}

QString SettingsDialog::pageSetioTr(const char *text)
{
    return setioTr(text);
}

QString SettingsDialog::pageSGet(const char *key, const QString &def)
{
    return sGet(key, def);
}

bool SettingsDialog::pageBGet(const char *key, bool def)
{
    return bGet(key, def);
}

QString SettingsDialog::pageThemeMode(const QString &setting)
{
    return themeMode(setting);
}

int SettingsDialog::pageComboH() const { return kComboH; }
int SettingsDialog::pageGenCtrlH() const { return kGenCtrlH; }
int SettingsDialog::pageGenFirstGap() const { return kGenFirstGap; }
int SettingsDialog::pageGenGroupGap() const { return kGenGroupGap; }
int SettingsDialog::pageGenRowH() const { return kGenRowH; }
int SettingsDialog::pageGenRowPadX() const { return kGenRowPadX; }
int SettingsDialog::pageRowPadY() const { return kRowPadY; }

PillToggle *SettingsDialog::addSwitchRow(QWidget *section, const QString &label,
                                         const QString &desc, const char *key,
                                         bool inverted, bool def)
{
    SettingRowParts parts = addSettingRow(section, label, desc);
    if (!parts.row)
        return nullptr;

    auto *cb = new PillToggle(parts.row);
    cb->setAccessibleName(label);
    if (!desc.isEmpty())
        cb->setToolTip(desc);
    parts.controls->addWidget(cb, 0, Qt::AlignVCenter);
    if (key) {
        cb->setProperty("cfgKey", QString::fromLatin1(key));   // 即时化取证探针按配置键定位开关
        m_chkBinds.append({ cb, key, inverted, def });
    }
    return cb;
}

QLabel *SettingsDialog::makeToggleLabel(const QString &text, const QString &objectName)
{
    auto *lab = new QLabel(text);
    lab->setObjectName(objectName);
    lab->setWordWrap(true);
    return lab;
}

namespace {

// 主题来源值 → 运行态实际配色（"system" 按 Windows 当前深浅解析）。
QString themeMode(const QString &setting)
{
    return Theme::resolveMode(setting) == Theme::Mode::Light ? QStringLiteral("light")
                                                            : QStringLiteral("dark");
}

// 整行命中：标题 / 说明 / 行内空白都走同一次开关激活。轨道本身由 PillToggle
// 自己处理，不装过滤器，避免一次点击激活两次。按下后移出再松开按取消处理；
// 禁用行只吞事件、不激活。
class ToggleRowHitFilter final : public QObject
{
public:
    ToggleRowHitFilter(PillToggle *toggle, QWidget *row, QObject *parent)
        : QObject(parent)
        , m_toggle(toggle)
        , m_row(row)
    {
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::MouseButtonPress) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() != Qt::LeftButton)
                return false;
            m_pressed = m_toggle->isEnabled();
            return true;   // 吃掉按下：标签不抢焦点，松手仍按整行判定
        }
        if (event->type() == QEvent::MouseButtonRelease) {
            auto *me = static_cast<QMouseEvent *>(event);
            if (me->button() != Qt::LeftButton)
                return false;
            const bool pressed = m_pressed;
            m_pressed = false;
            if (!pressed || !m_toggle->isEnabled())
                return true;   // 禁用行点任何位置都无效
            const QPoint globalPos = me->globalPosition().toPoint();
            if (!QRect(m_row->mapToGlobal(QPoint(0, 0)), m_row->size()).contains(globalPos))
                return true;   // 按下后移出再松开：取消激活
            m_toggle->click();
            return true;
        }
        return false;
    }

private:
    PillToggle *m_toggle = nullptr;
    QWidget *m_row = nullptr;
    bool m_pressed = false;
};

} // namespace

SettingsDialog::ToggleRow SettingsDialog::addToggleRow(QWidget *section, const QString &label,
                                                       const QString &desc,
                                                       const QString &accessibleName)
{
    ToggleRow out;
    SettingRowParts parts = addSettingRow(section, label, desc);
    if (!parts.row)
        return out;

    out.label = parts.label;
    out.desc = parts.desc;
    out.row = parts.row;
    out.toggle = new PillToggle(parts.row);
    out.toggle->setAccessibleName(accessibleName);
    out.toggle->setToolTip(desc);
    parts.controls->addWidget(out.toggle, 0, Qt::AlignVCenter);

    // 启用行的标题、说明和行内空白都是开关命中区；焦点仍只在轨道上。
    out.label->setCursor(Qt::PointingHandCursor);
    if (out.desc)
        out.desc->setCursor(Qt::PointingHandCursor);
    parts.row->setCursor(Qt::PointingHandCursor);
    auto *hit = new ToggleRowHitFilter(out.toggle, parts.row, parts.row);
    out.label->installEventFilter(hit);
    if (out.desc)
        out.desc->installEventFilter(hit);
    parts.row->installEventFilter(hit);
    return out;
}

PillToggle *SettingsDialog::addPillCheck(QWidget *section, const QString &label,
                                         const char *key, bool inverted, bool def,
                                         const QString &timing)
{
    ToggleRow row = addToggleRow(section, label, timing, label);
    // 与 addCheck 同一张绑定表：loadFromConfig 回填、onAccepted 写盘都复用，
    // 保证胶囊只是换了外壳，配置键与保存路径不变。
    if (row.toggle)
        m_chkBinds.append({ row.toggle, key, inverted, def });
    return row.toggle;
}

QComboBox *SettingsDialog::makePopupCombo(QWidget *parent)
{
    auto *combo = new PopupComboBox(parent);
    if (parent && parent->objectName() == QLatin1String("settingRow"))
        parent->setProperty("comboRow", true);
    combo->setFixedHeight(kComboH);
    return combo;
}

QComboBox *SettingsDialog::addComboRow(QWidget *section, const QString &label,
                                       const QString &desc, const char *key,
                                       const QString &def,
                                       const QList<QPair<QString, QString>> &options,
                                       int minWidth)
{
    SettingRowParts parts = addSettingRow(section, label, desc);
    if (!parts.row)
        return nullptr;

    auto *combo = makePopupCombo(parts.row);
    for (const auto &opt : options)
        combo->addItem(opt.second, opt.first);
    combo->setCursor(Qt::PointingHandCursor);
    combo->setFixedHeight(kComboH);
    if (!desc.isEmpty())
        combo->setToolTip(desc);

    // 宽度按最长选项计算（含箭头与左右内边距），同页再由 levelComboWidths
    // 统一到最大需求；上下限避免超长选项把控件列撑爆。
    int req = minWidth;
    if (req <= 0) {
        const QFontMetrics fm(combo->font());
        for (const auto &opt : options)
            req = qMax(req, fm.horizontalAdvance(opt.second));
        req += 44;
        req = qBound(160, req, 260);
    }
    combo->setProperty("reqW", req);
    combo->setFixedWidth(req);
    combo->setMinimumWidth(req);
    combo->setMaximumWidth(req);
    parts.controls->addWidget(combo, 0, Qt::AlignVCenter);

    if (key)
        m_comboBinds.append({ combo, key, def });
    // 把禁用项的 tooltip 复制到 UserRole+1：pop-up 委托在次行显示禁用原因，
    // 不用悬停才看得到（规格 §Pop-up button）。
    for (int i = 0; i < combo->count(); ++i) {
        const QString tip = combo->itemData(i, Qt::ToolTipRole).toString();
        if (!tip.isEmpty())
            combo->setItemData(i, tip, Qt::UserRole + 1);
    }
    return combo;
}

// #110：互斥值行 → Apple 分段控制器（原型 .ap-seg）。隐藏的数据孪生下拉承担
// 绑定表 / 回填 / 恢复默认 / 即时下发四件事，段只负责显示与点击。
QComboBox *SettingsDialog::addSegRow(QWidget *section, const QString &label,
                                     const QString &desc, const char *key,
                                     const QString &def,
                                     const QList<QPair<QString, QString>> &options)
{
    SettingRowParts parts = addSettingRow(section, label, desc);
    if (!parts.row)
        return nullptr;

    auto *combo = makePopupCombo(parts.row);
    for (const auto &opt : options)
        combo->addItem(opt.second, opt.first);
    combo->setProperty("reqW", 0);   // 不参与同页下拉统一宽度
    combo->hide();
    if (key)
        m_comboBinds.append({ combo, key, def });

    auto *seg = new AppleSegmentedControl(parts.row);
    for (const auto &opt : options)
        seg->addItem(opt.first, opt.second);
    seg->setValue(combo->currentData().toString());
    seg->setAccessibleName(label);
    if (!desc.isEmpty())
        seg->setToolTip(desc);
    parts.controls->addWidget(seg, 0, Qt::AlignVCenter);

    QPointer<QComboBox> twin(combo);
    seg->onChange = [twin](const QString &value) {
        if (!twin)
            return;
        const int idx = twin->findData(value);
        if (idx >= 0 && idx != twin->currentIndex())
            twin->setCurrentIndex(idx);
    };
    // 回填 / 恢复默认 / 运行态回退都落在隐藏下拉上，段跟着同步。
    connect(combo, &QComboBox::currentIndexChanged, seg, [seg, combo]() {
        seg->setValue(combo->currentData().toString());
    });
    return combo;
}

void SettingsDialog::levelComboWidths(QWidget *page)
{
    if (!page)
        return;
    int widest = 0;
    for (QComboBox *combo : page->findChildren<QComboBox *>()) {
        // 键盘页没有下拉；语言页单行自然保持自身需求。
        widest = qMax(widest, combo->property("reqW").toInt());
    }
    if (widest <= 0)
        return;
    for (QComboBox *combo : page->findChildren<QComboBox *>()) {
        if (combo->property("reqW").toInt() <= 0)
            continue;   // 专项控件（书签上限等）保留既有宽度
        combo->setFixedWidth(widest);
        combo->setMinimumWidth(widest);
        combo->setMaximumWidth(widest);
    }
}

QLabel *SettingsDialog::addHint(QWidget *section, const QString &text)
{
    // #110：说明文字按原型 .ap-footnote 落在卡片外面（12px 左内缩、卡片下 6px），
    // 不再塞进卡片里占一行、也不再吃行分隔线。
    if (section) {
        if (auto *v = qobject_cast<QVBoxLayout *>(section->layout())) {
            auto *lab = new QLabel(text, section);
            lab->setObjectName(QStringLiteral("setNote"));
            lab->setWordWrap(true);
            lab->setContentsMargins(12, 6, 12, 0);
            v->addWidget(lab);
            return lab;
        }
    }
    auto *card = groupCard(section);
    if (!card)
        return nullptr;
    auto *lab = new QLabel(text, card);
    lab->setObjectName(QStringLiteral("setNote"));
    lab->setWordWrap(true);
    lab->setContentsMargins(kRowPadX, 8, kRowPadX, 9);
    if (auto *cardLay = qobject_cast<QVBoxLayout *>(card->layout()))
        cardLay->addWidget(lab);
    return lab;
}

QPushButton *SettingsDialog::addButton(QWidget *parent, const QString &text)
{
    auto *btn = new QPushButton(text, parent);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFixedHeight(kComboH);
    return btn;
}

QPushButton *SettingsDialog::addMiniButton(QWidget *parent, const QString &text)
{
    auto *btn = new QPushButton(text, parent);
    btn->setObjectName(QStringLiteral("miniBtn"));
    btn->setCursor(Qt::PointingHandCursor);
    btn->setFixedHeight(22);
    return btn;
}

// ===========================================================================
// 诚实化：零消费项灰显
// ===========================================================================

namespace {

// 单一文案：所有"尚未实现"项共用一句。文案散落在十几处，将来改动/翻译必走样。
QString unavailableTip()
{
    return QObject::tr("该选项暂未实现，将在后续版本提供。");
}

// 设置导出/导入的新文案：显式写 context，和 SettingsDialog 的裸 tr() 同一个
// context（"SettingsDialog"），但按派单硬约束一律走 QCoreApplication::translate。
QString setioTr(const char *text)
{
    return QCoreApplication::translate("SettingsDialog", text);
}

// 批次23 #88：语言页「下载更多语言」的发布页地址（改前硬编码在按钮 lambda 里，
// 现在状态行也要给出同一个地址，提到一处常量避免两处走样）。
constexpr const char *kLanguagePageUrl = "https://github.com/xdsT2/soleview";

// 批次23 #88/#89：外部打开的唯一入口。SOLEVIEW_TEST_OPENURL=ok|fail（兼容 QUIKVIEW_TEST_OPENURL）
// 时只注入结果、不真的拉起浏览器 / 文件管理器，取证不污染用户系统状态。
bool openExternalUrl(const QUrl &url)
{
    QByteArray inject = qgetenv("SOLEVIEW_TEST_OPENURL").trimmed().toLower();
    if (inject.isEmpty())
        inject = qgetenv("QUIKVIEW_TEST_OPENURL").trimmed().toLower();
    if (inject == "ok")
        return true;
    if (inject == "fail")
        return false;
    return QDesktopServices::openUrl(url);
}

} // namespace
const char *SettingsDialog::pageLanguagePageUrl() const { return kLanguagePageUrl; }


void SettingsDialog::markUnavailable(QWidget *w)
{
    if (!w)
        return;
    w->setEnabled(false);           // 不可交互：点击 / Tab / 键盘都不响应
    w->setCursor(Qt::ArrowCursor);  // 收掉手型，别"看起来能点"
    w->setToolTip(unavailableTip());
}

QCheckBox *SettingsDialog::addCheckUnavailable(QWidget *section, const QString &text,
                                               const char *key, bool inverted, bool def)
{
    QCheckBox *cb = addCheck(section, text, key, inverted, def);
    markUnavailable(cb);
    return cb;
}

QComboBox *SettingsDialog::addComboRowUnavailable(QWidget *section, const QString &label,
                                                  const QString &desc, const char *key,
                                                  const QString &def,
                                                  const QList<QPair<QString, QString>> &options,
                                                  int minWidth)
{
    QComboBox *combo = addComboRow(section, label, desc, key, def, options, minWidth);
    markUnavailable(combo->parentWidget()->parentWidget());   // 整行（行标签 + 下拉）一起灰
    return combo;
}

// ===========================================================================
// 1. 一般
// ===========================================================================


// ===========================================================================
// 2. 浏览
// ===========================================================================


// ===========================================================================
// 2.5 外观（第 18 期：主题三档 + 磨砂材质）
// ===========================================================================




QString SettingsDialog::themeFromControls() const
{
    if (m_themeCombo) {
        const QString v = m_themeCombo->currentData().toString();
        if (v == QLatin1String("system") || v == QLatin1String("light")
            || v == QLatin1String("dark"))
            return v;
    }
    return QStringLiteral("dark");
}

void SettingsDialog::syncThemeControls(const QString &theme)
{
    if (!m_themeCombo)
        return;
    const QString v = (theme == QLatin1String("system") || theme == QLatin1String("light"))
        ? theme : QStringLiteral("dark");
    const int idx = m_themeCombo->findData(v);
    const QSignalBlocker blocker(m_themeCombo);
    m_themeCombo->setCurrentIndex(idx >= 0 ? idx : 2);
    m_themeLast = theme;
    // #110 主题预览卡跟着当前来源走（回填 / 回滚 / 跟随系统都走这一处）。
    // 卡片类在每个 TU 里各有一份定义，这里只按动态属性驱动，不做跨 TU 转换。
    for (QWidget *card : findChildren<QWidget *>(QStringLiteral("themeCard"))) {
        const bool on = card->property("themeKey").toString() == v;
        if (card->property("appleSelected").toBool() != on) {
            card->setProperty("appleSelected", on);
            card->update();
        }
    }
}

void SettingsDialog::updateThemeControlStates()
{
    // 单一 pop-up 字段没有互斥禁用项；三个值始终都可选。
    // 保留该入口供既有调用点（加载配置 / 失败回退）复用。
}

void SettingsDialog::syncAppliedTheme(const QString &theme)
{
    if (m_themeApplying)
        return;
    if (m_themeDefer)
        m_themeDefer->stop();
    ++m_themeSerial;
    m_themePendingActive = false;
    m_themePending.clear();
    syncThemeControls(theme);
    m_themeAppliedSetting = theme;
    m_themeAppliedMode = themeMode(theme);
    refreshDialogStyle();
}

void SettingsDialog::refreshDialogStyle()
{
    // 设置页构造时把 dialogQss() 编译进了局部表；主题切换后必须按新令牌重装，
    // 否则设置页（用户正在看的这一面）会停在旧主题。
    setStyleSheet(SettingsStyle::sheet());
    // 重装样式会把子控件重新抛光一遍，控件的最小尺寸回到 QSS 口径；这里立刻按
    // 当前档位再压一次固定尺寸，避免左栏导航行高在换肤后多出 2px。
    updateContentColumnWidth();
    if (m_refreshAppMenuStyle) {
        m_refreshAppMenuStyle();
    }
    refreshDockIcons();
    update();
}

void SettingsDialog::applyThemePreview()
{
    if (!m_themeCombo)
        return;

    const QString want = themeFromControls();
    // #110：预览卡选中态立刻跟上（等色分支也要切，否则「深色 ↔ 跟随系统」不换色
    // 时卡片会停在旧选中项）。
    for (QWidget *card : findChildren<QWidget *>(QStringLiteral("themeCard"))) {
        const bool on = card->property("themeKey").toString() == want;
        if (card->property("appleSelected").toBool() != on) {
            card->setProperty("appleSelected", on);
            card->update();
        }
    }
    ThemeProbe::begin("settings-select", want.toUtf8().constData());
    // 来源状态立即生效：跟随系统的监听条件与禁用态不依赖是否换肤。
    Theme::currentSetting() = want;
    updateThemeControlStates();

    if (themeMode(want) == m_themeAppliedMode) {
        // 等色：手选深色 ↔ 跟随系统(系统当前为深色) 等场景，运行态配色没变。
        // 只同步来源状态并作废在途请求，不重装全局调色板 / 全局样式。
        ++m_themeSerial;
        m_themePendingActive = false;
        m_themePending.clear();
        m_themeLast = want;
        m_themeAppliedSetting = want;
        // 等色也写盘：来源从「手选深色」变成「跟随系统」，配色虽未变，
        // 但配置必须保存，否则关窗后来源又跳回去。
        applyInstantValue(QStringLiteral("theme"), want);
        ThemeProbe::mark(ThemeProbe::currentSeq(), "settings-same-mode-done",
                         want.toUtf8().constData());
        return;
    }

    // 真正变色：点击回调只排队，重任务压到下一次事件循环执行（不在信号栈内
    // 同步重抛光）。2026-11-16：原来是等 PillToggle 旧胶囊动画 120ms+30ms，
    // 但主题字段早已改成下拉框、没有圆点动画，这段固定等待是纯延迟；
    // 快速连续选择仍由 m_themeSerial 保证只落最后一次。
    m_themePending = want;
    m_themePendingActive = true;
    ++m_themeSerial;
    ThemeProbe::mark(ThemeProbe::currentSeq(), "settings-defer-start",
                     want.toUtf8().constData());
    if (!m_themeDefer) {
        m_themeDefer = new QTimer(this);
        m_themeDefer->setSingleShot(true);
        connect(m_themeDefer, &QTimer::timeout, this, [this]() {
            ThemeProbe::mark(ThemeProbe::currentSeq(), "settings-defer-fire", "");
            applyPendingTheme(m_themeSerial);
        });
    }
    m_themeDefer->start(0);   // 仅排到下一事件循环，不再等旧开关动画 150ms
}

void SettingsDialog::applyPendingTheme(int serial)
{
    if (!m_themePendingActive || serial != m_themeSerial)
        return;   // 已被更新的点击或回滚取代，不能覆盖最终选择
    const QString want = m_themePending;
    m_themePendingActive = false;
    m_themePending.clear();
    if (!m_themeCombo)
        return;
    auto *host = qobject_cast<MainWindow *>(parentWidget());
    if (!host)
        return;

    m_themeApplying = true;
    QString error;
    const bool ok = host->applyLiveSetting(QStringLiteral("theme"), want, &error);
    if (ok) {
        m_themeAppliedSetting = want;
        m_themeAppliedMode = themeMode(want);
        m_themeLast = want;
        ThemeProbe::mark(ThemeProbe::currentSeq(), "dlg-style-start", "");
        refreshDialogStyle();
        ThemeProbe::mark(ThemeProbe::currentSeq(), "dlg-style-done", "");
        // 主题是即时项：切换成功即写盘，关闭窗口（含「不保存」）也保留。
        applyInstantValue(QStringLiteral("theme"), want);
        ThemeProbe::mark(ThemeProbe::currentSeq(), "settings-done",
                         want.toUtf8().constData());
    } else {
        // 运行态没变（失败发生在下发入口）；回退到运行态实际值，而不是
        // 用户最后一次点选值，避免「控件显示浅色、界面还是深色」。
        Theme::currentSetting() = m_themeAppliedSetting;
        syncThemeControls(m_themeAppliedSetting);
        updateThemeControlStates();
        QMessageBox::warning(this, tr("主题未应用"),
                             error.isEmpty() ? tr("本次主题切换失败，已恢复原设置。")
                                             : error);
    }
    m_themeApplying = false;
}

void SettingsDialog::flushPendingTheme()
{
    // 保存前把排队中的真实变色同步做完，避免「配置写浅色、运行态还没换」。
    if (m_themeDefer)
        m_themeDefer->stop();
    if (m_themePendingActive)
        applyPendingTheme(m_themeSerial);
}

// ===========================================================================
// 3. 图像处理
// ===========================================================================



// ===========================================================================
// 4. 格式关联：说明 + 两个系统按钮 + 四组格式勾选网格

// ===========================================================================
// 5. 键盘：勾选 | 热键 | 操作 表格（13 行）
// ===========================================================================


// ===========================================================================
// 6. 鼠标：两条设定 + 两列「按键 → 动作」
// ===========================================================================


// ===========================================================================
// 7. 书签

// ===========================================================================
// 8. 上下文菜单
// ===========================================================================

// 验收探针（--smoke settingsctx:<leaf>）：切到上下文菜单页并点击指定开关。
// 点击走 PillToggle::toggled → writeValues 真实写盘链路，等价鼠标点击。
// 导航/点击都延迟到事件循环稳定后（与 settingspage: 探针同节奏）。
void SettingsDialog::refreshTileUsage(bool clearFailed)
{
    if (!m_tileUsageLabel) {
        return;
    }
    const quint64 gen = ++m_tileStatsGeneration;   // 每次请求作废上一次迟到回投
    m_tileUsageLabel->setText(tr("统计中…"));
    m_tileUsageLabel->setToolTip(QString());
    // QFutureWatcher 的 finished 在 GUI 线程发出；窗口析构时 watcher 随 parent 销毁，
    // 后台任务继续跑完也不会回调已销毁的控件（避免 shutdown 期跨线程 invokeMethod 竞态）。
    auto *watcher = new QFutureWatcher<qint64>(this);
    connect(watcher, &QFutureWatcher<qint64>::finished, this,
            [this, watcher, gen, clearFailed]() {
        watcher->deleteLater();
        if (gen != m_tileStatsGeneration || !m_tileUsageLabel) {
            return;
        }
        const qint64 bytes = watcher->result();
        QString text;
        if (bytes >= (qint64(1) << 30)) {
            text = tr("%1 GiB").arg(double(bytes) / double(qint64(1) << 30), 0, 'f', 2);
        } else if (bytes >= (qint64(1) << 20)) {
            text = tr("%1 MB").arg(double(bytes) / double(qint64(1) << 20), 0, 'f', 1);
        } else if (bytes >= 1024) {
            text = tr("%1 KB").arg(double(bytes) / 1024.0, 0, 'f', 0);
        } else {
            text = tr("%1 B").arg(bytes);
        }
        if (clearFailed && bytes > 0) {
            text = tr("%1 · 部分文件未能清除").arg(text);
        }
        m_tileUsageLabel->setText(text);
        m_tileUsageLabel->setToolTip(tr("实际占用 %1 字节").arg(bytes));
    });
    watcher->setFuture(DecodeService::instance().submit(
        DecodeService::Lane::Background, []() { return TileStore::totalBytes(); }));
}

void SettingsDialog::probeTileStoreClear(const QString &out)
{
    QTimer::singleShot(400, this, [this, out]() {
        ensureAllPagesBuilt();
        auto *btn = findChild<QPushButton *>(QStringLiteral("tileStoreClear"));
        if (btn && btn->isEnabled()) {
            btn->click();   // 生产槽：Background 车道 wipeAll + queued 回填
        }
        QTimer::singleShot(2200, this, [this, out]() {
            QFile f(out);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                f.write((m_tileUsageLabel ? m_tileUsageLabel->text() : tr("<no-label>"))
                            .toUtf8());
            }
        });
    });
}

void SettingsDialog::probeTileStoreToggle(bool on)
{
    QTimer::singleShot(400, this, [this, on]() {
        ensureAllPagesBuilt();
        const auto toggles = findChildren<PillToggle *>();
        for (PillToggle *t : toggles) {
            // cfgKey 由 addSwitchRow 写入，是生产拨动链路绑定的同一份键。
            if (t->property("cfgKey").toString() == QLatin1String("imageproc/tile_store")) {
                if (t->isChecked() != on) {
                    t->setChecked(on);   // 触发 PillToggle::toggled → applyLiveCheck
                }
                return;
            }
        }
    });
}

void SettingsDialog::probeCtxToggle(const QString &leaf)
{
    QTimer::singleShot(400, this, [this, leaf]() {
        const auto navs = findChildren<QPushButton *>(QStringLiteral("navItem"));
        for (QPushButton *b : navs) {
            if (b->text().contains(tr("Windows 集成"))) {
                b->click();
                break;
            }
        }
        QTimer::singleShot(400, this, [this, leaf]() {
            const QString want = QStringLiteral("ctxmenu.") + leaf;
            const auto toggles = findChildren<PillToggle *>();
            for (PillToggle *t : toggles) {
                if (t->accessibleName() == want) {
                    t->click();
                    return;
                }
            }
        });
    });
}

// 本任务验收探针（--smoke appmenu:<id>[,<id>…]）：切到上下文菜单页后依次点击
// 应用内右键菜单可见性开关（appMenuId），驱动「父关子灰 /
// 组关整树灰 / 父开全量」等状态；--smoke appmenureset 点「恢复默认菜单」。
// 同样走真实 PillToggle::toggled / clicked → 写盘链路。
void SettingsDialog::probeAppMenuToggle(const QString &ids)
{
    QTimer::singleShot(400, this, [this, ids]() {
        selectPage(m_appMenuPageIndex);
        QTimer::singleShot(400, this, [this, ids]() {
            const QStringList list = ids.split(u',');
            for (const QString &raw : list) {
                const QString want = raw.trimmed();
                for (PillToggle *t : findChildren<PillToggle *>()) {
                    if (t->property("appMenuId").toString() == want) {
                        t->click();
                        break;
                    }
                }
            }
        });
    });
}

void SettingsDialog::probeAppMenuReset()
{
    QTimer::singleShot(400, this, [this]() {
        selectPage(m_appMenuPageIndex);
        QTimer::singleShot(400, this, [this]() {
            if (auto *btn = findChild<QPushButton *>(QStringLiteral("btnResetAppMenu"))) {
                btn->click();
            }
        });
    });
}

// probeAppMenuPageGrab（--smoke ctxsettings:<out>）：切到上下文菜单页后把
// 整页内容 grab 落盘（长图，不受滚动视口裁剪）。页面按本任务的
// btnResetAppMenu 标记定位，不依赖页序号。
void SettingsDialog::probeAppMenuPageGrab(const QString &out)
{
    QTimer::singleShot(400, this, [this, out]() {
        selectPage(m_appMenuPageIndex);
        QTimer::singleShot(400, this, [this, out]() {
            auto *scroll = qobject_cast<QScrollArea *>(m_appMenuOutline);
            if (scroll && scroll->widget()) {
                scroll->widget()->grab().save(out);
            }
            QCoreApplication::quit();
        });
    });
}


void SettingsDialog::refreshExtensionsPage()
{
    if (!m_extStatus || !m_extAction || !m_extProgress) {
        return;   // 页面还没建（懒构建）
    }
    const PanoExt::Status st = PanoExt::Manager::instance().status();
    QString stateText;
    const char *color = UiStyle::fluent::desc();
    QString actionText = tr("安装");
    bool actionEnabled = true;

    switch (st.state) {
    case PanoExt::State::Installing:
        // 还没收到第一段数据（percent=0）时说的是「连接中」，不是「安装中 0%」——
        // 后者看着像卡住了。
        stateText = st.percent > 0 ? tr("安装中 %1%").arg(st.percent)
                                   : tr("正在连接下载源");
        actionText = tr("取消");
        color = UiStyle::fluent::statusWarn();
        m_extProgress->setVisible(true);
        m_extProgress->setValue(st.percent);
        break;
    case PanoExt::State::Installed:
        stateText = st.compatible ? tr("已安装 %1").arg(st.version)
                                  : tr("已安装 %1（版本不兼容）").arg(st.version);
        actionText = tr("卸载");
        color = st.compatible ? UiStyle::fluent::statusOk() : UiStyle::fluent::statusWarn();
        m_extProgress->setVisible(false);
        break;
    case PanoExt::State::Failed:
        stateText = tr("安装失败");
        actionText = tr("重试");
        color = UiStyle::Danger;
        actionEnabled = true;
        m_extProgress->setVisible(false);
        break;
    case PanoExt::State::NotInstalled:
    default:
        stateText = tr("未安装");
        actionText = tr("安装");
        color = UiStyle::fluent::desc();
        m_extProgress->setVisible(false);
        break;
    }

    if (!m_extProgress->isVisible() && st.state == PanoExt::State::Installing)
        m_extProgress->setVisible(true);   // 兜底：安装中必须看得到进度

    m_extStatus->setText(QStringLiteral("\u25CF  ") + stateText);
    m_extStatus->setStyleSheet(
        QStringLiteral("color:%1;font-size:12px;font-weight:500;")
            .arg(QLatin1String(color)));
    m_extStatus->setToolTip(st.state == PanoExt::State::Failed ? st.error : stateText);
    m_extAction->setText(actionText);
    m_extAction->setEnabled(actionEnabled);
    m_extLastStatusText = stateText;

    m_extAction->setProperty("extensionUninstall", st.state == PanoExt::State::Installed);
    m_extAction->setProperty("extensionInstall", st.state == PanoExt::State::NotInstalled);
    m_extAction->style()->unpolish(m_extAction);
    m_extAction->style()->polish(m_extAction);
    if (st.state == PanoExt::State::Failed)
        m_extRow->setToolTip(st.error);
}

// 实况卡片刷新：与全景卡片同一套状态语义（只认文件事实），但文案与操作各自独立。
void SettingsDialog::refreshLiveExtensionRow()
{
    if (!m_liveExtStatus || !m_liveExtAction || !m_liveExtProgress) {
        return;   // 页面还没建（懒构建）
    }
    const LivePhotoExt::Status st = LivePhotoExt::Manager::instance().status();
    QString stateText;
    const char *color = UiStyle::fluent::desc();
    QString actionText = tr("安装");

    switch (st.state) {
    case LivePhotoExt::State::Installing:
        stateText = st.percent > 0 ? tr("安装中 %1%").arg(st.percent)
                                   : tr("正在连接下载源");
        actionText = tr("取消");
        color = UiStyle::fluent::statusWarn();
        m_liveExtProgress->setVisible(true);
        m_liveExtProgress->setValue(st.percent);
        break;
    case LivePhotoExt::State::Installed:
        stateText = st.compatible ? tr("已安装 %1").arg(st.version)
                                  : tr("已安装 %1（版本不兼容）").arg(st.version);
        actionText = tr("卸载");
        color = st.compatible ? UiStyle::fluent::statusOk() : UiStyle::fluent::statusWarn();
        m_liveExtProgress->setVisible(false);
        break;
    case LivePhotoExt::State::Failed:
        stateText = tr("安装失败");
        actionText = tr("重试");
        color = UiStyle::Danger;
        m_liveExtProgress->setVisible(false);
        break;
    case LivePhotoExt::State::NotInstalled:
    default:
        stateText = tr("未安装");
        actionText = tr("安装");
        color = UiStyle::fluent::desc();
        m_liveExtProgress->setVisible(false);
        break;
    }
    if (!m_liveExtProgress->isVisible() && st.state == LivePhotoExt::State::Installing)
        m_liveExtProgress->setVisible(true);

    m_liveExtStatus->setText(QStringLiteral("\u25CF  ") + stateText);
    m_liveExtStatus->setStyleSheet(
        QStringLiteral("color:%1;font-size:12px;font-weight:500;")
            .arg(QLatin1String(color)));
    m_liveExtStatus->setToolTip(st.state == LivePhotoExt::State::Failed ? st.error : stateText);
    m_liveExtAction->setText(actionText);
    m_liveExtAction->setEnabled(true);
    m_liveExtLastStatusText = stateText;

    m_liveExtAction->setProperty("extensionUninstall", st.state == LivePhotoExt::State::Installed);
    m_liveExtAction->setProperty("extensionInstall", st.state == LivePhotoExt::State::NotInstalled);
    m_liveExtAction->style()->unpolish(m_liveExtAction);
    m_liveExtAction->style()->polish(m_liveExtAction);
    if (st.state == LivePhotoExt::State::Failed)
        m_liveExtRow->setToolTip(st.error);
}

void SettingsDialog::onLiveExtensionsAction()
{
    auto &mgr = LivePhotoExt::Manager::instance();
    const LivePhotoExt::Status st = mgr.status();
    switch (st.state) {
    case LivePhotoExt::State::Installing:
        mgr.cancelInstall();
        return;
    case LivePhotoExt::State::Installed: {
        QString error;
        if (!mgr.uninstall(&error))
            showSettingsToast(error, false);
        else
            showSettingsToast(tr("已卸载实况照片扩展"), true);
        return;
    }
    case LivePhotoExt::State::Failed:
    case LivePhotoExt::State::NotInstalled:
    default:
        mgr.startInstall();
        refreshLiveExtensionRow();
        return;
    }
}

void SettingsDialog::onExtensionsAction()
{    auto &mgr = PanoExt::Manager::instance();
    const PanoExt::Status st = mgr.status();
    switch (st.state) {
    case PanoExt::State::Installing:
        mgr.cancelInstall();
        return;
    case PanoExt::State::Installed: {
        QString error;
        if (!mgr.uninstall(&error))
            showSettingsToast(error, false);
        else
            showSettingsToast(tr("已卸载 360° 全景查看器"), true);
        return;
    }
    case PanoExt::State::Failed:
    case PanoExt::State::NotInstalled:
    default:
        mgr.startInstall();
        refreshExtensionsPage();
        return;
    }
}

void SettingsDialog::focusExtensionsPage()
{
    // 扩展页下标在构造期登记：2026-11-22 起「关于」排在它后面，不能再用末页。
    const int idx = m_extPageIndex;
    if (idx < 0 || idx >= m_pages.size())
        return;
    selectPage(idx);
    // 两张卡片：全景在上、实况在下。谁没装就把视口与焦点落在谁那一行，
    // 否则用户从实况入口跳过来会停在不相干的全景卡片上。
    const bool panoMissing =
        PanoExt::Manager::instance().status().state == PanoExt::State::NotInstalled;
    const bool liveMissing =
        LivePhotoExt::Manager::instance().status().state == LivePhotoExt::State::NotInstalled;
    QWidget *focusRow = (panoMissing || !liveMissing) ? m_extRow : m_liveExtRow;
    QPushButton *focusAction = (panoMissing || !liveMissing) ? m_extAction : m_liveExtAction;
    if (!focusRow) {
        focusRow = m_extRow;
        focusAction = m_extAction;
    }
    if (focusRow) {
        focusRow->setFocusPolicy(Qt::StrongFocus);
        if (auto *scroll = qobject_cast<QScrollArea *>(m_pages.at(idx)->parentWidget()))
            scroll->ensureWidgetVisible(focusRow, 0, 24);
        focusRow->setFocus(Qt::OtherFocusReason);
    }
    if (focusAction)
        focusAction->setFocus(Qt::OtherFocusReason);
    if (panoMissing)
        showSettingsToast(tr("360° 全景查看器尚未安装：点右侧「安装」后即可用原图打开"), false);
    else if (liveMissing)
        showSettingsToast(tr("实况照片扩展尚未安装：点右侧「安装」后即可播放与逐帧选存"), false);
}

void SettingsDialog::probeVisitAllPages()
{
    // 延后构建的验收探针：按导航顺序逐页切一次，日志里每页一条
    // "visit<下标>,<毫秒>"（含构建 + 回填 + 布局），供外部脚本算首次打开耗时。
    QString shotDir = qEnvironmentVariable("SOLEVIEW_SETTINGS_PAGES_DIR");
    if (shotDir.isEmpty())
        shotDir = qEnvironmentVariable("QUIKVIEW_SETTINGS_PAGES_DIR");
    for (int i = 0; i < m_pages.size(); ++i) {
        QElapsedTimer t;
        t.start();
        selectPage(i);
        probeMark((QByteArrayLiteral("visit") + QByteArray::number(i)).constData(),
                  t.nsecsElapsed() / 1000);
        if (!shotDir.isEmpty()) {
            // 自渲染取证（QWidget::grab，不经屏幕合成）：每页一张整窗图。
            grab().save(shotDir + QStringLiteral("/page%1.png").arg(i));
        }
    }
}

void SettingsDialog::probeSearch(const QString &text)
{
    // 走真实链路：setText → textChanged → ensureAllPagesBuilt + filterNavigation。
    // 首次搜索是「一次性补建其余页 + 建索引」的最坏路径，这里记一段耗时供回归对比。
    if (m_search) {
        QElapsedTimer t;
        t.start();
        m_search->setText(text);
        probeMark("search-first", t.nsecsElapsed() / 1000);
    }
}

namespace {

// 在屏幕坐标处注入一个滚轮刻度：按窗口内命中测试找落点控件（与 Qt 自己的
// 滚轮派发一致），再走正常派发与冒泡。同时记录屏幕命中是否落在本窗口，
// 避免窗口被遮挡 / 部分移出屏幕时把「假空转」当成行为证据。
QString wheelAtInWindow(QWidget *window, QPoint globalPos, int angleY)
{
    QWidget *receiver = window->childAt(window->mapFromGlobal(globalPos));
    if (!receiver)
        receiver = window;
    // Qt 只对系统自发事件做父链冒泡，合成 QWheelEvent 不会自己往上走；这里按
    // 真实滚轮的最终承受者派发：落点若在滚动区里，事件最终由该区视口消费。
    for (QWidget *w = receiver; w && w != window; w = w->parentWidget()) {
        if (auto *sa = qobject_cast<QAbstractScrollArea *>(w)) {
            receiver = sa->viewport();
            break;
        }
    }
    const QWidget *screenHit = QApplication::widgetAt(globalPos);
    const bool onWindow = screenHit && (screenHit == window || window->isAncestorOf(screenHit));
    const QString name = receiver->objectName().isEmpty()
        ? QString::fromLatin1(receiver->metaObject()->className())
        : receiver->objectName();
    QWheelEvent ev(QPointF(receiver->mapFromGlobal(globalPos)), QPointF(globalPos), QPoint(),
                   QPoint(0, angleY), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(receiver, &ev);
    QApplication::processEvents();
    return QStringLiteral("receiver=%1 screenHit=%2")
        .arg(name, onWindow ? QStringLiteral("window") : QStringLiteral("other"));
}

}  // namespace

void SettingsDialog::probeWheelMargins(const QString &outDir)
{
    // 派单 2026-11-22 验收：拉宽设置窗口，在卡片内、左留白、右留白分别向上 /
    // 向下滚动；再验窄窗、长页面、滚动上下边界、大纲与常驻预览、下拉弹层。
    QTimer::singleShot(400, this, [this, outDir]() {
        const QRect avail = screen()->availableGeometry();
        const int wideW = qMin(1400, avail.width() - 120);
        const int wideH = qMin(820, avail.height() - 160);
        const QString dir = outDir.trimmed().isEmpty() ? QStringLiteral("Temp") : outDir.trimmed();
        QDir().mkpath(dir);

        QStringList log;
        auto note = [&log](const QString &line) { log << line; };

        resize(wideW, wideH);
        move(avail.x() + 8, avail.y() + 8);
        raise();
        activateWindow();
        QApplication::processEvents();
        note(QStringLiteral("screen=%1,%2 %3x%4 dialogAt=%5,%6")
                 .arg(avail.x()).arg(avail.y()).arg(avail.width()).arg(avail.height())
                 .arg(x()).arg(y()));

        // 找一页在当前高度下确实能滚的长页（画面信息 → 底栏与工具栏 → 键盘 →
        // 缓存与载入 → 通用 → 浏览；下标随 2026-12-10 拆页更新）。
        QScrollArea *page = nullptr;
        int pageIndex = -1;
        for (int idx : {4, 3, 7, 6, 0, 1}) {
            selectPage(idx);
            QApplication::processEvents();
            if (auto *sa = qobject_cast<QScrollArea *>(m_stack->currentWidget())) {
                if (sa->verticalScrollBar()->maximum() > 0) {
                    page = sa;
                    pageIndex = idx;
                    break;
                }
            }
        }
        QScrollBar *bar = page ? page->verticalScrollBar() : nullptr;
        const QRect colRect = currentColumnRect();
        const QRect paneRect = m_contentPane->rect();
        note(QStringLiteral("window=%1x%2 page=%3 %4")
                 .arg(width()).arg(height()).arg(pageIndex)
                 .arg(m_pageTitles.value(pageIndex)));
        note(QStringLiteral("pane=%1,%2 %3x%4 column=%5,%6 %7x%8 scrollValue=%9 max=%10")
                 .arg(paneRect.x()).arg(paneRect.y()).arg(paneRect.width()).arg(paneRect.height())
                 .arg(colRect.x()).arg(colRect.y()).arg(colRect.width()).arg(colRect.height())
                 .arg(bar ? bar->value() : -1).arg(bar ? bar->maximum() : -1));

        const QPoint cardPos = m_stack->mapTo(m_contentPane, m_stack->rect().center());
        const int leftX = qMax(2, colRect.left() / 2);
        const int rightX = qMin(paneRect.width() - 2,
                                (colRect.right() + 1 + paneRect.width()) / 2);

        auto sample = [&](const QString &label, const QPoint &panePos, int angleY) {
            if (!bar)
                return;
            const int before = bar->value();
            const QString hit = wheelAtInWindow(this, m_contentPane->mapToGlobal(panePos), angleY);
            const int after = bar->value();
            note(QStringLiteral("%1 pos=%2,%3 wheel=%4 before=%5 after=%6 %7 %8")
                     .arg(label).arg(panePos.x()).arg(panePos.y()).arg(angleY)
                     .arg(before).arg(after)
                     .arg(after > before ? QStringLiteral("down")
                                          : after < before ? QStringLiteral("up")
                                                           : QStringLiteral("none"))
                     .arg(hit));
        };
        auto setValue = [&](int v) {
            if (!bar)
                return;
            bar->setValue(v);
            QApplication::processEvents();
        };

        // 宽窗：卡片内 / 左留白 / 右留白，向下与向上各一格。
        if (bar) {
            const int mid = bar->maximum() / 2;
            setValue(mid);
            sample(QStringLiteral("wide-card-down"), cardPos, -120);
            setValue(bar->maximum() / 2);
            sample(QStringLiteral("wide-left-down"), QPoint(leftX, cardPos.y()), -120);
            setValue(bar->maximum() / 2);
            sample(QStringLiteral("wide-right-down"), QPoint(rightX, cardPos.y()), -120);
            grab().save(dir + QStringLiteral("/wheel-wide-after-down.png"));
            setValue(bar->maximum() / 2);
            sample(QStringLiteral("wide-left-up"), QPoint(leftX, cardPos.y()), 120);
            setValue(bar->maximum() / 2);
            sample(QStringLiteral("wide-right-up"), QPoint(rightX, cardPos.y()), 120);
            // 上下边界：顶部继续向上、底部继续向下都不应越过。
            setValue(0);
            sample(QStringLiteral("wide-left-top-up"), QPoint(leftX, cardPos.y()), 120);
            setValue(bar->maximum());
            sample(QStringLiteral("wide-right-bottom-down"), QPoint(rightX, cardPos.y()), -120);
            setValue(0);
        }

        // 窄窗（最小尺寸 900×660）：留白收窄后同样应能滚动当前页。
        resize(900, 660);
        QApplication::processEvents();
        if (bar) {
            const QRect narrowCol = currentColumnRect();
            const int nLeft = qMax(2, narrowCol.left() / 2);
            const int nRight = qMin(m_contentPane->width() - 2,
                                    (narrowCol.right() + 1 + m_contentPane->width()) / 2);
            note(QStringLiteral("narrow column=%1,%2 %3x%4 leftX=%5 rightX=%6")
                     .arg(narrowCol.x()).arg(narrowCol.y()).arg(narrowCol.width())
                     .arg(narrowCol.height()).arg(nLeft).arg(nRight));
            setValue(bar->maximum() / 2);
            sample(QStringLiteral("narrow-left-down"), QPoint(nLeft, cardPos.y()), -120);
            setValue(bar->maximum() / 2);
            sample(QStringLiteral("narrow-right-down"), QPoint(nRight, cardPos.y()), -120);
            grab().save(dir + QStringLiteral("/wheel-narrow.png"));
        }

        // 查看器右键菜单页：正文列外留白跟随大纲，常驻预览保留自己的滚动。
        if (m_appMenuPageIndex >= 0) {
            resize(wideW, wideH);
            selectPage(m_appMenuPageIndex);
            QApplication::processEvents();
            auto *outline = qobject_cast<QScrollArea *>(m_appMenuOutline);
            auto *preview = m_appMenuPage ? m_appMenuPage->findChild<QScrollArea *>(
                                                QStringLiteral("appMenuPreviewScroll"))
                                          : nullptr;
            const QRect menuCol = currentColumnRect();
            const int menuY = m_stack->mapTo(m_contentPane, QPoint(0, m_stack->height() / 2)).y();
            const QPoint blank(qMax(2, menuCol.left() / 2), menuY);
            if (outline) {
                const int before = outline->verticalScrollBar()->value();
                const QString hit = wheelAtInWindow(this, m_contentPane->mapToGlobal(blank), -120);
                const int after = outline->verticalScrollBar()->value();
                note(QStringLiteral("appmenu-left-down outline before=%1 after=%2 %3 previewValue=%4 %5")
                         .arg(before).arg(after)
                         .arg(after > before ? QStringLiteral("down") : QStringLiteral("none"))
                         .arg(preview ? preview->verticalScrollBar()->value() : -1)
                         .arg(hit));
            }
            if (preview) {
                // 指针压在常驻预览列自己身上：应滚预览，不动大纲。
                const QPoint previewPos =
                    preview->mapTo(m_contentPane, preview->rect().center());
                const int outlineBefore = outline ? outline->verticalScrollBar()->value() : -1;
                const int before = preview->verticalScrollBar()->value();
                const QString hit = wheelAtInWindow(this, m_contentPane->mapToGlobal(previewPos), -120);
                const int after = preview->verticalScrollBar()->value();
                note(QStringLiteral("appmenu-preview-down preview before=%1 after=%2 max=%3 outline=%4->%5 %6")
                         .arg(before).arg(after)
                         .arg(preview->verticalScrollBar()->maximum())
                         .arg(outlineBefore)
                         .arg(outline ? outline->verticalScrollBar()->value() : -1)
                         .arg(hit));
            }
            grab().save(dir + QStringLiteral("/wheel-appmenu.png"));
        }

        // 下拉弹层打开时由弹层自己处理滚轮，正文页不应跟着动。
        if (pageIndex >= 0) {
            selectPage(pageIndex);
            QApplication::processEvents();
            QComboBox *combo = nullptr;
            const auto combos = m_pages.at(pageIndex)->findChildren<QComboBox *>();
            for (QComboBox *cb : combos) {
                if (cb->isVisible() && cb->count() > 1 && cb->isEnabled()) {
                    combo = cb;
                    break;
                }
            }
            if (combo && bar) {
                const int pageBefore = bar->value();
                combo->showPopup();
                QApplication::processEvents();
                QWidget *popup = combo->view() ? combo->view()->window() : nullptr;
                const int popupBefore = combo->view() ? combo->view()->verticalScrollBar()->value() : -1;
                if (popup) {
                    const QString hit =
                        wheelAtInWindow(popup, popup->mapToGlobal(popup->rect().center()), -120);
                    note(QStringLiteral("dropdown wheel popupScroll=%1->%2 page=%3->%4 %5")
                             .arg(popupBefore)
                             .arg(combo->view()->verticalScrollBar()->value())
                             .arg(pageBefore).arg(bar->value())
                             .arg(hit));
                }
                combo->hidePopup();
                QApplication::processEvents();
            }
        }

        QFile report(dir + QStringLiteral("/wheel-margins.txt"));
        if (report.open(QIODevice::WriteOnly | QIODevice::Text))
            report.write(log.join(u'\n').toUtf8());
        QTimer::singleShot(80, qApp, &QCoreApplication::quit);
    });
}

QString SettingsDialog::settingsIniPath() const
{
    return QFileInfo(Config::instance().settings().fileName()).absoluteFilePath();
}

void SettingsDialog::showSettingsToast(const QString &text, bool ok)
{
    if (!m_toast)
        return;
    m_toast->showMessage(text, ok ? Chrome::Toast::Tone::Success
                                  : Chrome::Toast::Tone::Warning);
}

bool SettingsDialog::isValidSettingsFile(const QString &path, QString *error) const
{
    const auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return fail(QStringLiteral("无法读取文件"));
    }
    const QString text = QString::fromUtf8(f.readAll());
    f.close();

    // ① QSettings 能解析（手改坏的 ini 会在 status 上暴露）：空文件也拒绝。
    {
        QSettings probe(path, QSettings::IniFormat);
        if (probe.status() != QSettings::NoError)
            return fail(QStringLiteral("QSettings 解析失败"));
        if (probe.allKeys().isEmpty())
            return fail(QStringLiteral("没有可读键"));
    }

    // ② 必须含 [config] 段（SoleView 的业务键全在这一段下）。
    bool hasConfigSection = false;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        if (line.trimmed().compare(QStringLiteral("[config]"), Qt::CaseInsensitive) == 0) {
            hasConfigSection = true;
            break;
        }
    }
    if (!hasConfigSection)
        return fail(QStringLiteral("缺少 [config] 段"));

    // ③ 至少 5 个本项目已知键：防止把别的软件的 ini 当设置吃进来。
    //    只做「键名出现过」的粗判——这里的目的不是逐键校值，而是来源识别。
    static const char *const kKnownKeys[] = {
        "two_page_cover", "arrow_keys_scroll", "image_editor", "photo_folder_1",
        "photo_folder_2", "click_side_pageturn", "canvas_bg", "interpolation",
        "edge_action", "default_zoom", "show_side_arrow", "fit_window_to_image",
        "disable_screensaver", "pageturn_wav", "raw_thumbnail", "language",
        "theme", "cache_size_mb", "blur_material", "slideshow_interval_ms",
    };
    int hits = 0;
    for (const char *key : kKnownKeys) {
        if (text.contains(QString::fromLatin1(key)))
            ++hits;
    }
    if (hits < 5)
        return fail(QStringLiteral("已知键不足 5 个（命中 %1）").arg(hits));
    return true;
}

bool SettingsDialog::exportSettingsTo(const QString &path, QString *error)
{
    // 导出前先把内存里的即时项落盘，导出的才是「界面上看到的当前配置」。
    Config::instance().settings().sync();
    const QString src = settingsIniPath();
    QFile in(src);
    if (!in.open(QIODevice::ReadOnly))
        return false;
    const QByteArray data = in.readAll();
    in.close();

    // QSaveFile：先写临时文件再原子替换，导出到已存在的旧文件也不会写一半。
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error)
            *error = out.errorString();
        return false;
    }
    if (out.write(data) != data.size() || !out.commit()) {
        if (error)
            *error = out.errorString();
        return false;
    }
    return true;
}

bool SettingsDialog::applyImportedSettings(const QString &path, QString *error)
{
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error)
            *error = in.errorString();
        return false;
    }
    const QByteArray data = in.readAll();
    in.close();

    const QString dest = settingsIniPath();
    // 备份：导入前的原配置整份留存，导入失败/回滚都有据可查。
    if (QFileInfo::exists(dest)) {
        const QString bak = dest + QStringLiteral(".bak-")
                            + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMddHHmm"));
        QFile::remove(bak);
        if (!QFile::copy(dest, bak)) {
            if (error)
                *error = QStringLiteral("备份原配置失败");
            return false;
        }
    }
    // 覆盖写入同样走 QSaveFile：失败时原文件仍在，不会出现半个 ini。
    QSaveFile out(dest);
    if (!out.open(QIODevice::WriteOnly)) {
        if (error)
            *error = out.errorString();
        return false;
    }
    if (out.write(data) != data.size() || !out.commit()) {
        if (error)
            *error = out.errorString();
        return false;
    }
    // 让运行中的 Config 立刻改为读新文件：不重启也能回读正确；
    // 真正「生效」仍需重启（本单明确不做立即生效）。
    Config::instance().reopenSettings();
    return true;
}

void SettingsDialog::exportSettingsPath(const QString &path)
{
    QString err;
    if (!exportSettingsTo(path, &err)) {
        showSettingsToast(setioTr("导出失败"), false);
        return;
    }
    showSettingsToast(setioTr("设置已导出"), true);
}

bool SettingsDialog::importSettingsPath(const QString &path)
{
    if (m_folderDebounce)
        m_folderDebounce->stop();
    // 先把队列里的即时项写完，再动文件：否则导入后旧内存值会被后续 sync 带回去。
    flushPendingTheme();
    QString err;
    if (!flushPendingWrites(&err)) {
        showSettingsToast(setioTr("导入失败，原配置未改动"), false);
        return false;
    }
    if (!isValidSettingsFile(path, &err)) {
        showSettingsToast(setioTr("不是有效的 SoleView 设置文件"), false);
        return false;
    }
    if (!applyImportedSettings(path, &err)) {
        showSettingsToast(setioTr("导入失败，原配置未改动"), false);
        return false;
    }
    // 界面回填成导入后的值，并把待保存基线重置——避免关闭设置时把旧值又写回去。
    loadFromConfig();
    loadDockEditor();
    captureImgProcBaseline();
    capturePendingBaseline(0);
    updatePendingNote();
    showSettingsToast(setioTr("导入成功，重启 SoleView 后生效"), true);
    return true;
}

void SettingsDialog::onExportSettings()
{
    const QString defName = QStringLiteral("soleview-settings-%1.ini")
                                .arg(QDate::currentDate().toString(QStringLiteral("yyyyMMdd")));
    const QString defDir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString path = QFileDialog::getSaveFileName(
        this, setioTr("导出设置"), defDir.isEmpty() ? defName : defDir + QLatin1Char('/') + defName,
        setioTr("SoleView 设置 (*.ini)"));
    if (path.isEmpty())
        return;
    if (!path.endsWith(QStringLiteral(".ini"), Qt::CaseInsensitive))
        path += QStringLiteral(".ini");
    exportSettingsPath(path);
}

void SettingsDialog::onImportSettings()
{
    QString path = QFileDialog::getOpenFileName(
        this, setioTr("导入设置"), QFileInfo(settingsIniPath()).absolutePath(),
        setioTr("SoleView 设置 (*.ini);;所有文件 (*)"));
    if (path.isEmpty())
        return;
    importSettingsPath(path);
}

void SettingsDialog::probeSettingsIO(const QString &steps)
{
    QFile log(QStringLiteral("Temp/setio-probe.txt"));
    if (!log.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream ts(&log);
    const QStringList parts = steps.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    for (const QString &rawPart : parts) {
        const QString step = rawPart.trimmed();
        QString result;
        if (step == QLatin1String("page")) {
            // 按文案定位「通用」页签再点击：页面索引会随新增页漂移，写死数字不可靠。
            // 九页重组后「设置备份」在「通用」页末尾。
            for (QAbstractButton *b : m_tabs) {
                if (b && b->text().contains(setioTr("通用"))) {
                    b->click();
                    break;
                }
            }
            result = QStringLiteral("ok=1 ini=%1 portable=%2")
                         .arg(settingsIniPath())
                         .arg(Config::instance().isPortable() ? 1 : 0);
        } else if (step == QLatin1String("bottom")) {
            // 滚到当前页底部：通用页末尾才是「设置备份」，不滚下去截图看不全两个按钮。
            // 当前页本身就是一个 QScrollArea（页内容挂在它的 widget() 上）。
            if (m_stack) {
                if (auto *sa = qobject_cast<QScrollArea *>(m_stack->currentWidget()))
                    sa->verticalScrollBar()->setValue(sa->verticalScrollBar()->maximum());
            }
            result = QStringLiteral("ok=1");
        } else if (step.startsWith(QLatin1String("export|"))) {
            const QString path = step.mid(7);
            QString err;
            const bool ok = exportSettingsTo(path, &err);
            showSettingsToast(ok ? setioTr("设置已导出") : setioTr("导出失败"), ok);
            result = QStringLiteral("ok=%1 path=%2 err=%3").arg(ok ? 1 : 0).arg(path, err);
        } else if (step.startsWith(QLatin1String("import|"))) {
            const QString path = step.mid(7);
            const bool ok = importSettingsPath(path);
            result = QStringLiteral("ok=%1 path=%2").arg(ok ? 1 : 0).arg(path);
        } else if (step.startsWith(QLatin1String("grab|"))) {
            const bool ok = grab().save(step.mid(5));
            result = QStringLiteral("ok=%1 out=%2").arg(ok ? 1 : 0).arg(step.mid(5));
        } else {
            result = QStringLiteral("ok=0 err=未知步骤");
        }
        ts << "step=" << step << ' ' << result << '\n';
        ts.flush();
    }
}

// ===========================================================================
// 10. 语言

// ===========================================================================
// 配置读写
// ===========================================================================

void SettingsDialog::loadFromConfig()
{
    loadBindingsFromConfig(0, 0, 0, 0);
    loadPageWidgets(nullptr);
    // 批次03：记住进入设置时的四项状态，取消 / Esc / ✕ 时回到这里。
    captureBrowseLiveBaseline();
    // 批次04：图像处理页四项同一口径（含浏览页 #23 大图对齐）。
    captureImageProcLiveBaseline();
}

void SettingsDialog::loadBindingsFromConfig(int chkFrom, int comboFrom, int keyFrom,
                                            int mouseFrom)
{
    m_loading = true;
    for (int i = qMax(0, chkFrom); i < m_chkBinds.size(); ++i) {
        const ChkBind &b = m_chkBinds.at(i);
        const bool v = bGet(b.key, b.def);
        b.cb->setChecked(b.inverted ? !v : v);
    }
    for (int i = qMax(0, comboFrom); i < m_comboBinds.size(); ++i) {
        const ComboBind &b = m_comboBinds.at(i);
        const int idx = b.combo->findData(sGet(b.key, b.def));
        b.combo->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    // 翻页批次 2（2026-11-20）：「询问」已实现并启用，旧配置 edge_action="ask"
    // 直接按原值显示与生效，不再折算为「停止」（批次 1 的临时折算已移除）。
    for (int i = qMax(0, keyFrom); i < m_keyRows.size(); ++i) {
        const KeyRow &r = m_keyRows.at(i);
        // 出厂无单键的动作（幻灯片）默认不启用，避免「勾着但热键为空」；
        // 已有配置仍以用户落盘值为准（P2 / D4）。
        // 批次13：口径与 MainWindow::applyShortcutConfig 对齐——运行态对
        // config/keyboard/<CMD>_enabled 缺省取 true，所以「已保存过键位」的行
        // 缺省也必须是勾选态，否则会出现「设置页显示未勾、按键却生效」的反向假开关。
        const bool enabledByDefault = !r.defHotkey.isEmpty()
                                      || (!r.cmd.isEmpty() && Config::instance().commandKeysSaved(r.cmd));
        // 命令 ID 化（H1-7）：启用与键位都从命令键读（config/keyboard/<CMD>_*）。
        // 命令键从未保存过时退回行内出厂值，与迁移前的「出厂行」显示一致。
        const Config &cfg = Config::instance();
        r.cb->setChecked(r.cmd.isEmpty()
                             ? bGet(QStringLiteral("keyboard/%1_enabled").arg(r.action)
                                        .toLatin1().constData(),
                                    enabledByDefault)
                             : cfg.commandEnabled(r.cmd, enabledByDefault));
        QString key = r.defHotkey;
        if (!r.cmd.isEmpty() && cfg.commandKeysSaved(r.cmd)) {
            // 键盘页只编辑「主键」；第 2..N 个键在 ini 里保留、保存时原样带回。
            key = cfg.commandKeys(r.cmd).value(0);
        } else if (r.cmd.isEmpty()) {
            key = sGet(QStringLiteral("keyboard/%1_key").arg(r.action).toLatin1().constData(),
                       r.defHotkey);
        }
        r.edit->setKeySequence(QKeySequence::fromString(key, QKeySequence::PortableText));
        // 批次13：回填后按落盘值重算「启用」可用性（空键行灰显并说明原因）。
        refreshKeyRowAvail(i);
        // 「操作」列只读：不再回读 keyboard/<action>_action（历史上被改绑过的配置
        // 会在下次保存时按固定动作覆写回去）。
    }
    for (int i = qMax(0, mouseFrom); i < m_mouseRows.size(); ++i) {
        const MouseRow &r = m_mouseRows.at(i);
        const QString stored = sGet(r.key.toLatin1().constData(), r.def);
        int idx = r.combo->findData(stored);
        // 旧配置里的不可执行档位（灰显项）按运行态安全值「无操作」显示：
        // 右键 / X / Y 的 pan 在 Config 读取时折算回内置行为；滚轮与中键的
        // 旧共用开关语义已由 Config 构造迁移按有效行为折算到独立映射键。
        // 配置原值不回写。
        if (idx >= 0) {
            if (auto *model = qobject_cast<QStandardItemModel *>(r.combo->model())) {
                if (auto *item = model->item(idx); item && !item->isEnabled())
                    idx = r.combo->findData(QStringLiteral("none"));
            }
        }
        r.combo->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    m_loading = false;
}

void SettingsDialog::loadPageWidgets(QWidget *page)
{
    // 页专属控件不进绑定表；page 非空时只回填这一页拥有的那几个。
    const auto owns = [page](QWidget *w) {
        return w && (!page || page == w || page->isAncestorOf(w));
    };
    m_loading = true;
    if (owns(m_cacheSize))
        m_cacheSize->setValue(iGet("imageproc/cache_size_mb", 300));
    if (owns(m_maxBookmarks)) {
        const int idx = m_maxBookmarks->findData(iGet("bookmark/max_bookmarks", 50));
        m_maxBookmarks->setCurrentIndex(idx >= 0 ? idx : 3);
    }
    if (owns(m_photoFolder1))
        m_photoFolder1->setText(sGet("etc/photo_folder_1"));
    if (owns(m_photoFolder2))
        m_photoFolder2->setText(sGet("etc/photo_folder_2"));
    if (owns(m_editorPath))
        m_editorPath->setText(sGet("etc/image_editor"));
    if (owns(m_language)) {
        const int idx = m_language->findData(sGet("language", QStringLiteral("system")));
        m_language->setCurrentIndex(idx >= 0 ? idx : 0);
        // 批次23：回填后把「当前档位 / 生效语言」写进行内状态行，避免只看勾选态。
        refreshLanguageStatus();
    }
    // 外观页两件套不进绑定表，单独回读（历史 theme 三值 → 跟随 + 浅色两开关）。
    if (owns(m_themeCombo))
        syncThemeControls(sGet("theme", QStringLiteral("dark")));
    if (owns(m_blurMaterial))
        m_blurMaterial->setChecked(bGet("ui/blur_material", false));
    if (owns(m_gifColorBtn))
        syncGifColorRow();   // 色样与可点态按回填后的档位/颜色刷新
    // 批次18：回填后立刻把「图片文件夹 1」当前可用性写进行内状态行，
    // 免得刚打开设置页时还停在上一次的旧描述。
    if (m_photoFolder1)
        updatePhotoFolderStatus(m_photoFolder1->text(), true);
    m_loading = false;
}

// GIF 自定义色样（翻页批次 2）：色样恒取 Config 现值；仅「自定义颜色」档
// 可点，其余档灰显并说明原因，不做假按钮。#110 起视觉是 22px 圆形色板。
void SettingsDialog::syncGifColorRow()
{
    if (!m_gifBgCombo)
        return;
    const QColor c = Config::instance().gifCustomColor();
    const bool custom = m_gifBgCombo->currentData().toString() == QLatin1String("4");
    if (m_gifColorBtn) {
        m_gifColorBtn->setStyleSheet(QStringLiteral(
            "QPushButton{background:%1;border:1px solid rgba(128,128,128,0.65);"
            "border-radius:6px;}")
            .arg(c.name()));
        m_gifColorBtn->setEnabled(custom);
        m_gifColorBtn->setToolTip(custom
            ? tr("点击选择 GIF 透明区域的铺底颜色")
            : tr("先在上方「GIF 透明背景」选择「自定义颜色」"));
    }
    auto *host = findChild<QWidget *>(QStringLiteral("gifSwatchHost"));
    if (!host)
        return;
    // #110：原型 .ap-row.disabled —— 非「自定义颜色」档整行灰显（标题 / 说明 /
    // 色板一起退到禁用色），切回自定义颜色后恢复可点。
    QWidget *colorRow = host->parentWidget();
    while (colorRow && colorRow->objectName() != QLatin1String("settingRow"))
        colorRow = colorRow->parentWidget();
    if (colorRow)
        colorRow->setEnabled(custom);
    host->setEnabled(custom);
    host->setToolTip(custom ? tr("点击色板选择 GIF 透明区域的铺底颜色")
                            : tr("先在上方「GIF 透明背景」选择「自定义颜色」"));
    for (QPushButton *sw : host->findChildren<QPushButton *>()) {
        const QString hex = sw->property("colorHex").toString();
        if (hex.isEmpty())
            continue;
        const bool active = hex.compare(c.name(), Qt::CaseInsensitive) == 0;
        sw->setStyleSheet(QStringLiteral(
            "QPushButton{background:%1;border:2px solid %2;border-radius:11px;"
            "padding:0;min-width:18px;max-width:18px;min-height:18px;max-height:18px;}"
            "QPushButton:hover{border-color:%3;}")
            .arg(hex,
                 active ? QString::fromLatin1(UiStyle::apple::accent())
                        : QStringLiteral("transparent"),
                 QString::fromLatin1(UiStyle::apple::lineStrong())));
    }
}

// ---------------------------------------------------------------------------
// 即时写盘（普通项默认路径）+ 待保存项（热键 / 语言）
// ---------------------------------------------------------------------------

void SettingsDialog::refreshSettingsInstanceIfError()
{
    QSettings &s = Config::instance().settings();
    if (s.status() == QSettings::NoError)
        return;
    // QSettings::status() 会被首个错误粘住：重建实例并重放当前内存键，
    // 让「留在设置页稍后重试」拿到干净状态；同时不丢主窗口刚写入的键。
    QHash<QString, QVariant> snapshot;
    for (const QString &k : s.allKeys())
        snapshot.insert(k, s.value(k));
    Config::instance().reopenSettings();
    QSettings &retry = Config::instance().settings();
    for (auto it = snapshot.cbegin(); it != snapshot.cend(); ++it)
        retry.setValue(it.key(), it.value());
}

bool SettingsDialog::writeValues(const QList<QPair<QString, QVariant>> &values, bool retryable,
                                 QString *error)
{
    refreshSettingsInstanceIfError();
    QSettings &s = Config::instance().settings();

    // 记录旧值：草稿写失败时要按旧值回滚内存，不能把用户放弃的键留在
    // QSettings 里（否则「不保存」路径的 sync 会把草稿刷到磁盘）。
    QHash<QString, QVariant> previous;
    QSet<QString> previousPresent;
    for (const auto &kv : values) {
        const QString full = QStringLiteral("config/") + kv.first;
        if (s.contains(full))
            previousPresent.insert(full);
        previous.insert(full, s.value(full));
        // 无效值代表重置该键，删除也必须覆盖上一次未成功的写入。
        if (kv.second.isValid())
            s.setValue(full, kv.second);
        else
            s.remove(full);
        if (retryable)
            m_pendingWrites.insert(kv.first, kv.second);
    }
    s.sync();
    if (s.status() == QSettings::NoError) {
        if (retryable) {
            for (const auto &kv : values)
                m_pendingWrites.remove(kv.first);
        }
        return true;
    }

    if (!retryable) {
        for (const auto &kv : values) {
            const QString full = QStringLiteral("config/") + kv.first;
            if (previousPresent.contains(full))
                s.setValue(full, previous.value(full));
            else
                s.remove(full);
        }
    }
    if (error)
        *error = tr("配置文件写入失败（%1）")
                     .arg(QString::number(static_cast<int>(s.status())));
    return false;
}

bool SettingsDialog::commitValues(const QList<QPair<QString, QVariant>> &values, QString *error)
{
    // 热键改绑 / 语言草稿：失败即回滚内存，草稿只存在于界面上。
    return writeValues(values, false, error);
}

bool SettingsDialog::flushPendingWrites(QString *error)
{
    if (m_pendingWrites.isEmpty()) {
        if (!m_forceSync)
            return true;
        refreshSettingsInstanceIfError();
        QSettings &s = Config::instance().settings();
        s.sync();
        if (s.status() != QSettings::NoError) {
            if (error)
                *error = tr("配置文件写入失败（%1）")
                             .arg(QString::number(static_cast<int>(s.status())));
            return false;
        }
        m_forceSync = false;
        return true;
    }
    QList<QPair<QString, QVariant>> values;
    for (auto it = m_pendingWrites.cbegin(); it != m_pendingWrites.cend(); ++it)
        values.append({ it.key(), it.value() });
    if (!writeValues(values, true, error))
        return false;
    m_forceSync = false;
    return true;
}

void SettingsDialog::warnSaveFailure(const QString &error)
{
    QMessageBox::warning(this, tr("设置"),
                         tr("保存失败：%1。\n"
                            "改动仍保留在界面上，可稍后重试。")
                             .arg(error));
}

bool SettingsDialog::applyInstantValue(const QString &key, const QVariant &value)
{
    if (m_loading)
        return true;
    // 运行态由设置页在可下发项上即时调用 MainWindow::applyLiveSetting；
    // 本函数只保证「不点保存也落盘」，并与关闭提交共用同一个写盘入口。
    return writeValues({{ key, value }}, true, nullptr);
}

void SettingsDialog::writeBridgeKeys()
{
    // —— 兼容桥：运行逻辑沿用的旧 key 由新设置项推导 ——
    // 三档必须一一对应；Config::interpolation() 会把 fast→bilinear、
    // smooth→bicubic 翻译成画布认识的模式，lanczos 原样透传。
    // 只有推导值与现有配置不同才写，未变更键不重写。
    QSettings &s = Config::instance().settings();
    const auto writeIfChanged = [&s](const QString &key, const QVariant &want) {
        if (!s.value(QStringLiteral("config/") + key).isValid()
            || s.value(QStringLiteral("config/") + key) != want)
            return QPair<QString, QVariant>(key, want);
        return QPair<QString, QVariant>();
    };

    // 缺键（首次安装 / 全局恢复默认后）必须与设置页下拉的默认档一致：
    // addComboRow("imageproc/interpolate", 默认 "1" = bicubic)。此前这里兜底
    // 写 "0"（fast），重置后界面显示「平滑」、实际生效「最快」，插值被悄悄降档。
    const QString interp = sGet("imageproc/interpolate", QStringLiteral("1"));
    const QPair<QString, QVariant> interpPair = writeIfChanged(
        QStringLiteral("interpolation"),
        interp == QStringLiteral("0") ? QStringLiteral("fast")
            : interp == QStringLiteral("1") ? QStringLiteral("smooth")
                                           : QStringLiteral("lanczos"));
    // 兼容桥（翻页批次 2 更新）：旧开关键仅供降级回退旧版本时读取，运行态
    // 已改读四个独立映射键。wheel_zoom 按「两方向都在缩放位」推导，
    // middle_pan 按「中键拖动=pan」推导，与旧版语义一致。
    const QPair<QString, QVariant> wheelPair = writeIfChanged(
        QStringLiteral("wheel_zoom"),
        sGet("mouse/wheel_up", QStringLiteral("zoom_in")) == QStringLiteral("zoom_in")
            && sGet("mouse/wheel_down", QStringLiteral("zoom_out")) == QStringLiteral("zoom_out"));
    const QPair<QString, QVariant> middlePair = writeIfChanged(
        QStringLiteral("middle_pan"),
        sGet("mouse/btn_middle_drag", QStringLiteral("pan")) == QStringLiteral("pan"));

    QList<QPair<QString, QVariant>> changes;
    for (const QPair<QString, QVariant> &p : { interpPair, wheelPair, middlePair }) {
        if (!p.first.isEmpty())
            changes.append(p);
    }
    if (!changes.isEmpty())
        writeValues(changes, true, nullptr);   // 兼容桥随即时项一起重试，不丢推导值
}

void SettingsDialog::connectInstantSignals(int chkFrom, int comboFrom, int keyFrom,
                                           int mouseFrom)
{
    const auto isLive = [this](QCheckBox *cb) {
        for (const LiveCheck &item : m_liveChecks) {
            if (item.cb == cb)
                return true;
        }
        return false;
    };
    for (int i = qMax(0, chkFrom); i < m_chkBinds.size(); ++i) {
        const ChkBind &b = m_chkBinds.at(i);
        if (isLive(b.cb))
            continue;   // 即时预览项由 applyLiveCheck 统一下发 + 写盘
        connect(b.cb, &QCheckBox::toggled, this, [this, b](bool on) {
            applyInstantValue(QString::fromLatin1(b.key),
                              b.inverted ? !on : on);
            updatePendingNote();
        });
    }
    for (int i = qMax(0, comboFrom); i < m_comboBinds.size(); ++i) {
        const ComboBind &b = m_comboBinds.at(i);
        // 即时预览下拉由 applyLiveCombo 统一下发 + 写盘（失败会退回上次成功值），
        // 这里不能再挂一条「直接写盘」的信号，否则失败时配置已落盘、运行态却没变。
        bool isLive = false;
        for (const LiveCombo &item : m_liveCombos) {
            if (item.combo == b.combo) {
                isLive = true;
                break;
            }
        }
        if (isLive)
            continue;
        connect(b.combo, &QComboBox::currentIndexChanged, this, [this, b]() {
            applyInstantValue(QString::fromLatin1(b.key),
                              b.combo->currentData().toString());
            writeBridgeKeys();
        });
    }
    for (int i = qMax(0, mouseFrom); i < m_mouseRows.size(); ++i) {
        const MouseRow &r = m_mouseRows.at(i);
        auto *combo = r.combo;
        const QString key = r.key;
        connect(combo, &QComboBox::currentIndexChanged, this, [this, key, combo]() {
            applyInstantValue(key, combo->currentData().toString());
            writeBridgeKeys();
        });
    }
    // 热键改绑 / 语言只更新待保存计数，不写盘；「启用」是即时项：
    // 先写配置，再在切换点让 MainWindow 重装热键表（不能等对话框关闭）。
    for (int i = qMax(0, keyFrom); i < m_keyRows.size(); ++i) {
        const KeyRow &r = m_keyRows.at(i);
        const QString action = r.action;
        const QString cmd = r.cmd;
        // 启用列只有裸勾选框（文字在左侧「操作」列），报错文案必须用动作显示名，
        // 否则弹窗会是「「」未能即时生效」，用户看不出是哪一项。
        const QString label = r.label;
        QCheckBox *cb = r.cb;
        connect(cb, &QCheckBox::toggled, this, [this, action, cmd, label, cb](bool on) {
            if (m_loading)
                return;
            // 命令 ID 化（H1-7）：真源是 keyboard/<CMD>_enabled；旧槽位键写同一值
            // 供降级回退（旧版本只认旧键）。
            const QString key = cmd.isEmpty()
                                    ? QStringLiteral("keyboard/%1_enabled").arg(action)
                                    : QStringLiteral("keyboard/%1_enabled").arg(cmd);
            applyInstantValue(key, on);
            if (!cmd.isEmpty() && !action.isEmpty() && cmd != action) {
                applyInstantValue(QStringLiteral("keyboard/%1_enabled").arg(action), on);
            }
            // 运行态即时生效：失败时控件回退，避免「看是关、实际还能按」。
            if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget())) {
                QString error;
                if (!host->applyLiveSetting(key, on, &error)) {
                    {
                        const QSignalBlocker b(cb);
                        cb->setChecked(!on);
                    }
                    applyInstantValue(key, !on);
                    QMessageBox::warning(this, tr("设置"),
                                         tr("「%1」未能即时生效：%2\n已恢复原值。")
                                             .arg(label.isEmpty() ? cb->text() : label, error));
                }
            }
        });
        connect(r.edit, &QKeySequenceEdit::keySequenceChanged, this, [this]() {
            updatePendingNote();
        });
    }
}

// ---------------------------------------------------------------------------
// 批次18：浏览页「图片文件夹 1」行（#72 输入 / #73 浏览… / #74 打开）
// 一条链路：写盘（applyInstantValue，sync 后动作期现读）→ 下发运行态
// （applyLiveSetting，失败回退不留半套）→ 行内状态行立刻说明「现在能不能用」。
// ---------------------------------------------------------------------------
void SettingsDialog::updatePhotoFolderStatus(const QString &path, bool applied)
{
    if (!m_photoFolder1Status)
        return;
    const QString p = path.trimmed();
    QString text;
    if (!applied) {
        text = tr("正在应用：停止输入 0.3 秒后立即生效（无需保存）");
    } else if (p.isEmpty()) {
        text = tr("未设置：复制到 / 移动到「图片文件夹 1」与图片转换默认目录都不会使用空路径。");
    } else {
        const QFileInfo fi(p);
        if (!fi.exists())
            text = tr("路径不存在：%1 —— 动作时不会写入文件。").arg(QDir::toNativeSeparators(p));
        else if (!fi.isDir())
            text = tr("这不是文件夹：%1 —— 请改成文件夹路径。").arg(QDir::toNativeSeparators(p));
        else
            text = tr("已即时生效，无需保存：复制到 / 移动到 1、图片转换默认目录立即使用 %1。")
                       .arg(QDir::toNativeSeparators(p));
    }
    m_photoFolder1Status->setText(text);
}

void SettingsDialog::applyPhotoFolderLive(const QString &path)
{
    if (m_loading || !m_photoFolder1)
        return;
    if (m_folderDebounce)
        m_folderDebounce->stop();
    const QString want = path.trimmed();
    const QString current = Config::instance().settings()
                                .value(QStringLiteral("config/etc/photo_folder_1"))
                                .toString().trimmed();
    if (want == current) {
        updatePhotoFolderStatus(want, true);   // 值没变：不重复写盘，只刷新状态行
        return;
    }
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    QString error;
    if (!host)
        error = tr("未找到主窗口，无法下发运行态。");
    if (!host || !host->applyLiveSetting(QStringLiteral("etc/photo_folder_1"), want, &error)) {
        // 运行态拒绝：输入框与配置一起回到上一次成功的值，不留半套状态。
        {
            const QSignalBlocker b(m_photoFolder1);
            m_photoFolder1->setText(current);
        }
        updatePhotoFolderStatus(current, true);
        QMessageBox::warning(this, tr("设置"),
                             tr("「图片文件夹 1」未能即时生效：%1\n已恢复原值。").arg(error));
        return;
    }
    // 即时生效 + 立刻写盘：关闭窗口（含「不保存」）也保留该值。
    applyInstantValue(QStringLiteral("etc/photo_folder_1"), want);
    updatePhotoFolderStatus(want, true);
}

void SettingsDialog::openPhotoFolderFromRow()
{
    // 1) 先把输入框当前值落定（防抖可能还没到 0.3s），保证同页「打开」立即可用。
    if (m_photoFolder1) {
        if (m_folderDebounce)
            m_folderDebounce->stop();
        applyPhotoFolderLive(m_photoFolder1->text());
    }
    // 2) 读「已生效」的配置值，而不是只拿输入框文本：写盘与运行态是同一份数据。
    const QString d = Config::instance().settings()
                          .value(QStringLiteral("config/etc/photo_folder_1"))
                          .toString().trimmed();
    if (d.isEmpty()) {
        updatePhotoFolderStatus(d, true);
        QMessageBox::warning(this, tr("打开文件夹"),
                             tr("请先填写文件夹路径，或点「浏览…」选择一个文件夹。"));
        return;
    }
    const QFileInfo fi(d);
    if (!fi.exists() || !fi.isDir()) {
        updatePhotoFolderStatus(d, true);
        QMessageBox::warning(this, tr("打开文件夹"),
                             tr("文件夹不存在：\n%1").arg(QDir::toNativeSeparators(d)));
        return;
    }
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(d))) {
        if (m_photoFolder1Status)
            m_photoFolder1Status->setText(
                tr("无法调用系统文件管理器打开：%1").arg(QDir::toNativeSeparators(d)));
        QMessageBox::warning(this, tr("打开文件夹"),
                             tr("无法调用系统文件管理器打开：\n%1")
                                 .arg(QDir::toNativeSeparators(d)));
        return;
    }
    // 成功态也留在页面上：模态提示关掉之后仍能看出「刚才那一下打开了哪个目录」。
    if (m_photoFolder1Status)
        m_photoFolder1Status->setText(
            tr("已在文件管理器中打开：%1").arg(QDir::toNativeSeparators(d)));
}

void SettingsDialog::connectPageWidgets(QWidget *page)
{
    // 页专属控件不进绑定表：在该页首次构建时连一次，只连这一页拥有的。
    const auto owns = [page](QWidget *w) {
        return w && (!page || page == w || page->isAncestorOf(w));
    };
    if (owns(m_cacheSize)) {
        // 批次04 #22：缓存大小走「下发运行态 → 写盘 → 失败回退」同一口径，
        // 不在 connectInstantSignals 之外偷偷只写配置。
        connect(m_cacheSize, &QSpinBox::valueChanged, this, [this](int v) {
            applyCacheSizeLive(v);
        });
    }
    if (owns(m_perfBudget)) {
        // #96：切档只更新「建议上限」——数值框被 setValue 触发 valueChanged 后
        // 仍走 applyCacheSizeLive，与手改同一条下发路径。之后用户再手改则覆盖本建议。
        // m_loading 守卫：回填（开窗 / 导入 / 重置）期间切档信号不能改数值框，
        // 否则「重启后手改值被建议值覆盖」——手改值必须活过任何非用户操作。
        connect(m_perfBudget, &QComboBox::currentIndexChanged, this, [this]() {
            if (m_loading || !m_cacheSize) {
                return;
            }
            const int stored = m_perfBudget->currentData().toInt();
            const PerfBudget::Tier tier = stored < 0
                ? PerfBudget::autoTierFor(DecodeService::instance().ledger().totalPhysBytes())
                : PerfBudget::Tier(qBound(0, stored, int(PerfBudget::Tier::Unlimited)));
            m_cacheSize->setValue(PerfBudget::profileFor(tier).suggestedCacheMb);
        });
    }
    if (owns(m_maxBookmarks)) {
        connect(m_maxBookmarks, &QComboBox::currentIndexChanged, this, [this]() {
            applyInstantValue(QStringLiteral("bookmark/max_bookmarks"),
                              m_maxBookmarks->currentData().toInt());
        });
    }
    if (owns(m_photoFolder1)) {
        // #72 输入即生效：每敲一个字先亮「正在应用」，停止输入 0.3s 落盘 + 下发；
        // 失焦 / 回车再兜一次（与防抖重复时会因值未变而跳过，不重复写盘）。
        if (!m_folderDebounce) {
            m_folderDebounce = new QTimer(this);
            m_folderDebounce->setSingleShot(true);
            m_folderDebounce->setInterval(300);
            connect(m_folderDebounce, &QTimer::timeout, this, [this]() {
                applyPhotoFolderLive(m_folderPendingText);
            });
        }
        connect(m_photoFolder1, &QLineEdit::textChanged, this, [this](const QString &t) {
            if (m_loading || !m_folderDebounce)
                return;
            m_folderPendingText = t;
            updatePhotoFolderStatus(t, false);
            m_folderDebounce->start();
        });
        connect(m_photoFolder1, &QLineEdit::editingFinished, this, [this]() {
            if (m_loading)
                return;
            if (m_folderDebounce)
                m_folderDebounce->stop();
            applyPhotoFolderLive(m_photoFolder1->text());
        });
        updatePhotoFolderStatus(m_photoFolder1->text(), true);
    }
    if (owns(m_photoFolder2)) {
        connect(m_photoFolder2, &QLineEdit::editingFinished, this, [this]() {
            applyInstantValue(QStringLiteral("etc/photo_folder_2"), m_photoFolder2->text());
        });
    }
    if (owns(m_editorPath)) {
        connect(m_editorPath, &QLineEdit::editingFinished, this, [this]() {
            applyInstantValue(QStringLiteral("etc/image_editor"), m_editorPath->text());
        });
    }
    if (owns(m_blurMaterial)) {
        connect(m_blurMaterial, &QCheckBox::toggled, this, [this](bool on) {
            if (m_loading)
                return;
            applyInstantValue(QStringLiteral("ui/blur_material"), on);
            UiStyle::setBlurMaterial(on);
            refreshDialogStyle();
        });
    }
    if (owns(m_language)) {
        // 批次23 #87：语言下拉在「通用」页构建处就地连接（该页不走这条懒加载路径），
        // 这里只在语言组被搬到延后构建的页时才兜底，避免重复连接。
        if (m_langStatus == nullptr) {
            connect(m_language, &QComboBox::currentIndexChanged, this, [this]() {
                applyLanguageSelection();
            });
        }
    }
    if (owns(m_gifColorBtn)) {
        syncGifColorRow();
        connect(m_gifBgCombo, &QComboBox::currentIndexChanged, this, [this]() {
            syncGifColorRow();
        });
        connect(m_gifColorBtn, &QPushButton::clicked, this, [this]() {
            const QColor c = QColorDialog::getColor(Config::instance().gifCustomColor(),
                                                    this, tr("选择 GIF 背景色"));
            if (!c.isValid())
                return;   // 取消保持原色，不写盘
            applyInstantValue(QStringLiteral("imageproc/gif_custom_color"), c.name());
            syncGifColorRow();
        });
    }
}

// ===========================================================================
// 批次23 #87/#88/#89：语言页三项即时化
// ===========================================================================

// 语言行状态行：无操作时报告「当前档位 + 实际生效语言」，有操作时由调用点覆盖。
void SettingsDialog::refreshLanguageStatus()
{
    if (!m_langStatus || m_loading)
        return;
    const QString code = m_language ? m_language->currentData().toString()
                                    : Config::instance().language();
    const QString eff = (code == QLatin1String("system"))
                            ? LangRuntime::systemLanguageCode()
                            : code;
    m_langStatus->setText(tr("当前：%1（生效语言 %2）；选择后立即生效并写入配置。")
                              .arg(LangRuntime::displayName(code),
                                   LangRuntime::displayName(eff)));
}

// #87：选中即装载 .qm → 全窗口重译 → 写 config/language。
// 任一环节失败都回滚选择与语言本身，不留「选了不变但已写盘」的假动作。
void SettingsDialog::applyLanguageSelection()
{
    if (!m_language || m_loading)
        return;
    const QString code = m_language->currentData().toString();
    const QString before = LangRuntime::Manager::instance().code();
    if (code == before) {
        refreshLanguageStatus();
        return;
    }
    const int beforeIndex = m_language->findData(before);
    const auto restoreCombo = [this, beforeIndex]() {
        const QSignalBlocker block(m_language);
        m_language->setCurrentIndex(beforeIndex >= 0 ? beforeIndex : 0);
    };

    QString error;
    if (!LangRuntime::Manager::instance().apply(code, &error)) {
        restoreCombo();
        setLanguageStatus(
            tr("已恢复为 %1：%2").arg(LangRuntime::displayName(before), error));
        return;
    }
    // 运行态先成立再落盘：写盘走唯一入口 writeValues 的非重试分支，
    // 失败时内存回滚，并把刚装上的语言切回去，配置与运行态不分叉。
    if (!writeValues({ { QStringLiteral("language"), code } }, false, &error)) {
        LangRuntime::Manager::instance().apply(before, nullptr);
        restoreCombo();
        setLanguageStatus(
            tr("配置写入失败，已恢复为 %1：%2").arg(LangRuntime::displayName(before), error));
        return;
    }
    m_langBaseline = code;
    // 这句 tr() 在新语言下求值：状态行本身就是「本页文案已即时重译」的证据。
    setLanguageStatus(tr("已切换到 %1：本页与主窗口文案已即时重译，配置已写入。")
                          .arg(LangRuntime::displayName(code)));
    updatePendingNote();
}

// 语言行状态行文案（失败 / 回退 / 成功态都由调用点给完整句子）。
void SettingsDialog::setLanguageStatus(const QString &text)
{
    if (m_langStatus)
        m_langStatus->setText(text);
}

// #89：建目录 → 交给系统文件管理器。三态（新建 / 已存在 / 创建失败）都写在行内。
void SettingsDialog::openLanguageFolderNow(QPushButton *btn)
{
    const QString dir = LangRuntime::translationsDir();
    const QString shown = QDir::toNativeSeparators(dir);
    const bool existed = QFileInfo(dir).isDir();
    if (!existed && !QDir().mkpath(dir)) {
        if (m_langFolderStatus) {
            m_langFolderStatus->setText(
                tr("创建目录失败：%1；请检查上级目录权限，或手动创建后把 .qm 放进去。")
                    .arg(shown));
        }
        if (btn)
            btn->setEnabled(true);
        return;
    }
    const bool opened = openExternalUrl(QUrl::fromLocalFile(dir));
    if (m_langFolderStatus) {
        if (opened && existed)
            m_langFolderStatus->setText(
                tr("目录已存在，已交给系统文件管理器打开：%1").arg(shown));
        else if (opened)
            m_langFolderStatus->setText(
                tr("已创建目录并交给系统文件管理器打开：%1").arg(shown));
        else if (existed)
            m_langFolderStatus->setText(
                tr("目录已存在，但系统未接受打开请求；手动访问：%1").arg(shown));
        else
            m_langFolderStatus->setText(
                tr("已创建目录，但系统未接受打开请求；手动访问：%1").arg(shown));
    }
    if (btn)
        btn->setEnabled(true);
}

// #88：发布页交给系统浏览器，行内报告「进行中 / 已请求 / 未接受」。
void SettingsDialog::openDownloadPageNow(QPushButton *btn)
{
    const QUrl url(QString::fromLatin1(kLanguagePageUrl));
    const bool opened = openExternalUrl(url);
    if (m_langDownloadStatus) {
        m_langDownloadStatus->setText(
            opened ? tr("已请求系统打开 %1，由系统浏览器接管。")
                         .arg(QString::fromLatin1(kLanguagePageUrl))
                   : tr("系统未接受打开请求，请手动访问：%1")
                         .arg(QString::fromLatin1(kLanguagePageUrl)));
    }
    if (btn)
        btn->setEnabled(true);
}

void SettingsDialog::capturePendingBaseline(int keyFrom)
{
    if (keyFrom <= 0)
        m_keyBaseline.clear();
    for (int i = qMax(0, keyFrom); i < m_keyRows.size(); ++i) {
        const KeyRow &r = m_keyRows.at(i);
        m_keyBaseline.insert(r.action,
                             r.edit->keySequence().toString(QKeySequence::PortableText));
    }
    if (m_language)
        m_langBaseline = m_language->currentData().toString();
}

QStringList SettingsDialog::pendingChangeNames() const
{
    QStringList names;
    for (const KeyRow &r : m_keyRows) {
        const QString now = r.edit->keySequence().toString(QKeySequence::PortableText);
        if (now != m_keyBaseline.value(r.action))
            names << tr("热键：%1").arg(r.label);
    }
    // 批次23 #87：界面语言已改成即时项（选中即生效并写盘），不再进待保存计数。
    return names;
}

void SettingsDialog::updatePendingNote()
{
    if (!m_footerNote)
        return;
    const QStringList names = pendingChangeNames();
    // #110 原型 renderChromeBars：底栏说明常驻，默认「普通设置修改后立即生效…」；
    // 有未保存的热键改绑时换成琥珀提示，主按钮文案同步改成「保存更改」。
    const bool dirty = !names.isEmpty();
    m_footerNote->setText(dirty
                              ? tr("有未保存的键盘热键改绑，点击右侧「保存更改」落盘")
                              : tr("普通设置修改后立即生效；仅热键改绑需要点击保存"));
    m_footerNote->setProperty("dirty", dirty);
    m_footerNote->style()->unpolish(m_footerNote);
    m_footerNote->style()->polish(m_footerNote);
    if (m_btnOk && m_btnOk->isEnabled())
        m_btnOk->setText(dirty ? tr("保存更改") : tr("完成"));
}

// ---------------------------------------------------------------------------
// 侧栏搜索：按设置名 / 分组名 / 选项文字匹配，命中页签保留并跳转
// ---------------------------------------------------------------------------

void SettingsDialog::buildSearchIndex()
{
    m_pageSearchIndex.clear();
    m_pageSearchIndex.resize(m_pages.size());
    for (int i = 0; i < m_pages.size(); ++i)
        rebuildPageSearchIndex(i);
}

void SettingsDialog::rebuildPageSearchIndex(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    if (m_pageSearchIndex.size() < m_pages.size())
        m_pageSearchIndex.resize(m_pages.size());
    {
        QWidget *page = m_pages.at(index);
        QStringList parts;
        for (QLabel *lab : page->findChildren<QLabel *>()) {
            const QString name = lab->objectName();
            if (name == QLatin1String("rowLabel")
                || name == QLatin1String("rowDesc")
                || name == QLatin1String("sectionTitle")
                || name == QLatin1String("pageTitle")
                || name == QLatin1String("pageDesc")
                || name == QLatin1String("pageHint")) {
                parts << lab->text();
            }
        }
        for (QComboBox *combo : page->findChildren<QComboBox *>()) {
            for (int i = 0; i < combo->count(); ++i)
                parts << combo->itemText(i);
        }
        for (QPushButton *btn : page->findChildren<QPushButton *>())
            parts << btn->text();
        // 2026-11-17 注释精简：说明搬进 tooltip 后关键词仍要被搜到，所以把设置行
        // 及其子控件的 tooltip 一并入索引（页脚 setNote 本就不在索引内）。
        for (QWidget *row : page->findChildren<QWidget *>(QStringLiteral("settingRow"))) {
            parts << row->toolTip();
            for (QWidget *w : row->findChildren<QWidget *>())
                parts << w->toolTip();
        }
        m_pageSearchIndex[index] = parts.join(QStringLiteral(" ")).toLower();
    }
}

void SettingsDialog::selectFirstVisiblePage()
{
    for (int i = 0; i < m_tabs.size(); ++i) {
        if (!m_tabs[i]->isHidden()) {
            selectPage(i);
            return;
        }
    }
}

void SettingsDialog::filterNavigation(const QString &text)
{
    const QString term = text.trimmed().toLower();
    bool any = false;
    for (int i = 0; i < m_tabs.size(); ++i) {
        const bool hit = term.isEmpty() || m_pageSearchIndex.value(i).contains(term);
        m_tabs[i]->setVisible(hit);
        any = any || hit;
    }
    if (m_searchEmpty)
        m_searchEmpty->setVisible(!term.isEmpty() && !any);
    // 5 组留白跟着组一起隐藏：整组都被过滤掉时不再留一段空白。
    static const struct { int first; int last; } kGroups[] = {
        { 0, 1 }, { 2, 4 }, { 5, 6 }, { 7, 9 }, { 10, 12 }
    };
    for (const auto &g : kGroups) {
        const auto it = m_navGroupGaps.find(g.first);
        if (it == m_navGroupGaps.end())
            continue;
        bool groupVisible = false;
        for (int i = g.first; i <= g.last && i < m_tabs.size(); ++i)
            groupVisible = groupVisible || !m_tabs.at(i)->isHidden();
        it.value()->setVisible(groupVisible);
    }
    // 当前页被过滤掉时跳到第一个命中页，避免右侧停在「无匹配」的旧页。
    if (!term.isEmpty() && any) {
        const int cur = m_stack ? m_stack->currentIndex() : 0;
        if (cur >= 0 && cur < m_tabs.size() && m_tabs[cur]->isHidden())
            selectFirstVisiblePage();
    }
    // #110：跨 13 页高亮命中行（原型 .ap-row.search-hit）。按行标题 / 说明匹配，
    // 清空搜索即移除全部高亮；页面未构建时 ensureAllPagesBuilt 已先行补齐。
    for (QWidget *page : std::as_const(m_pages)) {
        if (!page)
            continue;
        for (QWidget *row : page->findChildren<QWidget *>(QStringLiteral("settingRow"))) {
            QString title;
            QString desc;
            if (auto *lab = row->findChild<QLabel *>(QStringLiteral("rowLabel")))
                title = lab->text();
            if (auto *d = row->findChild<QLabel *>(QStringLiteral("rowDesc")))
                desc = d->text();
            const bool hit = !term.isEmpty()
                             && (title.toLower().contains(term)
                                 || desc.toLower().contains(term));
            if (row->property("searchHit").toBool() == hit)
                continue;
            row->setProperty("searchHit", hit);
            row->style()->unpolish(row);
            row->style()->polish(row);
            row->update();
        }
    }
}

// ---------------------------------------------------------------------------
// SET-02 即时预览会话
// ---------------------------------------------------------------------------

void SettingsDialog::connectLiveChecks(int from)
{
    for (int i = qMax(0, from); i < m_liveChecks.size(); ++i) {
        LiveCheck &item = m_liveChecks[i];
        item.lastValue = item.inverted ? !item.cb->isChecked() : item.cb->isChecked();
        connect(item.cb, &QCheckBox::toggled, this, [this, i](bool on) {
            applyLiveCheck(i, on);
        });
    }
}

void SettingsDialog::applyLiveCheck(int index, bool checked)
{
    if (m_loading || index < 0 || index >= m_liveChecks.size())
        return;
    LiveCheck &item = m_liveChecks[index];
    const bool want = item.inverted ? !checked : checked;
    if (want == item.lastValue)   // 反复切换/程序化回设：幂等，不重复下发或写盘
        return;

    const QString key = QString::fromLatin1(item.key);
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    QString error;
    if (!host)
        error = tr("未找到主窗口，无法下发运行态。");
    if (!host || !host->applyLiveSetting(key, want, &error)) {
        // 运行态没变 → 控件必须退回上一次成功值，避免 UI 与实际状态分叉；
        // 配置未写入，不会留下半套状态。
        const bool previousChecked = item.inverted ? !item.lastValue : item.lastValue;
        {
            const QSignalBlocker b(item.cb);
            item.cb->setChecked(previousChecked);
        }
        if (host)
            host->applyLiveSetting(key, item.lastValue, nullptr);   // 兜底：运行态回到上次成功值
        // PillToggle 的可见文字在内部标签而非 QAbstractButton::text()，用
        // accessibleName（addSwitchRow 里设为同一 label）才拿得到项名。
        const QString itemName = item.cb->accessibleName().isEmpty()
                                     ? item.cb->text() : item.cb->accessibleName();
        QMessageBox::warning(this, tr("设置"),
                             tr("「%1」未能即时生效：%2\n已恢复原值，未写入配置。")
                                 .arg(itemName, error));
        return;
    }

    // 即时生效 + 立刻写盘：关闭窗口（含「不保存」）也保留该值。
    item.lastValue = want;
    applyInstantValue(key, want);
    updateBrowseLiveNote(key, want);
    updateImageProcLiveNote(key, want ? tr("开") : tr("关"));
    // 批次05：图像处理页的开关（快帧策略等）也走页内状态行，说明「已生效 + 怎么看」。
    if (key.startsWith(QLatin1String("imageproc/")))
        updateLiveNote(key, want);
}

// ---------------------------------------------------------------------------
// 批次05 图像处理页五项：下拉即时预览 + 页内状态行 + 进入设置时的档位快照
// ---------------------------------------------------------------------------

void SettingsDialog::connectLiveCombos(int from)
{
    for (int i = qMax(0, from); i < m_liveCombos.size(); ++i) {
        LiveCombo &item = m_liveCombos[i];
        item.lastData = item.combo->currentData().toString();
        connect(item.combo, &QComboBox::currentIndexChanged, this, [this, i]() {
            if (m_loading)
                return;
            applyLiveCombo(i, m_liveCombos[i].combo->currentData().toString());
        });
    }
}

void SettingsDialog::applyLiveCombo(int index, const QString &data)
{
    if (m_loading || index < 0 || index >= m_liveCombos.size())
        return;
    LiveCombo &item = m_liveCombos[index];
    if (data == item.lastData)   // 程序化回设 / 反复选同一项：幂等
        return;

    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    QString error;
    if (!host)
        error = tr("未找到主窗口，无法下发运行态。");
    if (!host || !host->applyLiveSetting(item.key, data, &error)) {
        // 运行态没变 → 选中项退回上次成功值；配置未写入，不留半套状态。
        const QSignalBlocker b(item.combo);
        item.combo->setCurrentIndex(item.combo->findData(item.lastData));
        if (host)
            host->applyLiveSetting(item.key, item.lastData, nullptr);
        refreshDockStyleCards();   // 阻断器下信号不触发，卡片高亮手动回刷
        QMessageBox::warning(this, tr("设置"),
                             tr("「%1」未能即时生效：%2\n已恢复原值，未写入配置。")
                                 .arg(item.name, error));
        return;
    }

    item.lastData = data;
    applyInstantValue(item.key, data);
    if (item.combo == m_dockStyleCombo) {
        // 样式已由勾选框和预览表达。用短提示，避免页首插入新行导致整页跳动。
        showSettingsToast(tr("已切换为「%1」").arg(item.combo->currentText()), true);
        return;
    }
    // 插值档的兼容桥键 config/interpolation 由运行态 setter 写；桥表其它键
    // （滚轮/中键）与本批无关，这里仍走同一入口保持一致性。
    writeBridgeKeys();
    updateLiveNote(item.key, data);
}

QLabel *SettingsDialog::addLiveNote(QWidget *page)
{
    if (!page || !page->layout())
        return nullptr;
    auto *note = new QLabel(page);
    note->setObjectName(QStringLiteral("noteLabel"));
    note->setWordWrap(true);
    note->hide();
    // 放在页面内容最上方：切换控件时即使滚动到中段，回到页首也能立刻看到结论；
    // 同时不挤压既有分组间距（插到标题之后）。
    if (auto *box = qobject_cast<QVBoxLayout *>(page->layout()))
        box->insertWidget(0, note);
    else
        page->layout()->addWidget(note);
    m_liveNotes.append(note);   // 拆页后按控件归属定位状态行用
    return note;
}

// 状态行跟着控件所在页走：按祖先关系找「这一页确实是该控件祖先」的那条。
QLabel *SettingsDialog::noteForWidget(QWidget *w) const
{
    if (!w)
        return nullptr;
    for (QLabel *note : m_liveNotes) {
        if (note && note->parentWidget() && note->parentWidget()->isAncestorOf(w))
            return note;
    }
    return nullptr;
}

QLabel *SettingsDialog::liveNoteFor(const QString &key) const
{
    // 拆页后同一个 key 的归属页可能变（插值在「渲染与画质」、快帧在「缓存与载入」、
    // GIF / 画布在「画面信息」、底栏样式在「底栏与工具栏」），一律按控件归属定位。
    QWidget *w = nullptr;
    for (const LiveCombo &item : m_liveCombos) {
        if (item.key == key) {
            w = item.combo;
            break;
        }
    }
    if (!w) {
        for (const LiveCheck &item : m_liveChecks) {
            if (key == QString::fromLatin1(item.key)) {
                w = item.cb;
                break;
            }
        }
    }
    if (QLabel *note = noteForWidget(w))
        return note;
    return m_browseLiveNote;   // 兜底：控件还没建出来时沿用旧口径
}

void SettingsDialog::updateLiveNote(const QString &key, const QVariant &value)
{
    QLabel *note = liveNoteFor(key);
    if (!note)
        return;
    // 项名与「观察前提」都取自控件自身：项名用注册时写的 name，前提用行说明
    // （descToRowTip 落在行/控件的 tooltip 上），文案不在这里另抄一份。
    QString name;
    QString premise;
    QWidget *w = nullptr;
    for (const LiveCombo &item : m_liveCombos) {
        if (item.key == key) {
            name = item.name;
            w = item.combo;
            break;
        }
    }
    if (!w) {
        for (const LiveCheck &item : m_liveChecks) {
            if (key == QString::fromLatin1(item.key)) {
                name = item.cb->accessibleName().isEmpty() ? item.cb->text()
                                                          : item.cb->accessibleName();
                w = item.cb;
                break;
            }
        }
    }
    if (!w)
        return;
    premise = w->toolTip();
    if (premise.isEmpty() && w->parentWidget())
        premise = w->parentWidget()->toolTip();
    QString valueText;
    if (value.typeId() == QMetaType::Bool)
        valueText = value.toBool() ? tr("开") : tr("关");
    else if (auto *combo = qobject_cast<QComboBox *>(w)) {
        const int idx = combo->findData(value.toString());
        valueText = idx >= 0 ? combo->itemText(idx) : value.toString();
    } else {
        valueText = value.toString();
    }
    const QString premiseText = premise.isEmpty() ? tr("即时可见") : premise;
    if (m_imgProcBaseline.contains(key)) {
        note->setText(tr("「%1」已即时生效：%2 · %3；无需保存，按「取消」/ Esc 会回到进入设置时的状态。")
                          .arg(name, valueText, premiseText));
    } else {
        // 底栏页等普通即时项：关闭即保留，不再提「取消会回到进入设置时」误导用户。
        note->setText(tr("「%1」已即时生效：%2 · %3；无需保存，关闭设置后保留。")
                          .arg(name, valueText, premiseText));
    }
    note->show();
    // 页内状态行在页面顶部，翻到下面改控件时可能不在视野里；再补一条设置窗内的
    // 轻提示（Chrome::Toast），保证「切换即预览」当场可见。
    showSettingsToast(tr("已即时生效：%1 · %2").arg(name, valueText), true);
}

// 档位快照/比较的统一口径：优先取主窗口运行态（用户可能先按菜单改过插值档，
// 那时运行态与 ini 不同），拿不到才回落 Config getter。
static QString imgProcNormValue(MainWindow *host, const QString &key)
{
    QVariant v = host ? host->liveSettingValue(key) : QVariant();
    if (key == QLatin1String("imageproc/preview_mode")) {
        const bool on = v.isValid() ? v.toBool() : Config::instance().previewMode();
        return on ? QStringLiteral("on") : QStringLiteral("off");
    }
    if (!v.isValid()) {
        if (key == QLatin1String("imageproc/pageturn_fx"))
            return QString::number(Config::instance().pageTurnFx());
        if (key == QLatin1String("imageproc/gif_transparent"))
            return QString::number(Config::instance().gifTransparent());
        if (key == QLatin1String("imageproc/canvas_bg"))
            return Config::instance().canvasBackdrop();
        if (key == QLatin1String("dock/style"))
            return Config::instance().dockStyle();
        return QStringLiteral("1");   // interpolate：运行态默认 bicubic
    }
    if (key == QLatin1String("imageproc/interpolate"))
        return v.toString();          // liveSettingValue 已按 "0"/"1"/"2" 返回
    return v.toString();
}

void SettingsDialog::captureImgProcBaseline()
{
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    m_imgProcBaseline.clear();
    // 底栏页两项（dock/style、dock/buttons）是普通即时设置：点选即写盘并下发运行态，
    // 关闭设置（含取消 / Esc / ✕）一律保留，不进取消回滚基线（与页脚「普通设置
    // 修改后立即生效；仅热键改绑需要点击保存」一致）。
    for (const char *key : { "imageproc/preview_mode", "imageproc/interpolate",
                             "imageproc/pageturn_fx", "imageproc/gif_transparent",
                             "imageproc/canvas_bg" }) {
        const QString k = QString::fromLatin1(key);
        m_imgProcBaseline.insert(k, imgProcNormValue(host, k));
    }
}

void SettingsDialog::rollbackImgProcBaseline()
{
    if (m_imgProcBaseline.isEmpty())
        return;
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    QList<QPair<QString, QVariant>> revert;
    if (host)
        host->setLivePreviewQuiet(true);   // 回滚不在画布上弹一次性预览
    for (auto it = m_imgProcBaseline.cbegin(); it != m_imgProcBaseline.cend(); ++it) {
        const QString key = it.key();
        const QString base = it.value().toString();
        if (imgProcNormValue(host, key) == base)
            continue;
        // 运行态先回基线（applyLiveSetting 不写盘），随后把配置写回基线值。
        const QVariant want = key == QLatin1String("imageproc/preview_mode")
                                  ? QVariant(base == QLatin1String("on"))
                                  : QVariant(base);
        if (host)
            host->applyLiveSetting(key, want, nullptr);
        revert.append({ key, want });
        // 控件与幂等值同步（页未构建过就不必同步，下次构建按配置回填）。
        for (LiveCombo &item : m_liveCombos) {
            if (item.key != key)
                continue;
            item.lastData = base;
            const QSignalBlocker b(item.combo);
            const int idx = item.combo->findData(base);
            if (idx >= 0)
                item.combo->setCurrentIndex(idx);
            break;
        }
        for (LiveCheck &item : m_liveChecks) {
            if (key != QString::fromLatin1(item.key))
                continue;
            const bool baseBool = base == QLatin1String("on");
            item.lastValue = baseBool;
            const QSignalBlocker b(item.cb);
            item.cb->setChecked(item.inverted ? !baseBool : baseBool);
            break;
        }
    }
    if (host)
        host->setLivePreviewQuiet(false);
    if (!revert.isEmpty())
        commitValues(revert);   // 配置回到进入设置时的值（不弹窗、不整表重写）
    // 这批回滚项分居「渲染与画质 / 缓存与载入 / 画面信息」：只更新这些项所属页的
    // 状态行；底栏与工具栏页没有回滚项，其状态行保持「关闭设置后保留」的说明。
    QSet<QLabel *> rollbackNotes;
    for (auto it = m_imgProcBaseline.cbegin(); it != m_imgProcBaseline.cend(); ++it) {
        if (QLabel *n = liveNoteFor(it.key()))
            rollbackNotes.insert(n);
    }
    for (QLabel *note : m_liveNotes) {
        if (!note || note == m_viewLiveNote || !rollbackNotes.contains(note))
            continue;
        note->setText(revert.isEmpty()
                          ? tr("已关闭设置，图像处理页未保留即时改动。")
                          : tr("已放弃本次改动：图像处理页的即时项已回到进入设置时的状态。"));
        note->show();
    }
    if (m_viewLiveNote) {
        m_viewLiveNote->setText(
            revert.isEmpty() ? tr("已关闭设置，翻页效果保持进入设置时的档位。")
                             : tr("已放弃本次改动：翻页效果已回到进入设置时的档位。"));
        m_viewLiveNote->show();
    }
}

// ---------------------------------------------------------------------------
// 批次03：浏览页四项（保存缩放状态 / 文件名浮层 / 动画帧号 / 悬浮提示）
// 进入设置时快照，取消（含 Esc、✕）回滚；保存才保留。
// ---------------------------------------------------------------------------

void SettingsDialog::updateBrowseLiveNote(const QString &key, bool value)
{
    // 只在「确实注册过」的即时项上说话：找不到名字（例如程序化回设）就静默。
    QString itemName;
    QLabel *note = nullptr;
    for (const LiveCheck &item : m_liveChecks) {
        if (key != QString::fromLatin1(item.key))
            continue;
        itemName = item.cb->accessibleName().isEmpty() ? item.cb->text()
                                                      : item.cb->accessibleName();
        // 状态行跟着控件所在页走（拆页后每页各有一条），按祖先关系定位。
        note = noteForWidget(item.cb);
        break;
    }
    if (itemName.isEmpty() || !note)
        return;
    // 取消回滚只存在于浏览页四项（m_browseLiveBaseline）；其余即时项（含批次21
    // 三项）关闭即保留，写「会回到进入设置时的状态」会误导用户。
    note->setText(m_browseLiveBaseline.contains(key)
        ? tr("「%1」已即时生效：%2 · 无需保存；按「取消」/ Esc 会回到进入设置时的状态。")
              .arg(itemName, value ? tr("开") : tr("关"))
        : tr("「%1」已即时生效：%2 · 无需保存，关闭设置后保留。")
              .arg(itemName, value ? tr("开") : tr("关")));
    note->show();
}

void SettingsDialog::captureBrowseLiveBaseline()
{
    // 取值一律走 Config getter：默认值（缩放记忆 false / 浮层 false / 动画帧号 true /
    // 悬浮提示 true）只在 getter 里维护一份，不在这里再抄一遍，避免回滚写错口径。
    // 只认配置值，不依赖浏览页是否已构建（该页是延迟构建页）。
    Config &cfg = Config::instance();
    m_browseLiveBaseline.clear();
    m_browseLiveBaseline.insert(QStringLiteral("view/save_zoom_state"), cfg.saveZoomState());
    m_browseLiveBaseline.insert(QStringLiteral("view/overlay_filename"), cfg.overlayFilename());
    m_browseLiveBaseline.insert(QStringLiteral("view/show_anim_control"), cfg.showAnimControl());
    m_browseLiveBaseline.insert(QStringLiteral("view/show_tooltip"), cfg.showTooltip());
}

void SettingsDialog::rollbackBrowseLiveBaseline()
{
    if (m_browseLiveBaseline.isEmpty())
        return;
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    Config &cfg = Config::instance();
    // 「当前值」必须走 getter（带默认值）：ini 里没这个键时 QSettings 返回无效值，
    // 直接 toBool() 会得到 false，把「默认 true 且没写过」误判成改动、反而写一次盘。
    const auto currentOf = [&cfg](const QString &key) {
        if (key == QLatin1String("view/save_zoom_state"))
            return cfg.saveZoomState();
        if (key == QLatin1String("view/overlay_filename"))
            return cfg.overlayFilename();
        if (key == QLatin1String("view/show_anim_control"))
            return cfg.showAnimControl();
        if (key == QLatin1String("view/show_tooltip"))
            return cfg.showTooltip();
        return false;
    };
    QList<QPair<QString, QVariant>> revert;
    bool anyChanged = false;
    if (host)
        host->setLivePreviewQuiet(true);   // 回滚不应在画布上弹预览
    for (auto it = m_browseLiveBaseline.cbegin(); it != m_browseLiveBaseline.cend(); ++it) {
        const QString key = it.key();
        const bool base = it.value();
        if (currentOf(key) == base)
            continue;
        anyChanged = true;
        revert.append({ key, base });
        // 运行态与配置同源：配置先回，运行态跟着回到基线（applyLiveSetting 只读
        // 运行时状态、不写盘，两边不会二次分叉）。
        if (host)
            host->applyLiveSetting(key, base, nullptr);
        // 页已构建过才需要同步控件与幂等值（未构建的页下次构建时按配置读取）。
        for (LiveCheck &item : m_liveChecks) {
            if (key != QString::fromLatin1(item.key))
                continue;
            item.lastValue = base;
            const QSignalBlocker b(item.cb);
            item.cb->setChecked(item.inverted ? !base : base);
            break;
        }
    }
    if (host)
        host->setLivePreviewQuiet(false);
    if (!revert.isEmpty())
        commitValues(revert);   // 配置回到进入设置时的值（不弹窗、不整表重写）
    if (m_browseLiveNote) {
        m_browseLiveNote->setText(
            anyChanged ? tr("已放弃本次改动：浏览页即时项已回到进入设置时的状态。")
                       : tr("已关闭设置，未保留即时改动。"));
        m_browseLiveNote->show();
    }
}

// ---------------------------------------------------------------------------
// 批次04：图像处理页四项（#20 强锐化 / #21 缓存下一张 / #22 缓存大小；
// #23 大图顶部对齐在浏览页但按本批口径一并纳入）进入设置时快照，
// 取消（含 Esc、✕）把配置值与运行态一起回到快照，保存才保留。
// ---------------------------------------------------------------------------

void SettingsDialog::captureImageProcLiveBaseline()
{
    // 取值走 Config getter（默认值只在 getter 里维护一份：锐化 false / 预读 true /
    // 缓存 300MB / 大图对齐 true），不在设置页再抄一套默认值。
    Config &cfg = Config::instance();
    m_imageProcLiveBaseline.clear();
    m_imageProcLiveBaseline.insert(QStringLiteral("imageproc/strong_sharpen"), cfg.strongSharpen());
    m_imageProcLiveBaseline.insert(QStringLiteral("imageproc/cache_image"), cfg.cacheNextImage());
    m_imageProcLiveBaseline.insert(QStringLiteral("imageproc/cache_size_mb"), cfg.cacheSizeMb());
    m_imageProcLiveBaseline.insert(QStringLiteral("imageproc/align_top_when_large"),
                                   cfg.alignTopWhenLarge());
    // #96：性能预算档位也是即时项（切档立即写盘）。不进基线的话，「切档 → 取消」
    // 会留下「档位保留、缓存值回滚」的半状态——档位建议值和数值框必须同进同退。
    m_imageProcLiveBaseline.insert(QStringLiteral("imageproc/perf_budget"), cfg.perfBudgetTier());
    m_cacheSizeApplied = cfg.cacheSizeMb();
}

void SettingsDialog::rollbackImageProcLiveBaseline()
{
    if (m_imageProcLiveBaseline.isEmpty())
        return;
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    Config &cfg = Config::instance();
    const auto currentOf = [&cfg](const QString &key) -> QVariant {
        if (key == QLatin1String("imageproc/strong_sharpen"))
            return cfg.strongSharpen();
        if (key == QLatin1String("imageproc/cache_image"))
            return cfg.cacheNextImage();
        if (key == QLatin1String("imageproc/cache_size_mb"))
            return cfg.cacheSizeMb();
        if (key == QLatin1String("imageproc/align_top_when_large"))
            return cfg.alignTopWhenLarge();
        if (key == QLatin1String("imageproc/perf_budget"))
            return cfg.perfBudgetTier();
        return QVariant();
    };
    QList<QPair<QString, QVariant>> revert;
    bool anyChanged = false;
    for (auto it = m_imageProcLiveBaseline.cbegin(); it != m_imageProcLiveBaseline.cend(); ++it) {
        const QString key = it.key();
        const QVariant base = it.value();
        if (currentOf(key) == base)
            continue;
        anyChanged = true;
        revert.append({ key, base });
        // 配置与运行态同源回滚：先把运行态按基线值下发（不写盘），再统一提交配置。
        if (host)
            host->applyLiveSetting(key, base, nullptr);
        // 页构建过才需要同步控件与幂等值（未构建的页下次按配置回显）。
        if (key == QLatin1String("imageproc/cache_size_mb")) {
            m_cacheSizeApplied = base.toInt();
            if (m_cacheSize) {
                const QSignalBlocker b(m_cacheSize);
                m_cacheSize->setValue(base.toInt());
            }
            continue;
        }
        if (key == QLatin1String("imageproc/perf_budget")) {
            // 档位回滚必须挡掉 currentIndexChanged：否则联动会把数值框再改成建议值，
            // 把刚回滚的缓存大小覆盖掉，半状态依旧。
            if (m_perfBudget) {
                const int idx = m_perfBudget->findData(base.toString());
                if (idx >= 0) {
                    const QSignalBlocker b(m_perfBudget);
                    m_perfBudget->setCurrentIndex(idx);
                }
            }
            continue;
        }
        for (LiveCheck &item : m_liveChecks) {
            if (key != QString::fromLatin1(item.key))
                continue;
            item.lastValue = base.toBool();
            const QSignalBlocker b(item.cb);
            item.cb->setChecked(item.inverted ? !base.toBool() : base.toBool());
            break;
        }
    }
    if (!revert.isEmpty())
        commitValues(revert);
    // 这批四项（强锐化 / 缓存下一张 / 缓存大小 / 性能预算）拆页后分居
    // 「渲染与画质」与「缓存与载入」两页：两页的状态行都要给回滚结论。
    if (anyChanged) {
        for (QLabel *note : { m_imageProcLiveNote, m_cacheLiveNote }) {
            if (!note)
                continue;
            note->setText(
                tr("已放弃本次改动：图像处理页即时项已回到进入设置时的状态。"));
            note->show();
        }
    }
}

void SettingsDialog::updateImageProcLiveNote(const QString &key, const QString &valueText)
{
    // 拆页后这几项分居「渲染与画质」（强锐化）与「缓存与载入」（缓存 / 预读）：
    // 状态行按控件归属定位，不再写死原图像处理页那一条。
    QString itemName;
    QLabel *note = nullptr;
    for (const LiveCheck &item : m_liveChecks) {
        if (key != QString::fromLatin1(item.key))
            continue;
        itemName = item.cb->accessibleName().isEmpty() ? item.cb->text()
                                                      : item.cb->accessibleName();
        note = noteForWidget(item.cb);
        break;
    }
    if (key == QLatin1String("imageproc/cache_size_mb")) {
        itemName = tr("缓存大小");
        note = noteForWidget(m_cacheSize);
    }
    if (itemName.isEmpty() || !note)
        return;
    QString runtime;
    if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
        runtime = host->imageProcLiveStateDump();
    note->setText(
        tr("「%1」已即时生效：%2 · 无需保存；按「取消」/ Esc 会回到进入设置时的状态。\n"
           "运行态：%3")
            .arg(itemName, valueText, runtime));
    note->show();
}

void SettingsDialog::applyCacheSizeLive(int mb)
{
    if (m_loading || !m_cacheSize)
        return;
    const int want = qBound(64, mb, 4096);
    if (want == m_cacheSizeApplied)   // 同值回设（含回滚 setValue）：幂等，不重复下发
        return;
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    QString error;
    if (!host)
        error = tr("未找到主窗口，无法下发运行态。");
    if (!host || !host->applyLiveSetting(QStringLiteral("imageproc/cache_size_mb"), want, &error)) {
        // 运行态没变 → 数值框退回上一次成功值；配置没写，不留半套状态。
        {
            const QSignalBlocker b(m_cacheSize);
            m_cacheSize->setValue(m_cacheSizeApplied);
        }
        if (host)
            host->applyLiveSetting(QStringLiteral("imageproc/cache_size_mb"),
                                   m_cacheSizeApplied, nullptr);
        QMessageBox::warning(this, tr("设置"),
                             tr("「%1」未能即时生效：%2\n已恢复原值，未写入配置。")
                                 .arg(tr("缓存大小"), error));
        return;
    }
    m_cacheSizeApplied = want;
    applyInstantValue(QStringLiteral("imageproc/cache_size_mb"), want);
    updateImageProcLiveNote(QStringLiteral("imageproc/cache_size_mb"),
                            tr("%1 MB").arg(want));
}

bool SettingsDialog::onAccepted()
{
    // —— 键盘冲突检测先于一切写盘：同一键位被两个启用的动作占用（或撞上
    // 固定动作、同一动作被重复指派）→ 高亮冲突行、提示占用者、整次保存拒绝 ——
    clearKeyConflicts();
    const QString conflictMsg = keyboardConflicts();
    if (!conflictMsg.isEmpty()) {
        // 不写盘、不关闭：用户的改动留在界面上，改完可再次保存成功（P0-1）。
        QMessageBox::warning(this, tr("设置"), conflictMsg);
        return false;
    }

    // 排队中的主题切换先落运行态（写盘经 applyInstantValue 同一入口）。
    flushPendingTheme();

    // —— 只提交实际变更的键：普通即时项在变更点已经落盘，这里不再整表重写。
    // 待保存项只有热键改绑；「启用」与「界面语言」都是即时项，不在这里重复写。 ——
    QList<QPair<QString, QVariant>> changes;
    QSettings &s = Config::instance().settings();
    for (const KeyRow &r : m_keyRows) {
        // 命令 ID 化（H1-7）：主键写 config/keyboard/<CMD>_keys（QStringList，
        // 支持多键：界面只编辑第一个，其余原样保留），并置 _keys_set 表示
        // 「用户已确认过绑定」。旧槽位 _key 同步镜像主键，供降级回退旧版本。
        const QString now = r.edit->keySequence().toString(QKeySequence::PortableText);
        if (now != m_keyBaseline.value(r.action) && !r.cmd.isEmpty()) {
            QStringList next;
            if (!now.isEmpty()) {
                next.append(now);
                const QStringList existing = Config::instance().commandKeys(r.cmd);
                for (int i = 1; i < existing.size(); ++i) {
                    next.append(existing.at(i));   // 第 2..N 个键不经界面编辑，保留
                }
            }
            changes.append({ QStringLiteral("keyboard/%1_keys_set").arg(r.cmd), true });
            changes.append({ QStringLiteral("keyboard/%1_keys").arg(r.cmd), next });
            changes.append({ QStringLiteral("keyboard/%1_key").arg(r.action), now });
        } else if (now != m_keyBaseline.value(r.action)) {
            // 命令映射缺失（理论上不会发生）：退回旧键行为，不留半套数据。
            changes.append({ QStringLiteral("keyboard/%1_key").arg(r.action), now });
        }
        // 批次13：保存后热键为空的行不能留下「启用」，否则下次启动是勾着却按不动
        // 的死项（applyShortcutConfig 拿不到键就跳过）。这里按最终键位自动清勾；
        // 命令 ID 化后启用真源是 config/keyboard/<CMD>_enabled，写错槽位等于没写。
        if (now.isEmpty() && r.cb->isChecked()) {
            changes.append({ QStringLiteral("keyboard/%1_enabled")
                                 .arg(r.cmd.isEmpty() ? r.action : r.cmd),
                             false });
        }
        // 动作固定；仅当历史改绑残留的旧值与目标动作不一致时才清理一次。
        const QString actionKey = QStringLiteral("keyboard/%1_action").arg(r.action);
        const QVariant storedAction = s.value(QStringLiteral("config/") + actionKey);
        if (storedAction.isValid() && storedAction.toString() != r.action)
            changes.append({ actionKey, r.action });
    }
    // 批次23 #87：界面语言是即时项（选中即已写盘），这里不再提交语言键。
    QString error;
    // 先重试此前 sync 失败的即时项：失败则不动草稿，避免「草稿已落盘、窗口还开着」。
    if (!flushPendingWrites(&error)) {
        warnSaveFailure(error);
        return false;
    }
    // 只提交实际变更的键：普通即时项在变更点已经落盘，这里不再整表重写。
    if (!changes.isEmpty() && !commitValues(changes, &error)) {
        warnSaveFailure(error);
        return false;
    }
    return true;
}

void SettingsDialog::onReset()
{
    const int r = QMessageBox::question(
        this, tr("设置"),
        tr("是否要初始化所有设置？\n"
           "所有页都会回到默认值，并立即写入配置（不能撤销）；"
           "只想重置当前页请用页头的「恢复本页默认」。"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (r != QMessageBox::Yes)
        return;
    // 恢复默认要覆盖所有页：延后构建的页尚未建控件，先补齐再回填，
    // 否则「重置后进某个没打开过的页，还是旧值」。
    ensureAllPagesBuilt();
    if (m_folderDebounce)
        m_folderDebounce->stop();
    m_pendingWrites.clear();
    QSettings &s = Config::instance().settings();
    s.beginGroup(QStringLiteral("config"));
    // 保留运行期窗口几何、会话及一次性迁移标记，只重置用户设置项。
    QList<QPair<QString, QVariant>> preserved;
    for (const QString &k : s.allKeys()) {
        if (k.startsWith(QLatin1String("win_"))
            || k.startsWith(QLatin1String("session_"))
            || k == QLatin1String("last_open_dir")
            || k.endsWith(QLatin1String("_migrated"))) {
            preserved.append({ k, s.value(k) });
        }
    }
    s.remove(QStringLiteral(""));
    for (const auto &kv : preserved)
        s.setValue(kv.first, kv.second);
    s.endGroup();
    m_forceSync = true;   // 直接改内存的批量变更，由关闭/后续写盘统一 sync
    loadFromConfig();
    resetDockRuntime();
    captureImgProcBaseline();
    capturePendingBaseline(0);

    // 恢复默认同样是「即时项立即生效」：配置已清成默认值，运行态按默认值重放；
    // 热键若与进入设置时不同，进入待保存计数（关闭时会询问）；界面语言已即时项，
    // 这里按默认值（跟随系统）真的切回去，不留在重置前的语言上。
    for (int i = 0; i < m_liveChecks.size(); ++i)
        applyLiveCheck(i, m_liveChecks[i].cb->isChecked());
    if (m_language)
        applyLanguageSelection();
    applyThemePreview();
    if (m_blurMaterial) {
        UiStyle::setBlurMaterial(m_blurMaterial->isChecked());
        refreshDialogStyle();
    }
    writeBridgeKeys();
    updatePendingNote();
    // 重置是即时操作：立即落盘，避免「点了取消又反悔」时仍把重置写进配置。
    QString error;
    if (!flushPendingWrites(&error))
        warnSaveFailure(error);
    // 热键表立即按默认键位重装，不等关闭设置。
    if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
        host->reapplyShortcuts();

    // 「背景」段的两个颜色钮已随第 18 期下线；其余直接读写 config 的控件
    // 均为绑定表/专项控件，loadFromConfig() 已覆盖。
}

// ---------------------------------------------------------------------------
// 页级「恢复本页默认」
// ---------------------------------------------------------------------------
void SettingsDialog::registerPageKey(const QString &key)
{
    if (key.isEmpty() || !m_buildPage)
        return;
    const int idx = m_pages.indexOf(m_buildPage);
    if (idx < 0)
        return;
    if (!m_pageKeys[idx].contains(key))
        m_pageKeys[idx] << key;
}

void SettingsDialog::onResetPage()
{
    resetPageToDefaults(m_stack ? m_stack->currentIndex() : -1);
}

void SettingsDialog::resetPageToDefaults(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    ensurePageBuilt(index);   // 懒加载页先建，保证 keys 已归集、控件可回填
    const QString title = m_pageTitles.value(index);
    QStringList keys = m_pageKeys.value(index);
    keys.removeDuplicates();
    if (keys.isEmpty()) {
        QMessageBox::information(this, tr("设置"),
                                 tr("「%1」页没有可恢复的默认设置。").arg(title));
        return;
    }
    if (QMessageBox::question(this, tr("设置"),
                              tr("是否把「%1」页恢复为默认设置？\n"
                                 "只重置这一页，其它页保持不动；会立即写入配置。")
                                  .arg(title),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes) {
        return;
    }

    if (m_folderDebounce)
        m_folderDebounce->stop();
    for (const QString &key : keys)
        m_pendingWrites.remove(key);
    QSettings &s = Config::instance().settings();
    // 只删本页登记的键：缺键即出厂默认，默认值由 Config 的读取口提供。
    // 迁移标记（*_migrated）不在任何页的键表里，因此不会被页级重置清掉。
    for (const QString &k : keys)
        s.remove(QStringLiteral("config/") + k);
    m_forceSync = true;   // 批量内存变更，下面统一 sync
    loadFromConfig();
    if (keys.contains(QStringLiteral("dock/buttons")))
        resetDockRuntime();
    captureImgProcBaseline();
    capturePendingBaseline(0);

    // 与全局重置同一条即时链路：运行态按默认值重放，再立即落盘。
    for (int i = 0; i < m_liveChecks.size(); ++i)
        applyLiveCheck(i, m_liveChecks[i].cb->isChecked());
    if (m_language)
        applyLanguageSelection();
    applyThemePreview();
    if (m_blurMaterial) {
        UiStyle::setBlurMaterial(m_blurMaterial->isChecked());
        refreshDialogStyle();
    }
    // 兼容桥只重建本页涉及的旧键（降级回退用），不调用全量 writeBridgeKeys：
    // 那会把其它页的插值键也凭空写成显式值，违背「只动本页」。
    if (keys.contains(QStringLiteral("mouse/wheel_up"))) {
        const bool zoom = Config::instance().wheelUpAction() == QLatin1String("zoom_in")
                          && Config::instance().wheelDownAction() == QLatin1String("zoom_out");
        s.setValue(QStringLiteral("config/wheel_zoom"), zoom);
    }
    if (keys.contains(QStringLiteral("mouse/btn_middle_drag"))) {
        const bool pan = Config::instance().middleDragAction() == QLatin1String("pan");
        s.setValue(QStringLiteral("config/middle_pan"), pan);
    }
    updatePendingNote();
    QString error;
    if (!flushPendingWrites(&error))
        warnSaveFailure(error);

    // 键盘页：恢复默认后立即重装热键表，不必等关闭设置。
    if (index == m_keyboardPageIndex) {
        if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
            host->reapplyShortcuts();
    }
}

// ===========================================================================
// 窗口铬件：圆角底 + 边框；标题栏拖拽
// ===========================================================================

void SettingsDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    if (m_centered)
        return;
    probeMark("shown", probeClock().nsecsElapsed() / 1000);
    m_centered = true;
    QWidget *host = parentWidget() ? parentWidget()->window() : nullptr;
    if (!host)
        return;
    const QRect g = host->frameGeometry();
    move(g.center() - QPoint(width() / 2, height() / 2));
}

void SettingsDialog::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    QPainterPath path;
    if (isMaximized()) {
        path.addRect(QRectF(rect()));
    } else {
        constexpr int radius = SettingsWindowGeometry::cornerRadius;
#ifdef Q_OS_WIN
        // 分层窗口的全透明像素会把按下直接交给背后的画布，根本收不到
        // WM_NCHITTEST。只在四角垫最低非零 alpha，让拖角不会误移图片。
        for (int x : {0, width() - radius})
            for (int y : {0, height() - radius})
                p.fillRect(x, y, radius, radius, QColor(0, 0, 0, 1));
#endif
        path.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    }
    p.fillPath(path, UiStyle::color(UiStyle::apple::windowBg()));
    p.save();
    p.setClipPath(path);
    const auto paintSurface = [this, &p](const QWidget *widget, const QColor &color) {
        if (widget)
            p.fillRect(QRect(widget->mapTo(this, QPoint()), widget->size()), color);
    };
    paintSurface(m_navRail, UiStyle::color(UiStyle::apple::sidebarBg()));
    paintSurface(findChild<QWidget *>(QStringLiteral("pageTopBar")),
                 UiStyle::isLight() ? QColor(245, 245, 247, 209) : QColor(30, 30, 32, 209));
    paintSurface(m_footer, UiStyle::color(UiStyle::pick("#232326", "#efeff3")));
    p.restore();
    if (!isMaximized()) {
        p.setPen(QPen(UiStyle::apple::lineStrongColor(), 1));
        p.drawPath(path);
    }
}

void SettingsDialog::mousePressEvent(QMouseEvent *event)
{
    // #110：没有独立标题栏，窗口顶 50px（侧栏品牌区 46 + 页头 50）整条都是拖动区。
    if (event->button() == Qt::LeftButton && event->position().y() < kTopBarH) {
        m_dragging = true;
        m_dragOffset = event->globalPosition().toPoint() - frameGeometry().topLeft();
        return;
    }
    QDialog::mousePressEvent(event);
}

void SettingsDialog::mouseMoveEvent(QMouseEvent *event)
{
    if (m_dragging && (event->buttons() & Qt::LeftButton)) {
        if (isMaximized()) {
            // 与 Windows 原生一致：最大化状态下拖标题栏先还原，再按光标在标题栏
            // 里的横向比例接管拖动，避免窗口「跳」到一边。
            const QRect normal = normalGeometry();
            const int normalW = normal.width() > 0 ? normal.width() : kDlgW;
            const qreal ratio = width() > 0 ? event->position().x() / qreal(width()) : 0.5;
            const QPoint g = event->globalPosition().toPoint();
            showNormal();
            move(g.x() - qRound(ratio * normalW), g.y() - kTopBarH / 2);
            m_dragOffset = g - frameGeometry().topLeft();
            finishResize();
            return;
        }
        move(event->globalPosition().toPoint() - m_dragOffset);
    }
    QDialog::mouseMoveEvent(event);
}

void SettingsDialog::mouseReleaseEvent(QMouseEvent *event)
{
    m_dragging = false;
    QDialog::mouseReleaseEvent(event);
}

void SettingsDialog::mouseDoubleClickEvent(QMouseEvent *event)
{
    // 无边框窗收不到 WM_NCLBUTTONDBLCLK，双击最大化/还原要自己判区域：
    // 标题栏整条 + 底栏（按钮 / 输入控件会自己吃掉事件，不会冒泡到这里）。
    if (event->button() == Qt::LeftButton) {
        const qreal y = event->position().y();
        const bool onTitle = y < kTopBarH;
        const bool onFooter = m_footer && y >= height() - m_footer->height();
        if (onTitle || onFooter) {
            toggleMaximized();
            event->accept();
            return;
        }
    }
    QDialog::mouseDoubleClickEvent(event);
}

bool SettingsDialog::nativeEvent(const QByteArray &eventType, void *message, qintptr *result)
{
    // 无边框窗口没有系统边框，靠 WM_NCHITTEST 把四边/四角交回系统处理：
    // 光标形状与拖动改大小都由 Windows 原生完成，Qt 只接收 WM_SIZE 重排布局。
    // 直边和圆角分开判断，其余仍走客户区，标题栏拖动不受影响。
    if (eventType == QByteArrayLiteral("windows_generic_MSG")) {
        auto *msg = static_cast<MSG *>(message);
        if (msg && msg->message == WM_GETMINMAXINFO) {
            MONITORINFO monitor{};
            monitor.cbSize = sizeof(monitor);
            if (GetMonitorInfo(MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
                auto *bounds = reinterpret_cast<MINMAXINFO *>(msg->lParam);
                const RECT area = monitor.rcWork;
                const qreal scale = devicePixelRatioF();
                const int minW = qRound(minimumWidth() * scale);
                const int minH = qRound(minimumHeight() * scale);
                bounds->ptMinTrackSize = {minW, minH};
                bounds->ptMaxTrackSize = {qMax(minW, int(area.right - area.left)),
                                          qMax(minH, int(area.bottom - area.top))};
                // 无边框窗的「最大化」默认按整块屏幕算，会盖住任务栏；这里
                // 把它钉到工作区（rcWork），并给出相对显示器的左上偏移。
                bounds->ptMaxPosition = {area.left - monitor.rcMonitor.left,
                                         area.top - monitor.rcMonitor.top};
                bounds->ptMaxSize = {area.right - area.left, area.bottom - area.top};
                *result = 0;
                return true;
            }
        }
        if (msg && msg->message == WM_NCHITTEST) {
            const int gx = static_cast<short>(msg->lParam & 0xffff);
            const int gy = static_cast<short>((msg->lParam >> 16) & 0xffff);
            POINT point{gx, gy};
            ScreenToClient(msg->hwnd, &point);
            const QPointF local = QPointF(point.x, point.y) / devicePixelRatioF();
            // 最大化后四边贴着工作区，若还返回缩放命中区，边缘会留一圈
            // 「可拖大小」光标，且拖边会先还原再改尺寸，手感很怪。
            if (IsZoomed(msg->hwnd)) {
                *result = HTCLIENT;
                return true;
            }
            const auto edges = SettingsWindowGeometry::resizeEdges(size(), local);
            const bool left = edges.testFlag(Qt::LeftEdge);
            const bool right = edges.testFlag(Qt::RightEdge);
            const bool top = edges.testFlag(Qt::TopEdge);
            const bool bottom = edges.testFlag(Qt::BottomEdge);
            int ht = 0;
            if (top && left)
                ht = HTTOPLEFT;
            else if (top && right)
                ht = HTTOPRIGHT;
            else if (bottom && left)
                ht = HTBOTTOMLEFT;
            else if (bottom && right)
                ht = HTBOTTOMRIGHT;
            else if (left)
                ht = HTLEFT;
            else if (right)
                ht = HTRIGHT;
            else if (top)
                ht = HTTOP;
            else if (bottom)
                ht = HTBOTTOM;
            if (ht != 0) {
                *result = ht;
                return true;
            }
        }
        // 拖动改尺寸的起止：只有系统进入尺寸调整循环（拖边/拖角）才算 live，
        // 程序化 resize 与最大化走 resizeEvent 的一次性重排。
        if (msg && msg->message == WM_ENTERSIZEMOVE) {
            m_liveResize = true;
        } else if (msg && msg->message == WM_EXITSIZEMOVE) {
            m_liveResize = false;
            // 松手立刻补全，不等 200ms 兜底定时器。
            QTimer::singleShot(0, this, &SettingsDialog::finishResize);
        }
    }
    return QDialog::nativeEvent(eventType, message, result);
}

void SettingsDialog::keyPressEvent(QKeyEvent *event)
{
    // 搜索框内 Esc 先清搜索；Enter 不做「保存设置」。
    if (event->key() == Qt::Key_Escape && m_appMenuPage && m_appMenuPage->isVisible()) {
        auto *find = m_appMenuPage->findChild<QLineEdit *>(QStringLiteral("appMenuFind"));
        if (find && !find->text().isEmpty()) {
            find->clear();
            event->accept();
            return;
        }
    }
    if (m_search && m_search->hasFocus()
        && event->key() == Qt::Key_Escape && !m_search->text().isEmpty()) {
        m_search->clear();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        QWidget *f = focusWidget();
        // 输入类控件里回车属于控件自身（选择下拉项 / 结束键位录制 / 编辑框提交），
        // 不能顺带保存并关窗。
        if (qobject_cast<QLineEdit *>(f) || qobject_cast<QAbstractSpinBox *>(f)
            || qobject_cast<QComboBox *>(f) || qobject_cast<QKeySequenceEdit *>(f)
            || (f && qobject_cast<QKeySequenceEdit *>(f->parentWidget()))) {
            return;
        }
        accept();   // 与保存按钮同一条校验路径，冲突时不关闭窗口（P0-1）
        return;
    }
    QDialog::keyPressEvent(event); // ESC -> reject() -> 待保存询问
}

void SettingsDialog::accept()
{
    // 唯一的「保存并关闭」入口：按钮、Enter/Return、默认按钮都汇到这里。
    // 校验（键盘冲突）或写盘未通过时不调基类，窗口保持打开。
    if (!onAccepted())
        return;
    QDialog::accept();
}

void SettingsDialog::reject()
{
    // 同一次退出里，MainWindow::closeEvent 会显式调一次 reject()，Qt 关主窗口时
    // 也可能向非模态子对话框再发一次关闭。没有这层守卫会连弹两次「保存更改？」。
    if (m_prompting)
        return;
    // 关闭语义（2026-11-07，2026-11-20 批次03 修订）：普通设置已即时写盘，关闭即保留；
    // 例外是浏览页四项（缩放记忆 / 文件名浮层 / 动画帧号 / 悬浮提示）——它们按
    // 派单 §2.4 要求取消即回滚，配置与运行态一起回到进入设置时的状态。
    // 只有热键改绑是待保存项（界面语言自批次23 起改为即时项，关闭不再询问）。
    flushPendingTheme();   // 排队中的主题切换先落运行态并写盘，再决定关闭方式
    const QStringList names = pendingChangeNames();
    if (names.isEmpty()) {
        // 直接关闭：同样要确认写盘成功，不能「看着关了、其实没落盘」。
        QString error;
        if (!flushPendingWrites(&error)) {
            warnSaveFailure(error);
            return;   // 留在设置页，允许稍后重试
        }
        rollbackBrowseLiveBaseline();   // 批次03：取消 / Esc / ✕ 三链路同口径回滚
        rollbackImageProcLiveBaseline();   // 批次04：图像处理四项同口径
        rollbackImgProcBaseline();      // 批次05：图像处理五项同口径回滚（底栏两项关闭即保留）
        QDialog::reject();
        return;
    }

    QMessageBox box(this);
    box.setWindowTitle(tr("保存更改？"));
    // 2026-11-22 第 4 批（弹窗统一）：这是全项目唯一手工构造的确认框。
    // 图标换成 Warning（「有未保存草稿」是提醒不是提问，也不再出现蓝色问号）；
    // 三个按钮给语义 objectName：主操作中性描边、丢弃草稿用危险色文字、
    // 继续编辑保持中性——顺序沿用 Windows 习惯（保存 / 不保存 / 继续编辑）。
    box.setIcon(QMessageBox::Warning);
    box.setText(tr("有 %1 项更改尚未保存。").arg(names.size()));
    QStringList shown = names.mid(0, 4);
    if (names.size() > shown.size())
        shown << tr("等 %1 项").arg(names.size());
    box.setInformativeText(tr("待保存：%1\n\n"
                             "「不保存」只放弃这些草稿；浏览页与图像处理/外观页的即时项"
                             "（缩放记忆 / 文件名浮层 / 动画帧号 / 悬浮提示 / 强锐化 / "
                             "缓存下一张 / 缓存大小 / 大图顶部对齐 / 插值 / 快帧策略 / "
                             "翻页效果 / GIF 底色 / 画布背景）会回到进入设置时的状态，"
                             "其余即时设置保留。")
                               .arg(shown.join(QStringLiteral("、"))));
    auto *saveBtn = box.addButton(tr("保存并关闭"), QMessageBox::AcceptRole);
    auto *discardBtn = box.addButton(tr("不保存"), QMessageBox::DestructiveRole);
    auto *keepBtn = box.addButton(tr("继续编辑"), QMessageBox::RejectRole);
    saveBtn->setObjectName(QStringLiteral("dlgPrimary"));
    discardBtn->setObjectName(QStringLiteral("dlgDanger"));
    keepBtn->setObjectName(QStringLiteral("dlgNeutral"));
    box.setStyleSheet(QStringLiteral(
        // 设置窗自己是透明外壳（QDialog{background:transparent}），子对话框会继承这条
        // 规则变成全透明；这里给确认框自己补一张不透明底，观感与设置窗正文同色。
        "QMessageBox { background: %1; }"
        "QPushButton#dlgPrimary { border-color: %2; }"
        "QPushButton#dlgDanger { color: %3; border-color: transparent; }"
        "QPushButton#dlgNeutral { border-color: transparent; }")
        .arg(QLatin1String(UiStyle::fluent::contentBg()),
             QLatin1String(UiStyle::fluent::focus()),
             QLatin1String(UiStyle::fluent::error())));
    box.setDefaultButton(saveBtn);
    box.setEscapeButton(keepBtn);
    m_prompting = true;
    box.exec();
    m_prompting = false;

    if (box.clickedButton() == saveBtn) {
        accept();   // 冲突 / 写盘失败时 accept 内部已拦截，窗口保持打开
        return;
    }
    if (box.clickedButton() && box.clickedButton() != keepBtn) {
        // 不保存：丢弃热键草稿，浏览页四项回滚；其余已即时项（含界面语言）保留。
        QString error;
        if (!flushPendingWrites(&error)) {
            warnSaveFailure(error);
            return;   // 留在设置页，允许稍后重试
        }
        rollbackBrowseLiveBaseline();   // 批次03：与 Esc / ✕ 同一口径
        rollbackImageProcLiveBaseline();   // 批次04：与 Esc / ✕ 同一口径
        rollbackImgProcBaseline();      // 批次05：与 Esc / ✕ 同一口径
        QDialog::reject();   // 丢弃待保存草稿
    }
}
