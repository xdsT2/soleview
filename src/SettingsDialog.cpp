#include "PopupComboBox.h"
#include "SettingsDialog.h"

#include "AppMenuPreview.h"
#include "Chrome.h"
#include "CommandCatalog.h"
#include "DecodeService.h"
#include "DockLayout.h"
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

// #110 查看器右键菜单布局：从配置读取顺序 + 父级覆盖，并把旧 promoted_actions
// 兼容补成 parent=main。设置页大纲与右侧预览共用这一份归一化结果。
AppMenu::Layout appMenuLayoutFromConfig()
{
    QSettings &s = Config::instance().settings();
    const QVariant orderStored =
        s.value(QStringLiteral("config/appmenu/layout_order"));
    const QString orderText =
        orderStored.metaType().id() == QMetaType::QStringList
            ? orderStored.toStringList().join(QLatin1Char('|'))
            : orderStored.toString();
    const QString parentText =
        s.value(QStringLiteral("config/appmenu/layout_parent")).toString();
    return AppMenu::parseLayout(orderText, parentText,
                                Config::instance().appMenuPromotedActions());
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
constexpr int kNavW = 232;         // 原型 .ap-shell grid-template-columns: 232px（窄窗 196）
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
constexpr int kPageRowHSingle = 44;  // 单行设置
constexpr int kPageCtlW = 190;

// —— 「设置 › 一般」v2 母版专用尺寸 ——
// 标准 1068×784：卡片列居中最大 660（原型 .ap-col max-width 660）、组间距 18、
// 行高按内容撑开、导航行 32 / 行距 1、控件高 28。
// 窄窗 900×660：左栏 196、导航行 30、组间距 12、行高 38。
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
constexpr int kGenCompactNavW = 196;   // 原型 @media (max-width: 960px) 196px
constexpr int kGenCompactNavRowH = 30;
constexpr int kGenCompactNavSpacing = 1;
constexpr int kGenCompactFooterH = 46;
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


#include "SettingsDialogWidgets.h"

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
// 动作选项总表（键盘页 / 鼠标页共用）。value 存 config key。
// ---------------------------------------------------------------------------

// 到达首尾行为选项

// 语言下拉：跟随系统 + 全部 8 种界面语言。
// 多语言补齐派单（2026-11-15）：三批补齐后全部语言完整可用
// （737 条界面串全覆盖，菜单项与 .qm 一一对应）。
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

// 把 QSS 里的 @Token@ 占位符换成 UiStyle 常量：界面代码里不再出现裸色值。
QString withColorTokens(QString qss)
{
    // 令牌值按当前主题出深/浅两套（UiStyle::pick）；浅色值 2026-11-04 首版，
    // 以 Win11 浅色控件为基准，后续按实截图微调。
    static const struct {
        const char *key;
        const char *(*fn)();
    } tokens[] = {
        { "@DialogBg@",        []{ return UiStyle::pick("#232427", "#f2f3f5"); } },
        { "@GroupBg@",         []{ return UiStyle::pick("#222427", "#ffffff"); } },
        { "@Line@",            []{ return UiStyle::pick("rgba(255,255,255,0.085)", "rgba(0,0,0,0.085)"); } },
        { "@HeadBg@",          []{ return UiStyle::pick("#292b2f", "#e8e9eb"); } },
        { "@HeadText@",        []{ return UiStyle::pick("#9ca2aa", "#5f6368"); } },
        { "@Body@",            []{ return UiStyle::pick("#d5d7da", "#202124"); } },
        { "@Field@",           []{ return UiStyle::pick("#2d2f34", "#ffffff"); } },
        { "@FieldText@",       []{ return UiStyle::pick("#e0e2e4", "#1b1b1b"); } },
        { "@Border@",          []{ return UiStyle::pick("#787878", "#8a8a8a"); } },
        { "@BorderHover@",     []{ return UiStyle::pick("#686d75", "#6b6b6b"); } },
        { "@Accent@",          []{ return UiStyle::pick("#55c0f0", "#1689bd"); } },
        { "@DisabledTextSoft@",[]{ return UiStyle::pick("#6b7078", "#a0a0a0"); } },
        { "@DisabledBorder@",  []{ return UiStyle::pick("#3a3c40", "#d0d0d0"); } },
        { "@DisabledBg@",      []{ return UiStyle::pick("#26282b", "#f0f0f0"); } },
        { "@HintText@",        []{ return UiStyle::pick("#9aa0a6", "#6b7075"); } },
        { "@DisabledText@",    []{ return UiStyle::pick("#6f747a", "#a0a0a0"); } },
        { "@PureWhite@",       []{ return UiStyle::pick("#ffffff", "#101113"); } },
        { "@DangerBg@",        []{ return UiStyle::pick("rgba(196,43,28,0.20)", "rgba(196,43,28,0.12)"); } },
        { "@SetGroupBg@",      []{ return UiStyle::apple::panelBg(); } },
        { "@SetGroupLine@",    []{ return UiStyle::apple::line(); } },
        { "@RowHover@",        []{ return UiStyle::apple::hoverBg(); } },
        { "@RowTag@",          []{ return UiStyle::setRowTag(); } },
        // #110 Apple HIG：设置页语义角色整体换到 UiStyle::apple（只影响设置窗，
        // 其它对话框仍走 UiStyle::resolveQss 的 fluent 取值）。
        { "@GenTitleBg@",      []{ return UiStyle::apple::sidebarBg(); } },
        { "@GenNavBg@",        []{ return UiStyle::apple::sidebarBg(); } },
        { "@OutlineBg@",       []{ return UiStyle::apple::panelBg(); } },
        { "@OutlineHeader@",   []{ return UiStyle::apple::panelSub(); } },
        { "@OutlineDisabled@", []{ return UiStyle::apple::dim(); } },
        { "@GenContentBg@",    []{ return UiStyle::apple::windowBg(); } },
        { "@GenCardBg@",       []{ return UiStyle::apple::panelBg(); } },
        { "@GenCardLine@",     []{ return UiStyle::apple::line(); } },
        { "@GenRowLine@",      []{ return UiStyle::apple::line(); } },
        { "@GenFrameLine@",    []{ return UiStyle::apple::lineStrong(); } },
        { "@GenFooterLine@",   []{ return UiStyle::apple::line(); } },
        { "@GenText@",         []{ return UiStyle::apple::text(); } },
        { "@GenDesc@",         []{ return UiStyle::apple::muted(); } },
        { "@GenLink@",         []{ return UiStyle::apple::link(); } },
        { "@GenAccent@",       []{ return UiStyle::apple::accent(); } },
        { "@GenAccentSoft@",   []{ return UiStyle::apple::accentSoft(); } },
        { "@GenOnAccent@",     []{ return UiStyle::apple::accentOn(); } },
        { "@GenNavSel@",       []{ return UiStyle::apple::accent(); } },
        { "@GenNavCapsule@",   []{ return UiStyle::apple::navCapsule(); } },
        { "@ComboPressed@",    []{ return UiStyle::apple::pressedBg(); } },
        { "@GenPressed@",     []{ return UiStyle::apple::pressedBg(); } },
        { "@GenHover@",        []{ return UiStyle::apple::hoverBg(); } },
        { "@fbHover@",         []{ return UiStyle::apple::hoverBg(); } },
        { "@fbPress@",         []{ return UiStyle::apple::pressedBg(); } },
        { "@GenCtrlBg@",       []{ return UiStyle::apple::fieldBg(); } },
        { "@GenCtrlLine@",     []{ return UiStyle::apple::line(); } },
        { "@GenDisabled@",     []{ return UiStyle::apple::disabled(); } },
        { "@GenStatusOk@",     []{ return UiStyle::apple::ok(); } },
        { "@GenStatusWarn@",   []{ return UiStyle::apple::warn(); } },
        { "@GenError@",        []{ return UiStyle::apple::danger(); } },
        { "@GenDangerBg@",     []{ return UiStyle::pick("#4a2422", "#fdecec"); } },
        { "@GenDangerLine@",   []{ return UiStyle::pick("#6b3230", "#f3c9c7"); } },
        { "@GenDangerIconText@", []{ return UiStyle::pick("#1a1b1d", "#ffffff"); } },
        { "@GenMenuBg@",       []{ return UiStyle::apple::menuBg(); } },
        { "@GenMenuBorder@",   []{ return UiStyle::apple::menuBorder(); } },
        { "@GenKeycap@",       []{ return UiStyle::apple::keycap(); } },
        { "@GenTrack@",        []{ return UiStyle::apple::track(); } },
        // #110 页头 / 底栏 / 按钮三件套（原型 --ap-topbar / --ap-footer / --ap-btn-*）。
        { "@ApBtnBg@",         []{ return UiStyle::pick("rgba(255,255,255,0.095)", "#ffffff"); } },
        { "@ApBtnHover@",      []{ return UiStyle::pick("rgba(255,255,255,0.145)", "#f2f2f7"); } },
        { "@ApBtnLine@",       []{ return UiStyle::pick("rgba(255,255,255,0.12)", "rgba(0,0,0,0.12)"); } },
        { "@ApAccentHover@",   []{ return UiStyle::pick("#409cff", "#0066d6"); } },
        { "@ApFieldLine@",     []{ return UiStyle::pick("rgba(255,255,255,0.11)", "rgba(0,0,0,0.09)"); } },
    };
    for (const auto &t : tokens)
        qss.replace(QLatin1String(t.key), QLatin1String(t.fn()));
    return qss;
}

// 追加的几何/局部样式：只用 UiStyle 令牌，不引入新色板。
QString extraQss()
{
    return withColorTokens(QStringLiteral(R"(
QDialog { background: transparent; }
/* #110：没有独立标题栏，窗口上两角由侧栏（左上）与页头（右上）各收一个圆角。 */
QFrame#navRail { border-top-left-radius: 10px; }
QFrame#pageTopBar { border-top-right-radius: 10px; }
QFrame#dlgFooter { border-bottom-left-radius: 10px; border-bottom-right-radius: 10px; }

QFrame#formatGroup { background: @GroupBg@; border: 1px solid @Line@;
    border-radius: 7px; }
/* 设置页分组卡片（2026-11-07 排版统一）：低对比组底 + 1px 描边，行与行之间
   用同色 1px 分隔；整行悬停只提亮背景，不改控件尺寸。 */
QFrame#setGroup { background: @SetGroupBg@; border: 1px solid @SetGroupLine@;
    border-radius: 7px; }
QWidget#settingRow { background: transparent; }
QWidget#settingRow:hover { background: @RowHover@; border-radius: 6px; }
QWidget#rowControls { background: transparent; }
QFrame#rowLine { background: @SetGroupLine@; border: 0; max-height: 1px; }
QLabel#rowDesc { color: @HintText@; font-size: 11px; }
QLabel#rowTag { color: @RowTag@; font-size: 11px; }
QLabel#rowUnit { color: @HintText@; font-size: 11px; }
QLabel#setNote { color: @HintText@; font-size: 11px; }
QLabel#navEmpty { color: @HintText@; font-size: 11px; padding: 2px 2px 6px 2px; }
QFrame#keyTable { border: 1px solid @Line@; border-radius: 7px; }
QWidget#keyHead { background: @HeadBg@; }
QLabel#keyHeadCell { color: @HeadText@; font-size: 11px; }
QLabel#pageHint { color: @HintText@; font-size: 11px; }

QPushButton#miniBtn { min-height: 18px; max-height: 22px; padding: 0 9px; font-size: 10px;
    border-radius: 5px; }
/* 颜色按钮（ColorPickButton）已随第 18 期「背景段下线」删除，QSS 一并清掉 */
/* 键盘页「操作」列：只读动作名（原 flatCombo 可改绑，2026-11-04 锁死为标签） */
QLabel#keyAction { color: @Body@; font-size: 12px; }
/* 键盘页整行悬停（2026-11-09）：与一般页 settingRow 对齐，只提亮行底，
   不改行高/内边距。冲突行必须保持危险底色——`#keyRow:hover` 与
   `#keyRow[conflict="true"]` 特异性相同（id+伪类 / id+属性），冲突规则必须排在其后。 */
QWidget#keyRow { background: transparent; }
QWidget#keyRow:hover { background: @RowHover@; }
QWidget#keyRow[conflict="true"], QWidget#keyRow[conflict="true"]:hover {
    background: transparent; }

QLabel#valueText { color: @Body@; font-size: 11px; }

/* 键盘页热键编辑器（批次 D1 / 2026-11-06 下沿修复）：
   QKeySequenceEdit 是纯 QWidget 容器，自身不绘制 QSS 背景与边框——实际可见的
   底座/描边来自内部 QLineEdit。内部编辑框继承全局 QLineEdit 的 min-height:26px，
   在 26px 高的容器里被裁掉底部 1px 描边（用户图里从 Ctrl+O 到 Del 下边框全消失）。
   改法：容器透明无边框，底座/描边/悬停/焦点全部落到内部 QLineEdit，并解除
   min-height，让四边框完整落在容器内。焦点态由内部 QLineEdit:focus 提供。 */
QKeySequenceEdit { background: transparent; border: 0; padding: 0; }
QKeySequenceEdit QLineEdit { background: @Field@; color: @FieldText@;
    border: 1px solid @Border@; border-radius: 5px; font-size: 11px;
    padding: 0 6px; min-height: 0; }
QKeySequenceEdit QLineEdit:hover { border-color: @BorderHover@; }
QKeySequenceEdit QLineEdit:disabled { color: @DisabledTextSoft@;
    border-color: @DisabledBorder@; background: @DisabledBg@; }

/* 键盘页冲突态由 v2 段按键帽/文字表达，不再整行染色（2026-11-11 修订） */

/* 置灰（尚未实现）项的统一不可用态：文字压暗、底座与边框退到背景层，
   与可交互项一眼可分。UiStyle::dialogQss() 只给了 indicator:disabled，
   没有文字色，直接 setEnabled(false) 时文字仍与正常项同亮度、看不出差别，
   所以这里补一套。设置页底色由 paintEvent 固定为 DialogBg，DisabledText
   对比度约 3.3:1（满足禁用态 ≥3:1），可读且明确「不可点」。 */
QCheckBox:disabled { color: @DisabledText@; }
QLabel:disabled { color: @DisabledText@; }
/* 主题区「浅色模式」整行灰显：rowLabel / hint 是 id 选择器，特异性高于
   QLabel:disabled，必须显式补 id+pseudo，否则 setEnabled(false) 后文字亮度不变。 */
QLabel#rowLabel:disabled, QLabel#rowDesc:disabled,
QLabel#hint:disabled { color: @DisabledText@; }
QComboBox:disabled { color: @DisabledText@; background: @DisabledBg@; border-color: @DisabledBorder@; }
/* 下拉六态（SET-04 阶段 C）：底座/悬停/按下/焦点/展开列表全部走主题令牌。
   QComboBox:pressed 在部分平台不触发，另用 :open 覆盖弹层打开时的按下观感；
   焦点态用强调色描边，键盘 Tab 进入时可见，不加额外光晕避免改变控件尺寸。 */
QComboBox { background: @Field@; color: @FieldText@; border: 1px solid @Border@; }
QComboBox:hover { border-color: @BorderHover@; }
QComboBox:pressed, QComboBox:open { background: @HeadBg@; border-color: @Accent@; }
QComboBox:focus { border-color: @Accent@; }
QComboBox QAbstractItemView { background: @GroupBg@; color: @FieldText@;
    border: 1px solid @Line@; border-radius: 6px; padding: 4px;
    outline: 0; selection-background-color: @HeadBg@; selection-color: @FieldText@; }
QComboBox QAbstractItemView::item { min-height: 24px; padding: 0 8px; }
QComboBox QAbstractItemView::item:hover { background: @HeadBg@; }
QComboBox QAbstractItemView::item:selected { background: @HeadBg@; color: @FieldText@; }
QComboBox QAbstractItemView::item:disabled { color: @DisabledText@; }
/* 数值框（2026-11-07）：与下拉框同一套深浅主题边界与焦点样式。浅色主题
   此前只有全局 appQss（无 QSpinBox 规则）导致「只剩一条底线」，这里补齐。 */
QSpinBox { background: @Field@; color: @FieldText@; border: 1px solid @Border@;
    border-radius: 5px; padding: 0 6px; font-size: 12px; min-height: 26px; }
QSpinBox:hover { border-color: @BorderHover@; }
QSpinBox:focus { border-color: @Accent@; }
QSpinBox:disabled { color: @DisabledText@; background: @DisabledBg@; border-color: @DisabledBorder@; }
QLineEdit:disabled { color: @DisabledText@; background: @DisabledBg@; border-color: @DisabledBorder@; }
QPushButton:disabled { color: @DisabledText@; border-color: @DisabledBorder@; background: @HeadBg@; }

/* ===== 一般 / 键盘 两页样板（2026-11-09）=================================
   用属性选择器与 #keyTable / #keyLegend 后代限定，只作用于这两页；
   其余九页、菜单和弹窗不套用。色值一律走上面的 @Token@，不在此另造。 */
/* 一般页：分组标题提级为独立层级（页标题 21px → 说明 12px → 分组标题 13px/600） */
QLabel#sectionTitle[variant="page"] { font-size: 13px; font-weight: 600;
    color: @Body@; padding-bottom: 2px; }
/* 键盘页：表头与行区分层；三列表头加重，下边线用组卡片同色 1px */
QWidget#keyHead { border-bottom: 1px solid @SetGroupLine@; }
QLabel#keyHeadCell { font-size: 11px; font-weight: 600; color: @HeadText@; }
/* 状态图例：默认（鼠标移开）画面里就能读出热键框四种状态的含义 */
QWidget#keyLegend { background: transparent; }
QLabel#keyLegendChip { font-size: 10px; padding: 2px 8px; border-radius: 4px;
    background: @Field@; color: @FieldText@; border: 1px solid @Border@; }
QLabel#keyLegendChip[state="empty"] { background: transparent;
    color: @HintText@; border-style: dashed; }
QLabel#keyLegendChip[state="editing"] { color: @Accent@; border-color: @Accent@; }
QLabel#keyLegendChip[state="conflict"] { background: @DangerBg@;
    border-color: @DangerBg@; color: @Body@; }
/* 热键输入框：未设置用虚线 + 提示色；正在录入用强调色文字（不改边框宽度，
   避免 26px 容器里再次出现裁边）；冲突由整行 [conflict] 级联，压过前两态。 */
QKeySequenceEdit[state="empty"] QLineEdit { border-style: dashed; color: @HintText@; }
QKeySequenceEdit[state="editing"] QLineEdit { color: @Accent@; border-color: @Accent@; }
QWidget#keyRow[conflict="true"] QKeySequenceEdit QLineEdit {
    background: @Field@; border-color: @DangerBg@; color: @FieldText@; }

/* ===== 设置 › 一般 v2 母版定稿（2026-11-11）============================
   唯一基准：SoleView-一般页-母版定稿/{dark,light,compact}-v2.png +
   颜色与尺寸标注.md。上一版蓝灰色板（#24262B 系 / #83BBFF / 蓝色开关）
   已作废，这里不保留任何旧值。外壳规则只覆盖设置对话框内具名对象；
   一般页规则一律带 [fluent="v2"]。色值全部走 @Gen*@ 令牌。 */
/* —— 外壳（#110 定稿原型取值）—— */
QWidget#navRail { background: transparent; }
QFrame#navDivider { background: @GenCardLine@; border: 0; }
/* 导航/正文之间的 1px 占位：与导航栏同色，等于没有竖线。 */
QFrame#navRailSeam { background: @GenCardLine@; border: 0; }
QWidget#contentPane { background: transparent; }
/* 页头（原型 .ap-topbar）：50px + 底边 1px 发丝线；标题 16px/650 左对齐。 */
QWidget#pageTopBar { background: transparent; border-bottom: 1px solid @GenCardLine@; }
QLabel#pageTitle { font-size: 16px; font-weight: 650; color: @GenText@; }
/* 页头 ✕（原型 .ap-win-close-btn）：28×28、圆角 7、透明底、悬停转红底白字。 */
QPushButton#topCloseBtn { background: transparent; border: 0; border-radius: 7px;
    color: @GenDesc@; font-size: 13px; padding: 0; }
QPushButton#topCloseBtn:hover { background: @GenError@; color: #ffffff; }
/* 侧栏顶品牌区（原型 .ap-brand-mini）：12.5px/600。 */
QLabel#navBrandText { color: @GenText@; font-size: 13px; font-weight: 600; }
QWidget#dlgFooter { background: transparent; border-top: 1px solid @GenFooterLine@; }
QLabel#footerNote { color: @GenDesc@; font-size: 11.5px; }
/* 原型 .ap-footer-note.dirty：有未保存热键改绑 / 冲突时转琥珀色 500。 */
QLabel#footerNote[dirty="true"] { color: @GenStatusWarn@; font-weight: 500; }
/* 高度：QSS 的 min/max-height 算的是内容盒，外面还有 1px 上下边框，所以这里写
   28 才等于 30 的总高。也不能只靠 setFixedHeight：样式每次重装都会按 QSS 重新
   定高，裸固定值会被顶掉。 */
QLineEdit#navSearch { background: @GenCtrlBg@; color: @GenText@;
    border: 1px solid @ApFieldLine@; border-radius: 8px;
    min-height: 28px; max-height: 28px; padding: 0 8px 0 9px; font-size: 12.5px; }
QLineEdit#navSearch[kbFocus="true"]:focus { border: 2px solid @GenAccent@; padding: 0 7px 0 8px; }

/* 13 项导航：定稿「苹果极简线标」——单色细线图标 + 柔和圆角胶囊选中态，
   选中项图标高亮为主题蓝，不画彩色方块底板、不画 Win11 左侧竖条。 */
/* 行高由 setFixedHeight(kGenNavRowH / kGenCompactNavRowH) 独占：这里不能再写
   min-height，否则主题重装样式（refreshDialogStyle）时 QSS 的最小高会在
   1px 边框之外再撑 2px，导航行 36→38、整套左栏跟着变高（浅/深色切换可见）。 */
QPushButton#navItem { background: transparent; border: 1px solid transparent;
    border-radius: 7px; color: @GenText@; font-size: 13px; text-align: left;
    padding: 0 9px; min-height: 0; }
QPushButton#navItem:hover { background: @GenHover@; }
QPushButton#navItem:checked { background: @GenNavCapsule@; color: @GenText@; border: 1px solid transparent;
    font-weight: 600; }
QPushButton#navItem[kbFocus="true"]:focus { border: 2px solid @GenAccent@; padding: 0 9px; }
QPushButton#navItem:disabled { color: @GenDisabled@; }
/* 5 组之间：10px 留白 + 正中一条 1px 发丝线（左右各内缩 10px），原型 .ap-nav-gap */
QFrame#navGroupGap { background: @GenCardLine@; border: 0;
    margin: 4px 10px 5px 10px; }

QLineEdit#appMenuFind {
    background: @GenCtrlBg@; color: @GenText@;
    border: 1px solid @GenCtrlLine@; border-radius: 8px;
    min-height: 28px; max-height: 28px; padding: 0 9px; font-size: 12.5px;
}
QLineEdit#appMenuFind[kbFocus="true"]:focus {
    border: 2px solid @GenAccent@; padding: 0 8px; min-height: 26px; max-height: 26px;
}
/* #110 吸顶快捷栏：计数元信息 / 候选药丸（原型 .ap-ctx-meta / .ap-row-act-pill） */
QLabel#appMenuQuickMeta { color: @GenDesc@; font-size: 11px; background: transparent; }
QPushButton#quickPalettePill {
    background: @GenCtrlBg@; color: @GenText@; border: 1px solid @GenCtrlLine@;
    border-radius: 6px; padding: 0 8px; font-size: 11.5px; }
QPushButton#quickPalettePill:hover { background: @GenHover@; }
QPushButton#quickPalettePill:pressed { background: @GenPressed@; }
QPushButton#quickPalettePill:disabled { color: @GenDisabled@; background: transparent; }
QPushButton#btnResetAppMenu, QPushButton#btnResetPage {
    background: @GenCtrlBg@; color: @GenText@; border: 1px solid @GenCtrlLine@;
    border-radius: 7px; padding: 0 10px; font-size: 12px;
}
QPushButton#btnResetAppMenu:hover, QPushButton#btnResetPage:hover { background: @GenHover@; }
QPushButton#btnResetAppMenu[kbFocus="true"]:focus,
QPushButton#btnResetPage[kbFocus="true"]:focus { border: 2px solid @GenAccent@; }
QFrame#appMenuSurface {
    background: transparent; border: 0;
}
QFrame#appMenuQuickCard { background: @GenCardBg@; border: 1px solid @GenCardLine@; border-radius: 10px; }
QFrame#appMenuQuickInner { background: transparent; border: 0; }
QLabel#appMenuQuickTitle { color: @GenText@; font-size: 12px; font-weight: 600; }
QPushButton#appMenuMainDrop { color: @GenText@; background: @GenCardBg@; border: 1px solid @GenCardLine@;
    border-radius: 9px; padding: 0 13px; font-size: 12px; font-weight: 600; text-align: left; }
QPushButton#appMenuMainDrop:checked { border-bottom-left-radius: 0; border-bottom-right-radius: 0; }
QPushButton#appMenuMainDrop:hover { background: @GenHover@; }
QPushButton#appMenuMainDrop[dropActive="true"] { color: @GenAccent@; border-color: @GenAccent@; }
QLabel#appMenuDescription[quickBadge="true"] { color: @GenAccent@; background: @GenHover@;
    border-radius: 7px; padding: 0 5px; }
QWidget#appMenuPreviewColumn { background: @GenNavBg@; border-left: 1px solid @GenCardLine@; }
QWidget#appMenuColumnHeader {
    background: @OutlineHeader@; border-bottom: 1px solid @GenCardLine@;
    min-height: 30px; max-height: 30px; border-top-left-radius: 8px; border-top-right-radius: 8px;
}
QWidget#appMenuColumnHeader QLabel { color: @GenDesc@; font-size: 12px; font-weight: 600; }
QScrollArea#appMenuScroll, QScrollArea#appMenuScroll QWidget#qt_scrollarea_viewport {
    background: transparent; border: 0;
}
QScrollArea#appMenuScroll QScrollBar:vertical { width: 10px; margin: 4px 2px; }
QScrollArea#appMenuScroll QScrollBar::handle:vertical {
    background: @OutlineDisabled@; border-radius: 2px; margin: 0 3px;
}
QScrollArea#appMenuScroll QScrollBar::handle:vertical:disabled { background: transparent; }
/* 稳定滚动条占位：#110 起每页滚动条常驻（见 addPage），内容不满一屏时把
   handle 画成全透明，只保留占位宽度，不出现一条灰条压着右边缘。 */
QScrollArea QScrollBar:vertical { background: transparent; width: 6px; margin: 2px 0; }
QScrollArea QScrollBar::handle:vertical { background: @GenCardLine@; border-radius: 3px;
    min-height: 28px; }
QScrollArea QScrollBar::handle:vertical:disabled { background: transparent; }
QScrollArea QScrollBar::add-line:vertical, QScrollArea QScrollBar::sub-line:vertical {
    height: 0; }
QScrollArea QScrollBar::add-page:vertical, QScrollArea QScrollBar::sub-page:vertical {
    background: transparent; }
QLabel#appMenuName, QLabel#appMenuBranchName { color: @GenText@; font-size: 13px; }
QLabel#appMenuBranchName { font-weight: 600; }
QLabel#appMenuDescription, QLabel#appMenuMatch { color: @GenDesc@; font-size: 11px; }
QLabel#appMenuName:disabled, QLabel#appMenuBranchName:disabled,
QLabel#appMenuDescription:disabled { color: @OutlineDisabled@; }

/* 页标题在页头里（16px/650，见上面 QLabel#pageTitle）；这里只留说明。 */
QLabel#pageDesc { font-size: 11px; color: @GenDesc@; }

/* 底栏三枚按钮 = 原型 .ap-btn / .ap-btn.primary：28px、圆角 7、12px/500；
   「完成」是主题蓝主按钮（#0A84FF / #007AFF），「全部恢复默认」「取消」是描边钮。 */
/* 按钮高度同样按内容盒写：+1px 上下边框 = kGenCtrlH 28 的总高。焦点态描边加粗
   到 2px，内容盒同步减到 24，保证聚焦前后总高不变。 */
QPushButton#btnSubtle, QPushButton#genNeutral {
    background: @ApBtnBg@; color: @GenText@; border: 1px solid @ApBtnLine@;
    border-radius: 7px; min-height: 26px; max-height: 26px; padding: 0 12px;
    font-size: 12px; font-weight: 500; }
QPushButton#btnSubtle:hover, QPushButton#genNeutral:hover { background: @ApBtnHover@; }
QPushButton#btnPrimary { background: @GenAccent@; color: #ffffff;
    border: 1px solid transparent; border-radius: 7px; min-height: 26px; max-height: 26px;
    padding: 0 12px; font-size: 12px; font-weight: 600; }
QPushButton#btnPrimary:hover { background: @ApAccentHover@; }
QPushButton#btnPrimary[kbFocus="true"]:focus, QPushButton#btnSubtle[kbFocus="true"]:focus,
QPushButton#genNeutral[kbFocus="true"]:focus { border: 2px solid @GenAccent@; padding: 0 11px;
    min-height: 24px; max-height: 24px; }

/* —— 一般页：Apple 分组内缩卡片（10px 圆角 + 极淡 1px 描边），靠底色 / 间距分层 —— */
QFrame#setGroup[fluent="v2"] { background: @GenCardBg@;
    border: 1px solid @GenCardLine@; border-radius: 10px; }
/* genEdge="none" 路径：与基类规则一致的无外圈卡片；组内多行仍用
   @GenRowLine@ 的淡分隔线，单行组（首尾翻页）只剩圆角底色。 */
QFrame#setGroup[fluent="v2"][genEdge="none"] { background: @GenCardBg@;
    border: 1px solid @GenCardLine@; border-radius: 10px; }
QFrame#rowLine[fluent="v2"] { background: @GenRowLine@;
    margin-left: 14px; margin-right: 0px; }
QWidget#settingRow[fluent="v2"] { background: transparent; }
QWidget#settingRow[fluent="v2"]:hover { background: @GenHover@; border-radius: 0px; }
/* #110 全局搜索命中行：原型 .ap-row.search-hit（主题蓝淡染底）。 */
QWidget#settingRow[fluent="v2"][searchHit="true"],
QWidget#settingRow[fluent="v2"][searchHit="true"]:hover { background: @GenAccentSoft@; }
QWidget#settingRow[comboRow="true"]:hover,
QWidget#settingRow[popupSuppressHover="true"]:hover { background: transparent; }
QLabel#appMenuPreviewTitle { color: @GenText@; font-size: 15px; font-weight: 600; }
QLabel#appMenuPreviewHint { color: @GenDesc@; font-size: 11px; }
/* #110：分组标题 = 原型 .ap-sec-hd（12px/600，次要色，左内缩 12） */
QLabel#sectionTitle[fluent="v2"] { font-size: 12px; font-weight: 600;
    color: @GenDesc@; }
QLabel#rowLabel[fluent="v2"] { font-size: 13px; font-weight: 400; color: @GenText@; }
QLabel#rowDesc[fluent="v2"] { font-size: 11.5px; color: @GenDesc@; }
QLabel#setNote[fluent="v2"] { font-size: 11.5px; color: @GenDesc@; }

/* 页内按钮 / 下拉 = 原型 .ap-btn / .ap-pop-btn：28px、圆角 7、描边钮。 */
QPushButton[fluent="v2"] { background: @ApBtnBg@; color: @GenText@;
    border: 1px solid @ApBtnLine@; border-radius: 7px;
    min-height: 26px; max-height: 26px; padding: 0 12px; font-size: 12px; font-weight: 500; }
QPushButton[fluent="v2"]:hover { background: @ApBtnHover@; }
QPushButton[fluent="v2"]:pressed { background: @ApBtnHover@; }
QPushButton[fluent="v2"][kbFocus="true"]:focus { border: 2px solid @GenAccent@;
    padding: 0 11px; min-height: 24px; max-height: 24px; }
QPushButton[fluent="v2"]:disabled { color: @GenDisabled@;
    border-color: @ApBtnLine@; background: @ApBtnBg@; }
QPushButton[fluent="v2"][extensionInstall="true"]:enabled {
    color: white; background: @GenAccent@; border-color: transparent; }
QPushButton[fluent="v2"][extensionUninstall="true"]:enabled { color: @GenError@; }
QLabel#aboutHeroName { color: @GenText@; font-size: 19px; font-weight: 700; background: transparent; }
QLabel#aboutHeroVer, QLabel#aboutHeroTagline, QLabel#rowUnit {
    color: @GenDesc@; font-size: 12px; background: transparent; }
QPushButton[fluent="v2"][settingsLink="true"] {
    color: @GenAccent@; background: transparent; border: 1px solid transparent;
    border-radius: 5px; padding: 0 5px; font-size: 12px; }
QPushButton[fluent="v2"][settingsLink="true"]:hover { background: @GenHover@; }
QPushButton[fluent="v2"][settingsLink="true"][kbFocus="true"]:focus {
    border: 2px solid @GenAccent@; padding: 0 4px; }
QSlider#cacheSizeSlider::groove:horizontal, QSlider#cacheSizeSlider::sub-page:horizontal {
    height: 4px; border-radius: 2px; background: @GenTrack@; }
QSlider#cacheSizeSlider::handle:horizontal { width: 16px; height: 16px; margin: -6px 0;
    border-radius: 8px; background: #ffffff; border: 1px solid rgba(0,0,0,0.10); }

/* 高度同样按内容盒写：+1px 上下边框 = kComboH 28 的总高（写 28 会变 30）。 */
QComboBox[fluent="v2"] { background: @ApBtnBg@; color: @GenText@;
    border: 1px solid @ApBtnLine@; border-radius: 7px;
    min-height: 26px; max-height: 26px; font-size: 12.5px;
    padding: 0 26px 0 10px; }
QComboBox[fluent="v2"]:focus { border-color: @ApBtnLine@; }
QComboBox[fluent="v2"]:hover { background: @ApBtnHover@; border-color: @ApBtnLine@; }
QComboBox[fluent="v2"]:pressed { background: @GenHover@; border-color: @ApBtnLine@; }
QComboBox[fluent="v2"][kbFocus="true"]:focus {
    border: 2px solid @GenAccent@; padding: 0 25px 0 9px; }
/* 菜单展开不画焦点环：字段保持普通描边，环只在键盘导航进入时出现。 */
QComboBox[fluent="v2"]:open { background: @ApBtnBg@; border-color: @ApBtnLine@; }
/* 箭头由 PopupComboBox::paintEvent 自绘，QSS 不再画一份 */
QComboBox[fluent="v2"]::drop-down { border: 0; width: 26px; }
QComboBox[fluent="v2"]::down-arrow { image: none; width: 0; height: 0; }
QComboBox[fluent="v2"]:disabled { color: @GenDisabled@;
    border-color: @GenCtrlLine@; background: @GenCtrlBg@; }
/* 下拉弹层：macOS 毛玻璃 Pop-Up——10px 圆角 + 半透明磨砂底 + 极淡描边；
   当前选中项左侧对勾与悬停蓝底白字条由 PopupChoiceDelegate 自绘。 */
QComboBox[fluent="v2"] QAbstractItemView { background: @GenMenuBg@;
    color: @GenText@; border: 1px solid @GenMenuBorder@; border-radius: 10px;
    padding: 5px; outline: 0; selection-background-color: @GenNavSel@;
    selection-color: @GenOnAccent@; }
QComboBox[fluent="v2"] QAbstractItemView::item { min-height: 26px;
    padding: 0 8px; }
QComboBox[fluent="v2"] QAbstractItemView::item:selected {
    background: @GenNavSel@; color: @GenOnAccent@; }
QComboBox[fluent="v2"] QAbstractItemView::item:disabled { color: @GenDisabled@; }

/* v2：普通勾选框（格式关联等）与键盘表格，同一套令牌，不退回蓝灰 */
QCheckBox { color: @GenText@; }
QCheckBox::indicator { width: 16px; height: 16px; border: 1px solid @GenCtrlLine@;
    border-radius: 4px; background: @GenCtrlBg@; }
QCheckBox::indicator:hover { border-color: @GenDesc@; }
QCheckBox::indicator:checked { background: @GenAccent@; border-color: @GenAccent@;
    image: url(:/ui/check-light.png); }
QCheckBox::indicator:disabled { border-color: @GenDisabled@; background: @GenCtrlBg@; }
QFrame#keyTable { background: @GenCardBg@; border: 1px solid @GenCardLine@;
    border-radius: 10px; }
/* 表头与行同底色，只靠下分隔线与 600 字重区分；分组头压到内容色，形成
   「表头 → 组 → 行」三级层次（设计图 04/07 实测 #303133 / #252628 / #303133）。 */
QWidget#keyHead { background: @GenCardBg@; border-bottom: 1px solid @GenRowLine@; }
QLabel#keyHeadCell { color: @GenDesc@; font-size: 11px; font-weight: 600; }
QLabel#keyAction { color: @GenText@; font-size: 13px; }
QWidget#keyRow { background: transparent; }
QWidget#keyRow:hover { background: @GenHover@; }
QWidget#keyRow[editing="true"]:hover,
QWidget#keyRow[conflict="true"], QWidget#keyRow[conflict="true"]:hover {
    background: transparent; }
QFrame#keyRowLine { background: @GenRowLine@; }
QWidget#keyGroupHead { background: @GenContentBg@; }
QLabel#keyGroupTitle { color: @GenDesc@; font-size: 11px; font-weight: 600; }
/* 行内状态：录入态蓝字、冲突态红字，和键帽边框一起表达 */
QLabel#keyRowState { font-size: 11px; }
QLabel#keyRowState[state="editing"] { color: @GenAccent@; }
QLabel#keyRowState[state="conflict"] { color: @GenError@; }
/* 批次13：空热键行常驻只读说明（启用已灰显，原因用次要文字色，不抢焦点） */
QLabel#keyRowState[state="empty"] { color: @GenDesc@; }

/* 冲突红条（设计图 06）：深色 #382C2D / 浅色 #FDECEC，文字用状态红 */
/* 冲突红条（原型 .ap-banner-err）：淡红底 + 1px 红描边 + 9px 圆角 */
QWidget#keyBanner { background: @GenDangerBg@; border: 1px solid @GenDangerLine@;
    border-radius: 9px; }
QLabel#keyBannerIcon { background: @GenError@; color: @GenDangerIconText@;
    border-radius: 9px; font-size: 11px; font-weight: 700; }
QLabel#keyBannerText { color: @GenError@; font-size: 12px; }

/* 冲突行：整行淡红底 + 键帽描边转红 + 行内「冲突」红字（原型 .ap-row.conflict） */
QWidget#settingRow[conflict="true"],
QWidget#settingRow[conflict="true"]:hover { background: @GenDangerBg@; }
QWidget#settingRow[conflict="true"] QKeySequenceEdit QLineEdit {
    background: @GenCtrlBg@; border: 1px solid @GenError@; color: @GenError@; }

/* 键帽：原型 .ap-kbd-cap（26 高、等宽字体、文字居中、min-width 96 由代码固定） */
QKeySequenceEdit#keyCap QLineEdit { font-family: "Consolas", ui-monospace, monospace;
    font-size: 11.5px; font-weight: 500; }

/* #110 底栏页：预览舞台 / 选中栏 / 可用按钮区
   （原型 .ap-dock-stage / .ap-dock-selbar / .ap-pal-zone） */
QWidget#dockStage { background: @GenCtrlBg@; border: 1px solid @GenRowLine@;
    border-radius: 10px; }
QWidget#dockSelBar { background: transparent; border: 1px solid @GenRowLine@;
    border-radius: 7px; }
QLabel#dockSelText { color: @GenDesc@; font-size: 11.5px; background: transparent; }
QPushButton#dockSelRemove { background: transparent; border: 0; color: @GenError@;
    font-size: 12px; padding: 0 2px; }
QPushButton#dockSelRemove:hover { text-decoration: underline; }
QWidget#dockPalZone { background: transparent; border: 1px dashed @GenRowLine@;
    border-radius: 9px; }
QToolButton#dockPaletteTile { background: @ApBtnBg@; color: @GenText@;
    border: 1px solid @ApBtnLine@; border-radius: 7px; padding: 0 10px; font-size: 12px; }
QToolButton#dockPaletteTile:hover { background: @ApBtnHover@; }
QToolButton#dockPaletteTile:pressed { background: @GenPressed@; }
QToolButton#dockPaletteTile[kbFocus="true"]:focus { border: 2px solid @GenAccent@; padding: 0 9px; }
QLabel#dockPalTitle { color: @GenDesc@; font-size: 11.5px; font-weight: 600;
    background: transparent; }
QLabel#dockPalHint { color: @GenDesc@; font-size: 11px; background: transparent; }

QKeySequenceEdit QLineEdit { background: @GenCtrlBg@; color: @GenText@;
    border: 1px solid @GenCtrlLine@; border-radius: 6px; font-size: 12px;
    min-height: 0; max-height: 26px; padding: 0 8px; }
QKeySequenceEdit QLineEdit:hover { border-color: @GenDesc@; }
/* 全局 QLineEdit:focus 会把内部编辑框染成浅蓝；v2 只允许键盘导航画环，
   指针模式下焦点保持普通描边（2026-11-11 焦点规则）。 */
QKeySequenceEdit QLineEdit:focus { border-color: @GenCtrlLine@; }
QKeySequenceEdit QLineEdit[kbFocus="true"]:focus { border: 2px solid @GenAccent@;
    padding: 1px 7px; }
QKeySequenceEdit QLineEdit:disabled { color: @GenDisabled@; border-color: @GenCtrlLine@; }

/* 启用列 checkbox 由 V2CheckBox 自绘（16×16 中性填充 + 对比勾 + 键盘焦点环） */

/* 保存按钮在冲突时禁用：中性底 + 压暗文字，不保留强调描边 */
QPushButton#btnPrimary:disabled { color: @GenDisabled@; border-color: @GenCtrlLine@;
    background: @GenCtrlBg@; }

/* ===== 关于页链接行（2026-11-22）========================================
   链接按钮的样式写在控件内联（取值 UiStyle::fluent::link() / focus()），
   这里不留 #linkBtn 规则：懒构建页上窗口级 QSS 命中不到该按钮的文字色与
   底色（2026-11-22 实测只压掉边框），两处各写一份只会互相打架。 */
)"));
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
    setStyleSheet(UiStyle::dialogQss() + extraQss());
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
    // 公共外壳按窗口宽度切档，切换页面时保持原位。
    const int navW = m_compact ? kGenCompactNavW : kNavW;
    m_navRail->setFixedWidth(navW);
    m_footer->setFixedHeight(m_compact ? kGenCompactFooterH : kFooterH);
    // 侧栏行数会随拆页增长（10 → 13）：标准档（行高 32 / 行距 1）放不下时切紧凑档，
    // 否则导航项溢出或被底部弹簧挤掉。chrome = 底栏 + 侧栏内边距 + 品牌区 + 搜索框。
    const int navRows = m_tabs.size();
    constexpr int kNavChromeH = 150;
    const int stdNeed = navRows * kGenNavRowH + qMax(0, navRows - 1) * kGenNavSpacing
                        + kNavChromeH;
    const bool shortNav = m_compact || height() < qMax(720, stdNeed);
    const int navRowH = shortNav ? kGenCompactNavRowH : kGenNavRowH;
    m_navLayout->setSpacing(shortNav ? kGenCompactNavSpacing : kGenNavSpacing);
    for (QAbstractButton *button : m_tabs) {
        button->setFixedHeight(navRowH);
    }
    for (QWidget *gap : m_navGroupGaps) {
        gap->setFixedHeight(kGenNavGroupGap);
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
    setStyleSheet(UiStyle::dialogQss() + extraQss());
    // 重装样式会把子控件重新抛光一遍，控件的最小尺寸回到 QSS 口径；这里立刻按
    // 当前档位再压一次固定尺寸，避免左栏导航行高在换肤后多出 2px。
    updateContentColumnWidth();
    if (m_refreshAppMenuStyle) {
        m_refreshAppMenuStyle();
    }
    if (m_rebuildDockPalette) {
        m_rebuildDockPalette();
    }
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


// ---------------------------------------------------------------------------
// 查看器右键菜单页 · 大纲视图与开关层级修订（2026-11-16）
// 设计基准：管理/SoleView-右键菜单设计-20261114/全量配置修订/大纲视图方案-开关层级修订
//
// 结构：页内查找栏 → 固定列头 → 单一大纲表面（圆角 9，内部独立纵向滚动）。
// 层级：五个根组各有总开关；三角只切设置页展开，开关只切右键菜单可见性。
// 开关层级（规格 §开关判定）：某父节点「直接子级里可独立配置的入口数」为 0 或 1
//   时子行不再放开关，只保留父组总开关（危险操作 → 删除即此例）；≥2 时父组总开关
//   加子项各自开关。枚举值 / 执行参数行恒为只展示。
// 可见性仍唯一写 config/appmenu/<id>（目录见 MenuCatalog.h）；父关子灰但保原值，
// 重新开启按原值恢复；展开状态写 ui/appmenu_expanded/<id>，与开关值分开保存。
// ---------------------------------------------------------------------------

namespace {

constexpr int kOutlineIndent = 18;
constexpr int kOutlineChevronSize = 24;
constexpr int kOutlineLeft = 4;
constexpr int kOutlineRight = 2;
constexpr int kOutlineScrollWidth = 10;
constexpr int kOutlineGap = 6;

class OutlineChevron : public QAbstractButton
{
public:
    explicit OutlineChevron(QWidget *parent) : QAbstractButton(parent)
    {
        setObjectName(QStringLiteral("outlineChevron"));
        setFixedSize(kOutlineChevronSize, kOutlineChevronSize);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setCheckable(true);
    }

    void setExpanded(bool expanded, const QString &label, bool filtering)
    {
        const QSignalBlocker blocker(this);
        setChecked(expanded);
        setProperty("expanded", expanded);
        setAccessibleName(label);
        setAccessibleDescription(filtering
            ? SettingsDialog::tr("查找期间沿匹配路径展开")
            : expanded ? SettingsDialog::tr("已展开") : SettingsDialog::tr("已收起"));
        setToolTip(accessibleDescription());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF target = QRectF(rect()).adjusted(2, 2, -2, -2);
        if (underMouse() && isEnabled()) {
            p.setPen(Qt::NoPen);
            p.setBrush(UiStyle::fluent::hoverColor());
            p.drawRoundedRect(target, 4, 4);
        }
        if (hasFocus() && property("kbFocus").toBool()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(UiStyle::fluent::focus()), 2));
            p.drawRoundedRect(target, 4, 4);
        }
        p.translate(width() / 2.0, height() / 2.0);
        if (isChecked()) {
            p.rotate(90);
        }
        p.setPen(Qt::NoPen);
        p.setBrush(UiStyle::fluent::descColor());
        p.drawPolygon(QPolygonF({{-2.5, -4}, {3, 0}, {-2.5, 4}}));
    }

    // The saved or filtered tree is the source of the checked state.
    void nextCheckState() override {}
};

constexpr char kQuickCmdMime[] = "application/x-soleview-appmenu-cmd";

QString outlineDragCommand(const QMimeData *mime)
{
    return QString::fromUtf8(mime->data(QLatin1String(kQuickCmdMime)));
}

class OutlineRowWidget : public QWidget
{
public:
    explicit OutlineRowWidget(bool root, QWidget *parent) : QWidget(parent), m_root(root)
    {
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumHeight(root ? 33 : 32);
    }

    void setMatchHit(bool hit)
    {
        m_hit = hit;
        update();
    }

    void setCardBottom(bool bottom)
    {
        m_bottom = bottom;
        update();
    }

    void setQuickButton(QWidget *button) { m_quickButton = button; }
    void setDragEnabled(bool enabled)
    {
        m_dragEnabled = enabled;
        setCursor(enabled ? Qt::OpenHandCursor : Qt::ArrowCursor);
    }
    void setQuickAvailable(bool available)
    {
        m_quickAvailable = available;
        refreshQuickButton();
    }
    void setChildFocused(bool focused)
    {
        m_childFocused = focused;
        refreshQuickButton();
    }
    // #110 拖拽落点提示：before / after 画 2px 主题蓝横向插入线；拖到分组标题
    // 或分组卡片上时整行轻描边高亮（原型 .ap-ctx-item-row.insert-before/after +
    // .drop-zone-active）。
    void setDropEdge(int edge)
    {
        if (m_dropEdge == edge)
            return;
        m_dropEdge = edge;
        update();
    }
    void setDropTarget(bool target)
    {
        if (m_dropTarget == target)
            return;
        m_dropTarget = target;
        update();
    }

protected:
    void mousePressEvent(QMouseEvent *event) override
    {
        if (m_dragEnabled && event->button() == Qt::LeftButton) {
            m_dragStart = event->position().toPoint();
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        if (!m_dragEnabled || !(event->buttons() & Qt::LeftButton)
            || (event->position().toPoint() - m_dragStart).manhattanLength()
                   < QApplication::startDragDistance()) {
            QWidget::mouseMoveEvent(event);
            return;
        }
        const QString id = property("appMenuId").toString();
        const AppMenu::Node *node = AppMenu::find(id);
        if (!node)
            return;
        auto *drag = new QDrag(this);
        auto *mime = new QMimeData;
        mime->setData(QLatin1String(kQuickCmdMime), id.toUtf8());
        drag->setMimeData(mime);
        drag->setPixmap(MenuIcons::pixmap(QLatin1String(node->icon),
                                         UiStyle::apple::textColor(), 20));
        drag->exec(Qt::CopyAction);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath card;
        card.addRoundedRect(bounds, 10, 10);
        if (!m_root) {
            QPainterPath squareTop;
            squareTop.addRect(QRectF(bounds.left(), bounds.top(), bounds.width(), 10));
            card = card.united(squareTop);
        }
        if (!m_bottom) {
            QPainterPath squareBottom;
            squareBottom.addRect(QRectF(bounds.left(), bounds.bottom() - 10, bounds.width(), 10));
            card = card.united(squareBottom);
        }
        p.fillPath(card, UiStyle::apple::cardColor());
        p.setPen(QPen(UiStyle::apple::cardBorderColor(), 1));
        p.setBrush(Qt::NoBrush);
        const bool mainEntry = property("outlineGrip").toBool();
        p.save();
        if (mainEntry)
            p.setClipRect(QRectF(0, 1, width(), height() - (m_bottom ? 1 : 2)));
        p.drawPath(card);
        p.restore();
        if (m_root) {
            p.fillPath(card, UiStyle::apple::hoverColor());
        }
        if (m_hit || underMouse()) {
            p.fillPath(card, m_hit ? UiStyle::apple::accentSoftColor()
                                  : UiStyle::apple::hoverColor());
        }
        if (mainEntry) {
            p.setPen(Qt::NoPen);
            p.setBrush(UiStyle::apple::dimColor());
            for (int y : {-4, 0, 4}) {
                p.drawEllipse(QPointF(13, height() / 2.0 + y), 0.8, 0.8);
                p.drawEllipse(QPointF(16, height() / 2.0 + y), 0.8, 0.8);
            }
        }
        if (m_dropTarget) {
            p.setPen(QPen(UiStyle::apple::accentColor(), 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(bounds.adjusted(0.75, 0.75, -0.75, -0.75), 9, 9);
        }
        if (m_dropEdge == 1 || m_dropEdge == 2) {
            p.setPen(QPen(UiStyle::apple::accentColor(), 2.0, Qt::SolidLine,
                          Qt::RoundCap));
            const qreal y = m_dropEdge == 1 ? 1.0 : height() - 1.0;
            p.drawLine(QPointF(8.0, y), QPointF(width() - 8.0, y));
        }
        if (hasFocus() && property("kbFocus").toBool()) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor(UiStyle::fluent::focus()), 2));
            p.drawRoundedRect(QRectF(rect()).adjusted(3, 2, -3, -2), 5, 5);
        }
    }

    void enterEvent(QEnterEvent *e) override { QWidget::enterEvent(e); refreshQuickButton(); update(); }
    void leaveEvent(QEvent *e) override { QWidget::leaveEvent(e); refreshQuickButton(); update(); }
    void focusInEvent(QFocusEvent *e) override { QWidget::focusInEvent(e); update(); }
    void focusOutEvent(QFocusEvent *e) override { QWidget::focusOutEvent(e); update(); }

private:
    void refreshQuickButton()
    {
        if (m_quickButton)
            m_quickButton->setVisible(m_quickAvailable && (underMouse() || m_childFocused));
    }
    bool m_root;
    bool m_hit = false;
    bool m_bottom = false;
    QWidget *m_quickButton = nullptr;
    bool m_quickAvailable = false;
    bool m_childFocused = false;
    bool m_dragEnabled = false;
    int m_dropEdge = 0;
    bool m_dropTarget = false;
    QPoint m_dragStart;
};

class OutlineScroll : public QScrollArea
{
public:
    explicit OutlineScroll(QWidget *parent) : QScrollArea(parent)
    {
        setObjectName(QStringLiteral("appMenuScroll"));
        setWidgetResizable(true);
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        setFocusPolicy(Qt::NoFocus);
        viewport()->setAutoFillBackground(false);
        setAcceptDrops(true);
        viewport()->setAcceptDrops(true);
        m_dragScroll.setInterval(16);
        connect(&m_dragScroll, &QTimer::timeout, this, [this]() {
            auto *bar = verticalScrollBar();
            bar->setValue(bar->value() + m_scrollStep);
            updateDropFeedback(m_dragPoint, m_dragId);
        });
    }

    QSize sizeHint() const override { return {0, 120}; }
    QWidget *promotionTarget = nullptr;
    std::function<void(const QString &)> onPromote;
    // #110 自由拖拽：按视口坐标命中大纲行；落点回调 (拖动 id, 目标行 id, 是否落在下半)。
    // 目标行 id 为空 = 一级主菜单标题（追加到一级主菜单末尾）；目标为 Group 行 =
    // 拖入该分组卡片并展开。
    std::function<OutlineRowWidget *(const QPoint &)> rowWidgetAt;
    std::function<void(const QString &, const QString &, bool)> onMoveRow;

protected:
    void dragEnterEvent(QDragEnterEvent *event) override
    {
        if (event->source() && event->mimeData()->hasFormat(QLatin1String(kQuickCmdMime)))
            event->acceptProposedAction();
    }

    void dragMoveEvent(QDragMoveEvent *event) override
    {
        m_dragId = outlineDragCommand(event->mimeData());
        if (!event->source() || m_dragId.isEmpty())
            return;
        m_dragPoint = event->position().toPoint();
        constexpr int edge = 46;
        const int top = m_dragPoint.y();
        const int bottom = viewport()->height() - top;
        m_scrollStep = top < edge ? -qMax(3, (edge - top) * 11 / edge)
                     : bottom < edge ? qMax(3, (edge - bottom) * 11 / edge) : 0;
        if (m_scrollStep == 0)
            m_dragScroll.stop();
        else if (!m_dragScroll.isActive())
            m_dragScroll.start();
        updateDropFeedback(m_dragPoint, m_dragId);
        event->acceptProposedAction();
    }

    void dragLeaveEvent(QDragLeaveEvent *event) override
    {
        endDrag();
        event->accept();
    }

    void dropEvent(QDropEvent *event) override
    {
        if (!event->source())
            return;
        const QString id = outlineDragCommand(event->mimeData());
        if (id.isEmpty())
            return;
        updateDropFeedback(event->position().toPoint(), id);
        const DropMode mode = m_dropMode;
        const QString targetId = m_dropTargetId;
        const bool after = m_dropAfter;
        endDrag();
        bool handled = false;
        if (mode == DropMain && onPromote) {
            onPromote(id);
            handled = true;
        } else if (mode == DropRow && onMoveRow) {
            onMoveRow(id, targetId, after);
            handled = true;
        }
        if (handled)
            event->acceptProposedAction();
    }

private:
    enum DropMode { DropNone, DropMain, DropRow };

    bool overPromotionTarget(const QPoint &point) const
    {
        return promotionTarget
               && promotionTarget->rect().contains(
                   promotionTarget->mapFrom(viewport(), point));
    }

    void clearRowDrop()
    {
        if (m_dropWidget) {
            m_dropWidget->setDropEdge(0);
            m_dropWidget->setDropTarget(false);
            m_dropWidget = nullptr;
        }
        m_dropEdge = 0;
    }

    void updateDropFeedback(const QPoint &point, const QString &id)
    {
        if (promotionTarget) {
            const bool active = overPromotionTarget(point);
            if (promotionTarget->property("dropActive").toBool() != active) {
                promotionTarget->setProperty("dropActive", active);
                promotionTarget->style()->unpolish(promotionTarget);
                promotionTarget->style()->polish(promotionTarget);
                promotionTarget->update();
            }
            if (active) {
                clearRowDrop();
                m_dropMode = DropMain;
                m_dropTargetId.clear();
                return;
            }
        }
        OutlineRowWidget *row = rowWidgetAt ? rowWidgetAt(point) : nullptr;
        if (!row) {
            clearRowDrop();
            m_dropMode = DropNone;
            m_dropTargetId.clear();
            return;
        }
        const QString targetId = row->property("appMenuId").toString();
        const AppMenu::Node *tn = AppMenu::find(targetId);
        if (targetId.isEmpty() || targetId == id || !tn || tn->kind == AppMenu::Section) {
            clearRowDrop();
            m_dropMode = DropNone;
            m_dropTargetId.clear();
            return;
        }
        if (m_dropWidget != row) {
            clearRowDrop();
            m_dropWidget = row;
        }
        if (tn->kind == AppMenu::Group) {
            row->setDropEdge(0);
            row->setDropTarget(true);
            m_dropEdge = 0;
            m_dropMode = DropRow;
            m_dropTargetId = targetId;
            m_dropAfter = true;
            return;
        }
        const QPoint topLeft = row->mapTo(viewport(), QPoint(0, 0));
        const int midY = topLeft.y() + row->height() / 2;
        const bool after = point.y() > midY;
        const int edge = after ? 2 : 1;
        row->setDropTarget(false);
        row->setDropEdge(edge);
        m_dropEdge = edge;
        m_dropMode = DropRow;
        m_dropTargetId = targetId;
        m_dropAfter = after;
    }

    void endDrag()
    {
        m_dragScroll.stop();
        m_dragId.clear();
        clearRowDrop();
        m_dropMode = DropNone;
        m_dropTargetId.clear();
        if (promotionTarget && promotionTarget->property("dropActive").toBool()) {
            promotionTarget->setProperty("dropActive", false);
            promotionTarget->style()->unpolish(promotionTarget);
            promotionTarget->style()->polish(promotionTarget);
            promotionTarget->update();
        }
    }

    QTimer m_dragScroll;
    QString m_dragId;
    QPoint m_dragPoint;
    int m_scrollStep = 0;
    OutlineRowWidget *m_dropWidget = nullptr;
    int m_dropEdge = 0;
    DropMode m_dropMode = DropNone;
    QString m_dropTargetId;
    bool m_dropAfter = true;
};

struct OutlineRow {
    QString id;
    QString parentId;
    QString label;
    QString iconId;
    QString summary;
    bool group = false;
    bool sectionSwitch = false;
    bool mainEntry = false;
    bool movable = false;
    int depth = 0;
    OutlineRowWidget *row = nullptr;
    QWidget *nameCell = nullptr;
    OutlineChevron *chev = nullptr;
    QLabel *icon = nullptr;
    QLabel *name = nullptr;
    QLabel *desc = nullptr;
    QWidget *cardGap = nullptr;
    QWidget *fixedStatus = nullptr;
    PillToggle *toggle = nullptr;
    QPushButton *pinQuick = nullptr;
    QPushButton *promote = nullptr;

    QWidget *primaryControl() const
    {
        if (toggle && toggle->isEnabled()) {
            return toggle;
        }
        if (chev && chev->isEnabled()) {
            return chev;
        }
        return row;
    }
};

struct OutlineAnchor {
    QWidget *row = nullptr;
    int offset = 0;
};

QString highlightedOutlineLabel(const QString &label, const QString &query)
{
    QString html;
    qsizetype start = 0;
    for (qsizetype match = label.indexOf(query, 0, Qt::CaseInsensitive); match >= 0;
         match = label.indexOf(query, start, Qt::CaseInsensitive)) {
        html += label.mid(start, match - start).toHtmlEscaped();
        html += QStringLiteral("<span style=\"background-color:%1;font-weight:600\">%2</span>")
                    .arg(QLatin1String(UiStyle::fluent::searchWord()),
                         label.mid(match, query.size()).toHtmlEscaped());
        start = match + query.size();
    }
    return html + label.mid(start).toHtmlEscaped();
}

struct OutlineState {
    QVector<OutlineRow> rows;
    AppMenu::Layout layout;
    QHash<QString, bool> expanded;
    QSet<QString> searchPath;
    QSet<QString> searchAncestors;
    QString query;
    QString priorFocusId;
    QPointer<QWidget> priorFocus;
    OutlineAnchor priorAnchor;
    QFrame *table = nullptr;
    QWidget *header = nullptr;
    OutlineScroll *scroll = nullptr;
    QLineEdit *find = nullptr;
    QLabel *count = nullptr;
    QLabel *empty = nullptr;
    QLabel *nameHead = nullptr;
    QAction *searchIcon = nullptr;
    QAction *clearSearch = nullptr;
    QPushButton *mainHeader = nullptr;
    QCheckBox *sectionSwitches = nullptr;
    std::function<void()> installRowFilters;
    std::function<void()> rebuildOutline;

    const OutlineRow *rowFor(const QWidget *widget) const
    {
        for (const OutlineRow &item : rows) {
            if (item.row == widget || (widget && item.row->isAncestorOf(widget))) {
                return &item;
            }
        }
        return nullptr;
    }

    bool isExpanded(const QString &id) const
    {
        return query.isEmpty() ? expanded.value(id) : searchAncestors.contains(id);
    }

    OutlineAnchor anchor() const
    {
        const int top = scroll->verticalScrollBar()->value();
        for (const OutlineRow &item : rows) {
            if (!item.row->isHidden() && item.row->y() + item.row->height() > top) {
                return {item.row, item.row->y() - top};
            }
        }
        return {};
    }

    void restoreAnchor(const OutlineAnchor &anchor) const
    {
        scroll->widget()->layout()->activate();
        if (anchor.row && !anchor.row->isHidden()) {
            scroll->verticalScrollBar()->setValue(anchor.row->y() - anchor.offset);
        }
    }

    void updateColumns(int tableWidth) const
    {
        const int nameWidth = (tableWidth - 2) * 48 / 100;
        nameHead->setFixedWidth(nameWidth - 9);
        for (const OutlineRow &item : rows) {
            if (!item.mainEntry)
                item.nameCell->setFixedWidth(nameWidth - item.depth * kOutlineIndent);
        }
    }

    void refresh() const
    {
        const Config &config = Config::instance();
        // 顶部快捷区当前项（#88）：现读配置，只用于在大纲行说明里点出
        // 「这一项已在快捷区、开关也会同时摘掉快捷格」，不改变可见性语义。
        const QStringList quickIds = config.appMenuQuickActions();
        int mainCount = 0;
        bool mainMatches = false;
        for (const OutlineRow &item : rows) {
            bool visible = query.isEmpty() || searchPath.contains(item.id);
            if (item.sectionSwitch && query.isEmpty())
                visible = sectionSwitches->isChecked();
            if (item.mainEntry) {
                mainMatches |= visible;
                visible = visible && (!query.isEmpty() || mainHeader->isChecked());
            }
            QString disabledBy;
            for (QString parent = item.parentId;
                 !parent.isEmpty() && parent != QLatin1String("main");) {
                const AppMenu::Node *ancestor = AppMenu::find(parent);
                if (ancestor && ancestor->kind != AppMenu::Section)
                    visible = visible && isExpanded(parent);
                if (disabledBy.isEmpty() && ancestor
                    && !config.appMenuOwnVisible(parent)) {
                    disabledBy = AppMenu::label(parent);
                }
                if (!ancestor)
                    break;
                const QString next = AppMenu::effectiveParent(*ancestor, layout);
                if (next == parent)
                    break;
                parent = next;
            }
            const bool inactive = !disabledBy.isEmpty();
            const bool groupOff = item.group && !config.appMenuOwnVisible(item.id);
            // 已在顶部快捷区的单命令：说明里补一句，避免用户以为「正文关掉了、
            // 菜单里也没有」，也提前告知关开关会同时摘掉快捷格。
            const bool inQuick = !item.group
                                 && AppMenu::isQuickCandidate(item.id)
                                 && AppMenu::bodyHiddenByQuick(quickIds, item.id);
            if (item.mainEntry && !inQuick && !inactive && config.appMenuOwnVisible(item.id))
                ++mainCount;
            const bool promoted = AppMenu::isPromotedToMain(item.id, layout);
            item.row->setQuickAvailable(!inQuick && (item.pinQuick || item.promote));
            item.row->setDragEnabled(!inQuick && !inactive && item.movable);
            if (item.pinQuick) {
                item.pinQuick->setEnabled(!inactive);
            }
            if (item.promote) {
                item.promote->setEnabled(!inactive);
                item.promote->setText(promoted ? SettingsDialog::tr("还原") : SettingsDialog::tr("升一级"));
            }
            QString summary = item.summary;
            if (inQuick) {
                if (!summary.isEmpty())
                    summary += u' ';
                summary += SettingsDialog::tr("此项由顶部快捷栏管理。");
            } else if (promoted) {
                summary = SettingsDialog::tr("已升至一级主菜单");
            } else if (groupOff) {
                summary = SettingsDialog::tr("总开关已关闭，可展开查看子项。");
            }
            item.desc->setText(inQuick ? SettingsDialog::tr("已在顶栏")
                              : promoted ? SettingsDialog::tr("已升一级")
                              : groupOff ? SettingsDialog::tr("已关闭") : QString());
            if (item.mainEntry) {
                item.desc->setVisible(!item.desc->text().isEmpty());
                if (item.desc->property("quickBadge").toBool() != inQuick) {
                    item.desc->setProperty("quickBadge", inQuick);
                    item.desc->style()->unpolish(item.desc);
                    item.desc->style()->polish(item.desc);
                }
            }
            item.row->setToolTip(summary);
            const bool hit = !query.isEmpty() && item.label.contains(query, Qt::CaseInsensitive);
            item.row->setVisible(visible);
            if (item.cardGap)
                item.cardGap->setVisible(visible);
            item.row->setMatchHit(hit);
            item.name->setTextFormat(hit ? Qt::RichText : Qt::PlainText);
            item.name->setText(hit ? highlightedOutlineLabel(item.label, query) : item.label);
            item.name->setEnabled(!inactive && !inQuick);
            item.desc->setEnabled(!inactive);
            if (item.fixedStatus) {
                item.fixedStatus->setEnabled(!inactive);
                auto *lock = item.fixedStatus->findChild<QLabel *>(QStringLiteral("appMenuFixedLock"));
                lock->setPixmap(MenuIcons::pixmap(QStringLiteral("lock"),
                    inactive ? QColor(UiStyle::fluent::outlineDisabled())
                             : UiStyle::fluent::descColor(), 12));
            }

            const bool danger = item.id == QLatin1String("delete_file")
                                || item.id == QLatin1String("group_danger");
            const QColor iconColor = inactive || inQuick ? QColor(UiStyle::fluent::outlineDisabled())
                                     : danger ? QColor(UiStyle::fluent::outlineDanger())
                                              : UiStyle::fluent::textColor();
            item.icon->setPixmap(MenuIcons::pixmap(item.iconId, iconColor, 16));
            const QString level = SettingsDialog::tr("第 %1 级").arg(item.depth + 1);
            const QString reason = inactive ? SettingsDialog::tr("「%1」已关闭").arg(disabledBy)
                                            : summary;
            item.row->setAccessibleDescription(reason.isEmpty() ? level : level + u'，' + reason);
            if (item.chev) {
                item.chev->setExpanded(isExpanded(item.id),
                    SettingsDialog::tr("%1，%2，展开或收起").arg(item.label, level), !query.isEmpty());
                item.chev->setEnabled(query.isEmpty());
            }
            if (item.toggle) {
                item.toggle->setEnabled(!inactive && !inQuick);
                item.toggle->setAccessibleDescription(item.row->accessibleDescription());
                item.toggle->setToolTip(inactive || inQuick ? reason : QString());
            }
            item.row->setFocusPolicy(item.primaryControl() == item.row
                                         ? Qt::StrongFocus : Qt::ClickFocus);
        }
        mainHeader->setVisible(mainMatches || query.isEmpty());
        mainHeader->setText(SettingsDialog::tr("%1   一级主菜单   ·   %2 项")
            .arg(mainHeader->isChecked() || !query.isEmpty() ? QStringLiteral("⌄") : QStringLiteral("›"))
            .arg(mainCount));
        OutlineRowWidget *last = nullptr;
        for (const OutlineRow &item : rows) {
            if (item.row->isHidden())
                continue;
            if (last)
                last->setCardBottom(!item.mainEntry && item.depth == 0);
            if (item.cardGap)
                item.cardGap->setVisible(last != nullptr);
            last = item.row;
        }
        if (last)
            last->setCardBottom(true);
        const QMargins margins = table->layout()->contentsMargins();
        const int contentHeight = scroll->widget()->layout()->sizeHint().height();
        table->setMaximumHeight((header->isHidden() ? 0 : header->height()) + margins.top()
                                + contentHeight + margins.bottom());
    }
};

// ---------------------------------------------------------------------------
// 顶部快捷区槽位条（#88 2026-12-07）
// ---------------------------------------------------------------------------
// 一条「最多 5 格」的紧凑预览：每格 18px 线性图标 + 短标签，选中格描边，
// 悬停格浅底，空格时画一句空态说明（整行在真实菜单里会一起消失）。
// 只负责呈现与「选哪一格」，顺序 / 增删由页面上的「上移 / 下移 / 移除 / 添加」
// 驱动，写盘统一走 SettingsDialog::writeValues（与大纲开关同一条入口）。
// 顶部快捷区候选拖拽：从「候选命令」药丸拖到格子上 = 覆盖替换（满格也能换）。
class QuickSlotStrip : public QWidget
{
public:
    explicit QuickSlotStrip(QWidget *parent = nullptr) : QWidget(parent)
    {
        setObjectName(QStringLiteral("appMenuQuickStrip"));
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::StrongFocus);
        setMouseTracking(true);
        setAcceptDrops(true);
        setFixedHeight(kRailH);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    QStringList ids;
    int maxSlots = AppMenu::kMaxQuickActions;
    int selected = -1;                       // 当前选中格（-1 = 无）
    // 点格子 / 占位 → 快选（-1 = 追加新格）；点 × → 移除；拖动 → 换位；
    // 从候选药丸拖进来 → 满格覆盖替换 / 未满格插入（原型两套落点提示）。
    std::function<void(int)> onPick;
    std::function<void(int)> onRemove;
    std::function<void(int, int)> onReorder;
    std::function<void(int, const QString &, bool)> onDropCommand;
    QWidget *restoreTarget = nullptr;

    void setIds(const QStringList &next, int keepSelected)
    {
        ids = next;
        selected = ids.isEmpty() ? -1 : qBound(-1, keepSelected, int(ids.size()) - 1);
        updateGeometry();
        update();
    }

    void setMaxSlots(int n)
    {
        maxSlots = qBound(1, n, AppMenu::kMaxQuickActionsCeiling);
        updateGeometry();
        update();
    }

    QSize sizeHint() const override
    {
        return QSize(kRailPad * 2 + maxSlots * 44 + (maxSlots - 1) * kGap, kRailH);
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF rail = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);

        // 轨道（原型 .ap-quick-rail）：card-sub 底 + 虚线；有候选悬停时转实线强调。
        p.setPen(QPen(m_replaceIndex >= 0 ? UiStyle::apple::accentColor()
                                          : UiStyle::apple::lineStrongColor(),
                      1, m_replaceIndex >= 0 ? Qt::SolidLine : Qt::DashLine));
        p.setBrush(UiStyle::apple::cardSubColor());
        p.drawRoundedRect(rail, 9, 9);

        p.setFont(UiStyle::font(11));
        const QFontMetrics fm(UiStyle::font(11));

        const int cells = ids.size() + (ids.size() < maxSlots ? 1 : 0);
        if (cells == 0) {
            p.setPen(QPen(UiStyle::apple::mutedColor()));
            p.drawText(rail.adjusted(kRailPad + 4, 0, -kRailPad - 4, 0),
                       Qt::AlignLeft | Qt::AlignVCenter,
                       SettingsDialog::tr("尚未选择快捷项：这一行会整个隐藏。"));
            return;
        }

        for (int i = 0; i < cells; ++i) {
            const QRectF cell = cellRectFor(i, cells);
            const bool placeholder = i >= ids.size();
            if (placeholder) {
                const int rest = maxSlots - ids.size();
                const bool hot = i == m_hovered;
                p.setPen(QPen(hot ? UiStyle::apple::accentColor()
                                  : UiStyle::apple::lineStrongColor(),
                              1, Qt::DashLine));
                p.setBrush(hot ? QBrush(UiStyle::apple::accentSoftColor()) : QBrush(Qt::NoBrush));
                p.drawRoundedRect(cell, 8, 8);
                p.setPen(hot ? UiStyle::apple::accentColor()
                             : UiStyle::apple::mutedColor());
                const QString text = SettingsDialog::tr("+ 余 %1").arg(qMax(1, rest));
                p.drawText(cell, Qt::AlignCenter,
                           fm.elidedText(text, Qt::ElideRight, int(cell.width()) - 8));
                continue;
            }

            const QString id = ids.at(i);
            const bool danger = id == QLatin1String("delete_file")
                                || id == QLatin1String("group_danger");
            const bool draggingSrc = m_dragging && m_dragFrom == i;
            p.save();
            if (draggingSrc)
                p.setOpacity(0.35);
            p.setPen(QPen(UiStyle::apple::cardBorderColor(), 1));
            const QColor slotBg = UiStyle::isLight() ? QColor(0xf3, 0xf3, 0xf6)
                                                     : QColor(255, 255, 255, 16);
            p.setBrush(i == m_hovered ? UiStyle::apple::hoverColor() : slotBg);
            p.drawRoundedRect(cell, 8, 8);
            if (i == selected) {
                p.setPen(QPen(UiStyle::apple::accentColor(), 1.5));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(cell.adjusted(0.75, 0.75, -0.75, -0.75), 7.4, 7.4);
            }

            // 覆盖替换预览（原型 .ap-quick-slot.replace-target）：整格主题蓝 + 「替换」。
            if (m_replaceIndex == i) {
                QColor fill = UiStyle::apple::accentColor();
                fill.setAlpha(224);
                p.setPen(QPen(UiStyle::apple::accentColor(), 1.5));
                p.setBrush(fill);
                p.drawRoundedRect(cell, 8, 8);
                p.setPen(QPen(QColor(255, 255, 255), 1));
                p.setFont(UiStyle::font(11));
                p.drawText(cell, Qt::AlignCenter, SettingsDialog::tr("替换"));
                p.restore();
                continue;
            }

            const AppMenu::QuickItem *quick = AppMenu::findQuickItem(id);
            const QColor ink = danger ? UiStyle::apple::dangerColor()
                                      : UiStyle::apple::textColor();
            const QPixmap px = MenuIcons::pixmap(
                quick ? QLatin1String(quick->icon) : QStringLiteral("image"), ink, 18);
            p.drawPixmap(QPointF(cell.center().x() - 9, cell.top() + 5), px);
            p.setPen(QPen(ink));
            const QString text =
                fm.elidedText(AppMenu::quickLabel(id), Qt::ElideRight, int(cell.width()) - 6);
            p.drawText(cell.adjusted(3, 0, -3, -4), Qt::AlignHCenter | Qt::AlignBottom, text);

            // 悬停格右上角的 × （原型 .ap-slot-rm：悬停才出现）。
            if (i == m_hovered) {
                const QRectF rm = removeRectFor(cell);
                p.setPen(QPen(UiStyle::apple::mutedColor(), 1.2,
                              Qt::SolidLine, Qt::RoundCap));
                const QPointF c = rm.center();
                p.drawLine(QPointF(c.x() - 3, c.y() - 3), QPointF(c.x() + 3, c.y() + 3));
                p.drawLine(QPointF(c.x() + 3, c.y() - 3), QPointF(c.x() - 3, c.y() + 3));
            }
            p.restore();
        }

        // 插入指示：格边 2.5px 主题蓝竖条（内部换位与未满格外部拖入共用）。
        if ((m_dragging || m_dropActive) && m_insertIndex >= 0
            && !(m_dragging && (m_insertIndex == m_dragFrom
                                || m_insertIndex == m_dragFrom + 1))) {
            const qreal x = m_insertIndex >= cells
                ? cellRectFor(cells - 1, cells).right() + kGap / 2.0
                : cellRectFor(m_insertIndex, cells).left() - kGap / 2.0;
            p.setPen(QPen(UiStyle::apple::accentColor(), 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(x, rail.top() + 6), QPointF(x, rail.bottom() - 6));
        }
    }

    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton) {
            QWidget::mousePressEvent(e);
            return;
        }
        const int cells = cellCount();
        const int idx = indexAt(e->position().toPoint(), cells);
        m_pressPos = e->position().toPoint();
        m_pressed = idx;
        if (idx < 0) {
            QWidget::mousePressEvent(e);
            return;
        }
        if (idx >= ids.size()) {          // 占位格：直接进快选（追加）
            if (onPick)
                onPick(-1);
            return;
        }
        // × 命中：移出，不进入选中 / 拖动。
        if (idx == m_hovered && removeRectFor(cellRectFor(idx, cells))
                                    .adjusted(-2, -2, 2, 2)
                                    .contains(e->position())) {
            if (onRemove)
                onRemove(idx);
            m_pressed = -1;
            return;
        }
        if (selected != idx) {
            selected = idx;
            update();
        }
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        const int cells = cellCount();
        const int idx = indexAt(e->position().toPoint(), cells);
        if (idx != m_hovered) {
            m_hovered = idx;
            update();
        }
        if (m_pressed >= 0 && m_pressed < ids.size()) {
            if (!m_dragging
                && (e->position().toPoint() - m_pressPos).manhattanLength() > 6) {
                m_dragging = true;
                m_dragFrom = m_pressed;
            }
            if (m_dragging) {
                const int insert = rect().contains(e->position().toPoint())
                    ? insertIndexAt(e->position().x(), cells) : -1;
                if (insert != m_insertIndex) {
                    m_insertIndex = insert;
                    update();
                }
            }
        }
        QWidget::mouseMoveEvent(e);
    }

    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton) {
            QWidget::mouseReleaseEvent(e);
            return;
        }
        const bool wasDragging = m_dragging;
        const int from = m_dragFrom;
        const int to = m_insertIndex;
        const int pressed = m_pressed;
        m_dragging = false;
        m_dragFrom = -1;
        m_insertIndex = -1;
        m_pressed = -1;
        if (wasDragging) {
            update();
            if (from < 0)
                return;
            const QPoint globalDrop = e->globalPosition().toPoint();
            if (restoreTarget && restoreTarget->rect().contains(restoreTarget->mapFromGlobal(globalDrop))) {
                if (onRemove)
                    onRemove(from);
            } else if (to >= 0 && rect().contains(e->position().toPoint()) && onReorder) {
                const int destination = qMin(to > from ? to - 1 : to, int(ids.size()) - 1);
                if (destination != from)
                    onReorder(from, destination);
            }
            return;
        }
        if (pressed >= 0 && pressed < ids.size() && pressed == selected && onPick)
            onPick(pressed);   // 单击已选格 → 快选替换
        else if (pressed >= 0 && pressed < ids.size())
            update();
    }

    void leaveEvent(QEvent *e) override
    {
        m_hovered = -1;
        update();
        QWidget::leaveEvent(e);
    }

    void keyPressEvent(QKeyEvent *e) override
    {
        if (ids.isEmpty()) {
            if ((e->key() == Qt::Key_Enter || e->key() == Qt::Key_Return
                 || e->key() == Qt::Key_Space) && onPick) {
                onPick(-1);
                return;
            }
            QWidget::keyPressEvent(e);
            return;
        }
        int next = selected;
        switch (e->key()) {
        case Qt::Key_Left:  next = qMax(0, selected - 1); break;
        case Qt::Key_Right: next = qMin(int(ids.size()) - 1, selected + 1); break;
        case Qt::Key_Home:  next = 0; break;
        case Qt::Key_End:   next = int(ids.size()) - 1; break;
        case Qt::Key_Delete:
            if (selected >= 0 && onRemove)
                onRemove(selected);
            e->accept();
            return;
        case Qt::Key_Enter:
        case Qt::Key_Return:
        case Qt::Key_Space:
            if (onPick)
                onPick(selected);
            e->accept();
            return;
        default: QWidget::keyPressEvent(e); return;
        }
        selected = next;
        update();
        e->accept();
    }

    void focusInEvent(QFocusEvent *e) override
    {
        QWidget::focusInEvent(e);
        update();
    }

    void focusOutEvent(QFocusEvent *e) override
    {
        QWidget::focusOutEvent(e);
        update();
    }

    void dragEnterEvent(QDragEnterEvent *e) override
    {
        if (!e->source() || !AppMenu::isQuickCandidate(outlineDragCommand(e->mimeData()))) {
            e->ignore();
            return;
        }
        updateExternalDrop(e->position().x());
        e->acceptProposedAction();
    }

    void dragMoveEvent(QDragMoveEvent *e) override
    {
        if (!e->source() || !AppMenu::isQuickCandidate(outlineDragCommand(e->mimeData()))) {
            e->ignore();
            return;
        }
        updateExternalDrop(e->position().x());
        e->acceptProposedAction();
    }

    void dragLeaveEvent(QDragLeaveEvent *e) override
    {
        m_replaceIndex = -1;
        m_insertIndex = -1;
        m_dropActive = false;
        update();
        QWidget::dragLeaveEvent(e);
    }

    void dropEvent(QDropEvent *e) override
    {
        const QString cmd = outlineDragCommand(e->mimeData());
        const bool replace = m_replaceIndex >= 0;
        const int index = replace ? m_replaceIndex : m_insertIndex;
        m_replaceIndex = -1;
        m_insertIndex = -1;
        m_dropActive = false;
        update();
        if (e->source() && AppMenu::isQuickCandidate(cmd) && onDropCommand) {
            onDropCommand(index, cmd, replace);
            e->acceptProposedAction();
        }
    }

private:
    // 外部候选拖入：满格时落在格子上 → 覆盖替换（整格蓝底「替换」）；
    // 未满格时按格子中线 → 在格间插入（主题蓝竖线）。
    void updateExternalDrop(qreal x)
    {
        const bool full = ids.size() >= maxSlots;
        m_dropActive = true;
        if (full) {
            m_insertIndex = -1;
            m_replaceIndex = dropIndexAt(x);
        } else {
            m_replaceIndex = -1;
            m_insertIndex = externalInsertIndexAt(x);
        }
        update();
    }

    int externalInsertIndexAt(qreal x) const
    {
        const int cells = cellCount();
        for (int i = 0; i < ids.size(); ++i) {
            const QRectF cell = cellRectFor(i, cells);
            if (x < cell.center().x())
                return i;
        }
        return ids.size();
    }

    int cellCount() const { return ids.size() + (ids.size() < maxSlots ? 1 : 0); }

    QRectF cellRectFor(int index, int cells) const
    {
        const qreal avail = width() - 2.0 * kRailPad;
        const qreal cellW = (avail - (cells - 1) * kGap) / qMax(1, cells);
        return QRectF(kRailPad + index * (cellW + kGap),
                      (height() - kSlotH) / 2.0, cellW, kSlotH);
    }

    QRectF removeRectFor(const QRectF &cell) const
    {
        return QRectF(cell.right() - 18, cell.top() + 2, 16, 16);
    }

    int indexAt(const QPoint &pos, int cells) const
    {
        for (int i = 0; i < cells; ++i) {
            if (cellRectFor(i, cells).contains(pos))
                return i;
        }
        return -1;
    }

    // 内部拖动：插入到第 i 格之前（count = 末尾追加）。
    int insertIndexAt(qreal x, int cells) const
    {
        for (int i = 0; i < cells; ++i) {
            const QRectF cell = cellRectFor(i, cells);
            if (x < cell.center().x())
                return i;
        }
        return ids.size();
    }

    // 外部候选拖入：落在哪一格就替换哪一格；落在轨道空白则追加。
    int dropIndexAt(qreal x) const
    {
        const int cells = cellCount();
        for (int i = 0; i < cells; ++i) {
            const QRectF cell = cellRectFor(i, cells);
            if (x < cell.right())
                return i;
        }
        return qMax(0, cells - 1);
    }

    static constexpr int kRailH = 58;    // 58 = 5 + 46 + 5 + 描边
    static constexpr int kRailPad = 5;
    static constexpr int kGap = 6;
    static constexpr int kSlotH = 46;
    int m_hovered = -1;
    int m_pressed = -1;
    int m_dragFrom = -1;
    int m_insertIndex = -1;
    int m_replaceIndex = -1;
    bool m_dragging = false;
    bool m_dropActive = false;
    QPoint m_pressPos;
};


} // namespace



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

void SettingsDialog::buildAppMenuSections(QWidget *page)
{
    m_appMenuPage = page;
    m_appMenuPageIndex = m_pages.indexOf(page);
    auto *pageLay = qobject_cast<QVBoxLayout *>(page->layout());
    const auto st = std::make_shared<OutlineState>();
    QSettings &settings = Config::instance().settings();

    // ===================== 顶部快捷区（#110 吸顶快捷图标栏）=====================
    // 位置：大纲与预览之上的一整块（不随右侧卡片滚动，即「吸顶」）。
    // 构成：查找框 + 「顶栏 5 格 / 6 格」分段控制器 → 快捷格轨道 → 候选命令药丸。
    // 交互：点格子弹出快选替换（满格也能直接换）、左右拖动换位、右上角 × 移出、
    //       候选药丸直接点到格子里或拖到格子上覆盖替换。
    // 数据：唯一真源 config/appmenu/quick_actions（归一化 + Config 读写），
    //       上限 config/appmenu/quick_max（5 / 6）；改动即时写盘，与「保存设置 /
    //       取消」口径一致（都是即时生效项）。
    auto *findHost = new QWidget(page);
    auto *findLay = new QHBoxLayout(findHost);
    findLay->setContentsMargins(0, 0, 0, 10);
    findLay->setSpacing(10);
    st->find = new QLineEdit(findHost);
    st->find->setObjectName(QStringLiteral("appMenuFind"));
    st->find->setPlaceholderText(tr("查找菜单项（如：旋转、复制、原大…）"));
    st->find->setMinimumWidth(180);
    st->find->setFixedHeight(30);
    st->find->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    st->find->setAccessibleName(tr("查找菜单项"));
    st->searchIcon = st->find->addAction(QIcon(), QLineEdit::LeadingPosition);
    connect(st->searchIcon, &QAction::triggered, st->find,
            [find = st->find]() { find->setFocus(Qt::MouseFocusReason); });
    st->clearSearch = st->find->addAction(QIcon(), QLineEdit::TrailingPosition);
    st->clearSearch->setObjectName(QStringLiteral("appMenuClearSearch"));
    st->clearSearch->setText(tr("清除查找"));
    st->clearSearch->setVisible(false);
    connect(st->clearSearch, &QAction::triggered, st->find, &QLineEdit::clear);
    st->count = new QLabel(findHost);
    st->count->setObjectName(QStringLiteral("appMenuMatch"));
    findLay->addWidget(st->find, 1);
    findLay->addWidget(st->count, 0, Qt::AlignVCenter);

    auto *maxSeg = new AppleSegmentedControl(findHost);
    maxSeg->addItem(QStringLiteral("5"), tr("顶栏 5 格"));
    maxSeg->addItem(QStringLiteral("6"), tr("6 格"));
    maxSeg->setValue(QString::number(Config::instance().appMenuQuickMax()));
    maxSeg->setAccessibleName(tr("顶部快捷图标栏上限"));
    maxSeg->setToolTip(tr("快捷图标栏最多显示几格：5 格更紧凑，6 格可再放一个常用项"));
    findLay->addWidget(maxSeg, 0, Qt::AlignVCenter);

    auto *quickSec = new QFrame(page);
    quickSec->setAttribute(Qt::WA_StyledBackground);
    quickSec->setObjectName(QStringLiteral("appMenuQuickCard"));
    auto *quickSecLay = new QVBoxLayout(quickSec);
    quickSecLay->setContentsMargins(0, 8, 0, 0);
    quickSecLay->setSpacing(0);

    auto *quickHead = new QWidget(quickSec);
    auto *quickHeadLay = new QHBoxLayout(quickHead);
    quickHeadLay->setContentsMargins(12, 0, 12, 0);
    quickHeadLay->setSpacing(8);
    auto *quickTitle = new QLabel(tr("顶部快捷图标栏"), quickHead);
    quickTitle->setObjectName(QStringLiteral("appMenuQuickTitle"));
    quickHeadLay->addWidget(quickTitle);
    auto *countLab = new QLabel(quickHead);
    countLab->setObjectName(QStringLiteral("appMenuQuickMeta"));
    quickHeadLay->addWidget(countLab);
    quickHeadLay->addStretch(1);
    auto *pinnedLab = new QLabel(tr("常驻吸顶"), quickHead);
    pinnedLab->setObjectName(QStringLiteral("appMenuQuickMeta"));
    quickHeadLay->addWidget(pinnedLab);
    quickSecLay->addWidget(quickHead);
    quickSecLay->addSpacing(6);

    auto *quickCard = new QFrame(quickSec);
    quickCard->setObjectName(QStringLiteral("appMenuQuickInner"));
    auto *quickCardLay = new QVBoxLayout(quickCard);
    quickCardLay->setContentsMargins(9, 8, 9, 10);
    quickCardLay->setSpacing(6);
    quickSecLay->addWidget(quickCard);

    auto *strip = new QuickSlotStrip(quickCard);
    strip->setAccessibleName(tr("顶部快捷图标栏"));
    strip->setToolTip(tr("点击格子快选替换；按住左右拖动换位；右上角 × 移出"));
    quickCardLay->addWidget(strip);

    // The pinned controls belong to the left column. Preview starts at the
    // same vertical position and is independent of the outline scroll.

    // 统一提交：归一化（按当前上限）→ 写盘（失败弹一次）→ 刷新轨道 / 候选 / 预览。
    std::function<void(const QStringList &, int)> commitQuick;
    std::function<void(int)> refreshQuick;

    refreshQuick = [=](int keepSelected) {
        const QStringList ids = Config::instance().appMenuQuickActions();
        const int maxQuick = Config::instance().appMenuQuickMax();
        strip->setMaxSlots(maxQuick);
        strip->setIds(ids, keepSelected);
        countLab->setText(tr("%1 / %2 格 · 常驻吸顶").arg(ids.size()).arg(maxQuick));
        pinnedLab->setText(ids.size() >= maxQuick ? tr("满格可替换")
                                                  : tr("点击添加"));
        pinnedLab->setToolTip(ids.size() >= maxQuick
                                  ? tr("拖到任意格可覆盖替换 · 点击格子可快选")
                                  : tr("拖入或点「+」添加 · 点击格子可替换"));
        if (m_appMenuPageIndex >= 0 && m_appMenuPageIndex < m_tabs.size()) {
            auto *nav = m_tabs.at(m_appMenuPageIndex);
            nav->setProperty("quickSlotCount", maxQuick);
            nav->update();
        }
        if (maxSeg->value() != QString::number(maxQuick))
            maxSeg->setValue(QString::number(maxQuick));
    };

    commitQuick = [=](const QStringList &want, int keepSelected) {
        const QStringList normalized =
            AppMenu::normalizeQuickActions(want, Config::instance().appMenuQuickMax());
        QString error;
        if (!writeValues({{QStringLiteral("appmenu/quick_actions"),
                           normalized.join(QLatin1Char(','))}}, false, &error)) {
            QMessageBox::warning(this, tr("查看器右键菜单"), error);
        }
        refreshQuick(keepSelected);
        refreshAppMenuPreview(false);
        if (st->table) {
            st->refresh();   // 大纲行的「在顶部快捷区」说明随内容变化
        }
    };

    // 快选菜单（免拖拽）：列出候选命令，当前格已有的那项不再重复列；
    // 已进入其他格的灰显，避免同一个命令占两格。
    const auto stylePicker = [](QMenu &menu) {
        menu.setAttribute(Qt::WA_TranslucentBackground, true);
        menu.setStyleSheet(QStringLiteral(
            "QMenu{background:%1;border:1px solid %2;border-radius:10px;padding:4px;}"
            "QMenu::item{height:24px;padding:0 10px;border-radius:6px;font-size:12px;color:%3;}"
            "QMenu::item:selected{background:%4;color:#ffffff;}"
            "QMenu::item:disabled{color:%5;}"
            "QMenu::separator{height:1px;background:%6;margin:4px 8px;}")
            .arg(UiStyle::isLight() ? QStringLiteral("#FCFCFE") : QStringLiteral("#26262A"),
                 QString::fromLatin1(UiStyle::apple::lineStrong()),
                 QString::fromLatin1(UiStyle::apple::text()),
                 QString::fromLatin1(UiStyle::apple::accent()),
                 QString::fromLatin1(UiStyle::apple::dim()),
                 QString::fromLatin1(UiStyle::apple::line())));
    };
    auto showPicker = [=](int slotIndex) {
        QMenu menu(this);
        menu.setObjectName(QStringLiteral("appMenuQuickPicker"));
        stylePicker(menu);
        const QStringList ids = Config::instance().appMenuQuickActions();
        const QString current = (slotIndex >= 0 && slotIndex < ids.size())
                                    ? ids.at(slotIndex) : QString();
        const QColor ink = UiStyle::apple::textColor();
        for (const AppMenu::QuickItem &item : AppMenu::kQuickCandidates) {
            const QString id = QLatin1String(item.id);
            QAction *act = menu.addAction(
                QIcon(MenuIcons::pixmap(QLatin1String(item.icon), ink, 16)),
                AppMenu::quickLabel(id));
            act->setData(id);
            act->setEnabled(slotIndex >= 0 || !ids.contains(id));
            act->setCheckable(id == current);
            act->setChecked(id == current);
        }
        QAction *removeAct = nullptr;
        if (slotIndex >= 0) {
            menu.addSeparator();
            removeAct = menu.addAction(tr("移出快捷栏"));
            removeAct->setData(QStringLiteral("__remove__"));
        }
        QAction *chosen = menu.exec(QCursor::pos());
        if (!chosen)
            return;
        if (chosen == removeAct) {
            QStringList next = ids;
            if (slotIndex < next.size()) {
                next.removeAt(slotIndex);
                commitQuick(next, qMin(slotIndex, int(next.size()) - 1));
            }
            return;
        }
        const QString id = chosen->data().toString();
        if (id.isEmpty())
            return;
        QStringList next = ids;
        if (slotIndex >= 0 && slotIndex < next.size()) {
            const int other = next.indexOf(id);
            if (other >= 0)
                next.swapItemsAt(slotIndex, other);
            else
                next[slotIndex] = id;
        } else if (!next.contains(id)) {
            next.append(id);
        }
        commitQuick(next, slotIndex >= 0 ? slotIndex : int(next.size()) - 1);
    };

    strip->onPick = [showPicker](int index) { showPicker(index); };
    strip->onRemove = [=](int index) {
        QStringList ids = Config::instance().appMenuQuickActions();
        if (index < 0 || index >= ids.size())
            return;
        ids.removeAt(index);
        commitQuick(ids, qMin(index, int(ids.size()) - 1));
    };
    strip->onReorder = [=](int from, int to) {
        QStringList ids = Config::instance().appMenuQuickActions();
        if (from < 0 || from >= ids.size() || to < 0 || to >= ids.size() || from == to)
            return;
        ids.move(from, to);
        commitQuick(ids, to);
    };
    strip->onDropCommand = [=](int index, const QString &cmd, bool replace) {
        if (!AppMenu::isQuickCandidate(cmd))
            return;
        QStringList ids = Config::instance().appMenuQuickActions();
        const int maxQuick = Config::instance().appMenuQuickMax();
        const int existing = ids.indexOf(cmd);
        int keep = index;
        if (replace) {
            if (index < 0 || index >= ids.size())
                return;
            if (existing == index)
                return;
            if (existing >= 0)
                ids.swapItemsAt(existing, index);
            else
                ids[index] = cmd;
            keep = index;
        } else {
            if (existing >= 0) {
                ids.removeAt(existing);
                const int at = qBound(0, index, int(ids.size()));
                ids.insert(at, cmd);
                keep = at;
            } else {
                if (ids.size() >= maxQuick) {
                    // 状态过期兜底：按满格替换处理，不静默丢项。
                    if (index < 0 || index >= ids.size())
                        return;
                    ids[index] = cmd;
                    keep = index;
                } else {
                    const int at = qBound(0, index, int(ids.size()));
                    ids.insert(at, cmd);
                    keep = at;
                }
            }
        }
        commitQuick(ids, keep);
    };
    maxSeg->onChange = [=](const QString &value) {
        // 上限切换即时落盘：缩小到 5 格时，第 6 项由归一化自然移回正文。
        Config::instance().setAppMenuQuickMax(value.toInt());
        refreshQuick(-1);
        refreshAppMenuPreview(false);
        if (st->table)
            st->refresh();
    };
    refreshQuick(-1);
    // ===================== 顶部快捷区（结束） =====================



    // 2026-11-17 注释精简：分组只数个数、父组只罗列子项、叶子只换说法的一律不写说明；
    // 常驻说明只留三类——父组关闭后的影响、固定项不能关的原因、随某总开关显隐的依赖。
    auto descFor = [this](const QString &id, AppMenu::Kind kind) -> QString {
        if (kind == AppMenu::Section || kind == AppMenu::Group)
            return {};
        if (kind == AppMenu::Fixed)
            return tr("固定项不提供开关；关闭所属分组时一并隐藏。");
        if (id == QLatin1String("copy_clipboard")) {
            return tr("同时遵循已有的剪贴板入口设置。");
        }
        if (id == QLatin1String("parent_nav")) {
            return tr("关闭后仍可展开查看命令。");
        }
        if (id == QLatin1String("delete_file")) {
            return tr("随「危险操作」总开关显示。");
        }
        if (id == QLatin1String("copy_folder")) {
            return tr("执行参数，随「复制更多」显隐。");
        }
        if (id == QLatin1String("open_editor")) {
            return tr("执行参数，随「打开方式」显隐。");
        }
        return {};
    };

    auto *reset = new QPushButton(tr("恢复默认菜单"), m_pageActionHost);
    reset->setObjectName(QStringLiteral("btnResetAppMenu"));
    reset->setFixedHeight(kGenCtrlH);
    reset->setCursor(Qt::PointingHandCursor);
    // 只在右键菜单页出现（selectPage 按页切换），不跟着动作位漏到其它页。
    reset->setVisible(m_appMenuPageIndex >= 0
                      && m_stack && m_stack->currentIndex() == m_appMenuPageIndex);
    m_btnResetAppMenu = reset;
    m_pageActionHost->layout()->addWidget(reset);

    // 查找框与「5 格 / 6 格」分段控制器在吸顶区已经建好（#110），这里只把它
    // 留给页面顶部的固定行，不再塞进左侧滚动列。
    pageLay->setContentsMargins(0, 0, 0, 0);
    auto *bodySplit = new QWidget(page);
    auto *bodySplitLay = new QHBoxLayout(bodySplit);
    bodySplitLay->setContentsMargins(0, 0, 0, 0);
    bodySplitLay->setSpacing(0);

    auto *leftCol = new QWidget(bodySplit);
    auto *leftLay = new QVBoxLayout(leftCol);
    leftLay->setContentsMargins(18, 12, 18, 12);
    leftLay->setSpacing(0);
    bodySplitLay->addWidget(leftCol, 1);
    leftLay->addWidget(findHost);
    leftLay->addWidget(quickSec);
    leftLay->addSpacing(12);

    auto *table = new QFrame(leftCol);
    table->setObjectName(QStringLiteral("appMenuSurface"));
    st->table = table;
    auto *tableLay = new QVBoxLayout(table);
    tableLay->setContentsMargins(1, 1, 1, 1);
    tableLay->setSpacing(0);
    leftLay->addWidget(table, 1);

    auto *head = new QWidget(table);
    head->setObjectName(QStringLiteral("appMenuColumnHeader"));
    st->header = head;
    head->setFixedHeight(31);
    tableLay->addWidget(head);
    head->hide();
    auto *headLay = new QHBoxLayout(head);
    headLay->setContentsMargins(13, 0, kOutlineRight + kOutlineScrollWidth, 1);
    headLay->setSpacing(kOutlineGap);
    st->nameHead = new QLabel(tr("菜单项"), head);
    headLay->addWidget(st->nameHead);
    headLay->addWidget(new QLabel(tr("说明 / 状态"), head), 1);
    auto *visibility = new QLabel(tr("可见性"), head);
    const int controlsWidth = qMax(72, visibility->sizeHint().width());
    visibility->setFixedWidth(controlsWidth);
    visibility->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    headLay->addWidget(visibility);

    st->scroll = new OutlineScroll(table);
    m_appMenuOutline = st->scroll;
    strip->restoreTarget = st->scroll->viewport();
    auto *body = new QWidget;
    auto *bodyLay = new QVBoxLayout(body);
    bodyLay->setContentsMargins(0, 0, 0, 0);
    bodyLay->setSpacing(0);
    auto *mainDrop = new QPushButton(body);
    mainDrop->setObjectName(QStringLiteral("appMenuMainDrop"));
    mainDrop->setFixedHeight(40);
    mainDrop->setCheckable(true);
    mainDrop->setChecked(true);
    mainDrop->setToolTip(tr("将任意命令拖到这里，可提升到一级主菜单末尾"));
    bodyLay->addWidget(mainDrop);
    st->mainHeader = mainDrop;
    st->sectionSwitches = new QCheckBox(tr("显示分组总开关"), body);
    connect(mainDrop, &QPushButton::toggled, this, [st]() { st->refresh(); });
    connect(st->sectionSwitches, &QCheckBox::toggled, this, [st]() { st->refresh(); });
    st->scroll->promotionTarget = mainDrop;
    st->layout = appMenuLayoutFromConfig();

    const auto commitLayout = [this, st](const AppMenu::Layout &wanted) {
        const AppMenu::Layout normalized =
            AppMenu::normalizeLayout(wanted.order, wanted.parents);
        QString error;
        const QString promoted =
            AppMenu::promotedFromLayout(normalized).join(QLatin1Char(','));
        if (!writeValues({{QStringLiteral("appmenu/layout_order"),
                           AppMenu::serializeLayoutOrder(normalized)},
                          {QStringLiteral("appmenu/layout_parent"),
                           AppMenu::serializeLayoutParents(normalized)},
                          {QStringLiteral("appmenu/promoted_actions"), promoted}},
                         false, &error)) {
            QMessageBox::warning(this, tr("查看器右键菜单"), error);
            return;
        }
        st->layout = normalized;
        // 拖放源行控件在 QDrag::exec 调用栈上：重建大纲延后一拍，避免同步销毁
        // 发送者；写盘与 st->layout 已经生效，下一拍刷新界面。
        QTimer::singleShot(0, this, [this, st]() {
            if (st->rebuildOutline)
                st->rebuildOutline();
            st->refresh();
            refreshAppMenuPreview(false);
        });
    };

    const auto setPromotion = [this, st, commitLayout](const QString &id, bool promote) {
        const AppMenu::Node *node = AppMenu::find(id);
        if (!node || !AppMenu::canReparentNode(id))
            return;
        const bool currentlyMain = AppMenu::isMainEntryNode(*node, st->layout);
        if (promote == currentlyMain)
            return;
        AppMenu::Layout next = st->layout;
        if (promote)
            next.parents.insert(id, QStringLiteral("main"));
        else
            next.parents.remove(id);
        commitLayout(next);
    };

    // #110 大纲拖拽落点：同卡片上下调顺序、跨卡片升降级、拖到折叠分组标题上
    // 落入并展开；最多两级，Parent 结构项只允许同容器内换位，settings 固定一级。
    const auto moveOutlineItem = [this, st, commitLayout](
                                     const QString &id, const QString &targetId,
                                     bool after) {
        const AppMenu::Node *node = AppMenu::find(id);
        if (!node || node->kind == AppMenu::Section || node->kind == AppMenu::Group)
            return;
        if (id == targetId)
            return;
        AppMenu::Layout next = st->layout;
        QString targetContainer;
        QString anchorId = targetId;
        bool insertAfter = after;
        if (targetId.isEmpty()) {
            targetContainer = QStringLiteral("main");
            const auto mains = AppMenu::sortedChildren(QStringLiteral("main"), next);
            anchorId.clear();
            for (const AppMenu::Node *m : mains) {
                if (QLatin1String(m->id) != id)
                    anchorId = QLatin1String(m->id);
            }
            insertAfter = true;
        } else {
            const AppMenu::Node *tn = AppMenu::find(targetId);
            if (!tn)
                return;
            if (tn->kind == AppMenu::Group) {
                targetContainer = targetId;
                const auto kids = AppMenu::sortedChildren(targetId, next);
                anchorId = targetId;
                for (const AppMenu::Node *k : kids) {
                    if (QLatin1String(k->id) != id)
                        anchorId = QLatin1String(k->id);
                }
                insertAfter = true;
            } else {
                targetContainer = AppMenu::rowContainerId(targetId, next);
                anchorId = targetId;
                insertAfter = after;
            }
        }
        const QString currentContainer =
            AppMenu::isMainEntryNode(*node, next)
                ? QStringLiteral("main")
                : AppMenu::rowContainerId(id, next);
        if (node->kind == AppMenu::Parent && targetContainer != currentContainer)
            return;
        if (AppMenu::isCriticalEntry(id) && targetContainer != QLatin1String("main"))
            return;
        if (targetContainer != currentContainer
            && !AppMenu::canMoveToContainer(id, targetContainer)) {
            return;
        }
        const QString factoryParent = QLatin1String(node->parent);
        if (targetContainer == QLatin1String("main")) {
            const AppMenu::Node *fp = AppMenu::find(factoryParent);
            if (fp && fp->kind == AppMenu::Section)
                next.parents.remove(id);
            else
                next.parents.insert(id, QStringLiteral("main"));
        } else if (factoryParent == targetContainer) {
            next.parents.remove(id);
        } else {
            next.parents.insert(id, targetContainer);
        }
        next.order.removeAll(id);
        if (!anchorId.isEmpty() && anchorId != id) {
            const int idx = next.order.indexOf(anchorId);
            if (idx >= 0)
                next.order.insert(idx + (insertAfter ? 1 : 0), id);
            else
                next.order.append(id);
        } else {
            next.order.append(id);
        }
        if (targetContainer != QLatin1String("main")) {
            if (const AppMenu::Node *tc = AppMenu::find(targetContainer);
                tc && tc->kind == AppMenu::Group) {
                st->expanded.insert(targetContainer, true);
                QSettings &settings = Config::instance().settings();
                settings.setValue(QStringLiteral("ui/appmenu_expanded/") + targetContainer,
                                  true);
            }
        }
        commitLayout(next);
    };
    st->scroll->onPromote = [setPromotion](const QString &id) { setPromotion(id, true); };
    st->scroll->onMoveRow = [moveOutlineItem](const QString &id, const QString &targetId,
                                              bool after) {
        moveOutlineItem(id, targetId, after);
    };
    st->scroll->setWidget(body);
    tableLay->addWidget(st->scroll, 1);

    // —— 右侧常驻一级预览列 ——
    auto *previewHost = new QWidget(bodySplit);
    auto *previewHostLay = new QVBoxLayout(previewHost);
    previewHostLay->setContentsMargins(0, 0, 0, 0);
    previewHostLay->setSpacing(6);
    {
        // 右列头（规格 §3.1 / 图 01）：标题 + 一句用法 + 菜单小标题
        auto *title = new QLabel(tr("实时预览 · 毛玻璃右键菜单"), previewHost);
        title->setObjectName(QStringLiteral("appMenuPreviewTitle"));
        previewHostLay->addWidget(title);
        auto *hint = new QLabel(tr("点击预览项定位左侧卡片 · 点分组展开二级"), previewHost);
        hint->setObjectName(QStringLiteral("appMenuPreviewHint"));
        hint->setWordWrap(true);
        previewHostLay->addWidget(hint);
        // 小标题在短窗口隐藏（900/1068 的高度不足以同时容纳 15 行菜单）
        auto *captionHost = new QWidget(previewHost);
        captionHost->setObjectName(QStringLiteral("appMenuPreviewCaption"));
        auto *captionLay = new QVBoxLayout(captionHost);
        captionLay->setContentsMargins(0, 0, 0, 0);
        captionLay->setSpacing(0);
        captionLay->addSpacing(10);
        auto *caption = new QLabel(tr("查看器右键菜单"), captionHost);
        caption->setObjectName(QStringLiteral("appMenuPreviewHint"));
        captionLay->addWidget(caption);
        captionHost->hide();
        previewHostLay->addWidget(captionHost);
    }
    m_appMenuPreview = new AppMenuPreview(previewHost);
    m_appMenuPreview->setObjectName(QStringLiteral("appMenuPreview"));
    // 短窗口（900×660）时预览自身滚动，菜单行高与命中区不变
    auto *previewScroll = new QScrollArea(previewHost);
    previewScroll->setObjectName(QStringLiteral("appMenuPreviewScroll"));
    previewScroll->setFrameShape(QFrame::NoFrame);
    previewScroll->setWidgetResizable(true);
    previewScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    previewScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    previewScroll->viewport()->setAutoFillBackground(false);
    previewScroll->setStyleSheet(
        QStringLiteral("QScrollArea#appMenuPreviewScroll{background:transparent;border:0;}"));
    previewScroll->setWidget(m_appMenuPreview);
    previewHostLay->addWidget(previewScroll, 1);
    previewHost->setObjectName(QStringLiteral("appMenuPreviewColumn"));
    previewHost->setAttribute(Qt::WA_StyledBackground);
    previewHostLay->setContentsMargins(14, 16, 14, 14);
    bodySplitLay->addWidget(previewHost);

    pageLay->addWidget(bodySplit, 1);

    st->empty = new QLabel(tr("没有匹配的菜单项"), body);
    st->empty->setObjectName(QStringLiteral("appMenuDescription"));
    st->empty->setAlignment(Qt::AlignCenter);
    st->empty->setMinimumHeight(70);
    st->empty->hide();

    const auto buildRows = [=]() {
        while (QLayoutItem *li = bodyLay->takeAt(0))
            delete li;
        // 先清空索引再销毁旧行：删除带焦点控件会同步触发 focusChanged，
        // 回调里按 st->rows 查行；旧指针留在表里会踩到已释放内存。
        QVector<QPair<QWidget *, QWidget *>> oldWidgets;
        oldWidgets.reserve(st->rows.size());
        for (const OutlineRow &old : std::as_const(st->rows))
            oldWidgets.append({ old.cardGap, old.row });
        st->rows.clear();
        for (const auto &pair : std::as_const(oldWidgets)) {
            delete pair.first;
            delete pair.second;
        }
        bodyLay->addWidget(mainDrop);

        const AppMenu::Layout layout = st->layout;
        const int controlsWidthLocal = controlsWidth;

        auto makeRow = [&](const AppMenu::Node *node, const QString &parentId, int depth,
                           bool mainEntry) -> OutlineRow {
            OutlineRow item;
            item.id = QLatin1String(node->id);
            item.parentId = parentId;
            item.label = AppMenu::label(item.id);
            item.iconId = QLatin1String(node->icon);
            item.depth = depth;
            item.group = node->kind == AppMenu::Section || node->kind == AppMenu::Group;
            item.sectionSwitch = node->kind == AppMenu::Section;
            item.mainEntry = mainEntry;
            item.movable = node->kind != AppMenu::Section && node->kind != AppMenu::Group;
            item.summary = descFor(item.id, node->kind);
            if (depth == 0 && !item.mainEntry) {
                item.cardGap = new QWidget(body);
                item.cardGap->setFixedHeight(10);
            }
            item.row = new OutlineRowWidget(depth == 0 && !item.mainEntry, body);
            if (item.mainEntry)
                item.row->setMinimumHeight(36);
            item.row->setObjectName(QStringLiteral("appMenuRow"));
            item.row->setProperty("appMenuId", item.id);
            item.row->setProperty("outlineGrip", item.mainEntry);
            item.row->setAccessibleName(item.label);
            auto *rowLayout = new QHBoxLayout(item.row);
            rowLayout->setContentsMargins(item.mainEntry ? 25 : kOutlineLeft + depth * kOutlineIndent,
                                          2, kOutlineRight, 2);
            rowLayout->setSpacing(kOutlineGap);

            item.nameCell = new QWidget(item.row);
            auto *nameLay = new QHBoxLayout(item.nameCell);
            nameLay->setContentsMargins(0, 0, 0, 0);
            nameLay->setSpacing(4);
            const bool hasChildren = !AppMenu::sortedChildren(item.id, layout).isEmpty();
            if (item.mainEntry) {
                // The grip occupies the disclosure column for first-level commands.
            } else if (item.sectionSwitch || !hasChildren) {
                nameLay->addSpacing(kOutlineChevronSize);
            } else {
                item.chev = new OutlineChevron(item.nameCell);
                nameLay->addWidget(item.chev);
                if (!st->expanded.contains(item.id)) {
                    st->expanded.insert(item.id, Config::instance().settings().value(
                        QStringLiteral("ui/appmenu_expanded/") + item.id, false).toBool());
                }
                connect(item.chev, &QAbstractButton::clicked, this, [st, id = item.id]() {
                    if (!st->query.isEmpty())
                        return;
                    const bool expanded = !st->isExpanded(id);
                    st->expanded.insert(id, expanded);
                    QSettings &settings = Config::instance().settings();
                    settings.setValue(QStringLiteral("ui/appmenu_expanded/") + id, expanded);
                    settings.sync();
                    st->refresh();
                });
            }
            item.icon = new QLabel(item.nameCell);
            item.icon->setFixedSize(16, 16);
            nameLay->addWidget(item.icon);
            item.name = new QLabel(item.label, item.nameCell);
            item.name->setObjectName(!item.mainEntry && (depth == 0 || node->kind == AppMenu::Group)
                                         ? QStringLiteral("appMenuBranchName")
                                         : QStringLiteral("appMenuName"));
            item.name->setWordWrap(true);
            nameLay->addWidget(item.name, 1);
            rowLayout->addWidget(item.nameCell);

            item.desc = new QLabel(item.summary, item.row);
            item.desc->setObjectName(QStringLiteral("appMenuDescription"));
            item.desc->setWordWrap(!item.mainEntry);
            if (item.mainEntry) {
                nameLay->setSpacing(7);
                nameLay->setStretchFactor(item.name, 0);
                nameLay->addWidget(item.desc, 0, Qt::AlignVCenter);
                nameLay->addStretch();
                rowLayout->setStretchFactor(item.nameCell, 1);
            } else {
                rowLayout->addWidget(item.desc, 1);
            }

            const bool canPin = !item.group && AppMenu::isQuickCandidate(item.id);
            const bool canPromoteLayout =
                !item.group && !item.mainEntry && AppMenu::canReparentNode(item.id);
            if (canPin || canPromoteLayout) {
                auto *actionHost = new QWidget(item.row);
                auto *actionLayout = new QHBoxLayout(actionHost);
                actionLayout->setContentsMargins(0, 0, 0, 0);
                actionLayout->setSpacing(4);
                QSizePolicy actionPolicy = actionHost->sizePolicy();
                actionPolicy.setRetainSizeWhenHidden(true);
                actionHost->setSizePolicy(actionPolicy);
                rowLayout->addWidget(actionHost);
                item.row->setQuickButton(actionHost);
                if (canPromoteLayout) {
                    auto *button = new QPushButton(tr("升一级"), actionHost);
                    button->setObjectName(QStringLiteral("quickPalettePill"));
                    button->setFixedHeight(24);
                    button->setCursor(Qt::PointingHandCursor);
                    button->setAccessibleName(tr("调整 %1 的菜单层级").arg(item.label));
                    actionLayout->addWidget(button);
                    item.promote = button;
                    connect(button, &QPushButton::clicked, this,
                            [setPromotion, id = item.id]() {
                        setPromotion(id, true);
                    });
                }
                if (canPin) {
                    auto *pin = new QPushButton(tr("放顶栏"), actionHost);
                    pin->setObjectName(QStringLiteral("quickPalettePill"));
                    pin->setFixedHeight(24);
                    pin->setCursor(Qt::PointingHandCursor);
                    pin->setAccessibleName(tr("将 %1 放入顶栏").arg(item.label));
                    pin->setToolTip(tr("点击添加，也可以将该行拖到顶部快捷格"));
                    actionLayout->addWidget(pin);
                    item.pinQuick = pin;
                    connect(pin, &QPushButton::clicked, this, [=, id = item.id]() {
                        QStringList next = Config::instance().appMenuQuickActions();
                        if (next.contains(id))
                            return;
                        if (next.size() < Config::instance().appMenuQuickMax()) {
                            next.append(id);
                            commitQuick(next, int(next.size()) - 1);
                            return;
                        }
                        QMenu slotsMenu(pin);
                        stylePicker(slotsMenu);
                        for (int i = 0; i < next.size(); ++i) {
                            QAction *action = slotsMenu.addAction(
                                tr("替换 %1").arg(AppMenu::quickLabel(next.at(i))));
                            action->setData(i);
                        }
                        if (QAction *chosen =
                                slotsMenu.exec(pin->mapToGlobal(QPoint(0, pin->height())))) {
                            const int slot = chosen->data().toInt();
                            next[slot] = id;
                            commitQuick(next, slot);
                        }
                    });
                }
            }

            // Reserve the same column on every row, including fixed commands.
            auto *control = new QWidget(item.row);
            auto *controlLay = new QVBoxLayout(control);
            controlLay->setContentsMargins(0, 0, 0, 0);
            rowLayout->addWidget(control, 0, Qt::AlignVCenter);
            if (AppMenu::ownsSwitch(*node)) {
                item.toggle = new PillToggle(control);
                item.toggle->setFluent(true);
                item.toggle->setLargeTrack(true);
                item.toggle->setProperty("appMenuId", item.id);
                item.toggle->setAccessibleName(tr("%1，可见性").arg(item.label));
                item.toggle->setChecked(Config::instance().appMenuOwnVisible(item.id));
                controlLay->addWidget(item.toggle, 0, Qt::AlignRight);
                connect(item.toggle, &PillToggle::toggled, this,
                        [this, st, id = item.id, toggle = item.toggle](bool on) {
                    QString error;
                    if (!writeValues({{QStringLiteral("appmenu/") + id, on}}, false, &error)) {
                        const QSignalBlocker blocker(toggle);
                        toggle->setChecked(Config::instance().appMenuOwnVisible(id));
                        QMessageBox::warning(this, tr("查看器右键菜单"), error);
                    }
                    st->refresh();
                    refreshAppMenuPreview(false);
                });
            } else if (item.id == QLatin1String("settings")) {
                auto *status = new QWidget(control);
                auto *statusLay = new QHBoxLayout(status);
                statusLay->setContentsMargins(0, 0, 0, 0);
                statusLay->setSpacing(4);
                auto *lock = new QLabel(status);
                lock->setObjectName(QStringLiteral("appMenuFixedLock"));
                lock->setFixedSize(12, 12);
                statusLay->addWidget(lock);
                auto *label = new QLabel(tr("固定"), status);
                label->setObjectName(QStringLiteral("appMenuDescription"));
                label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
                label->setWordWrap(true);
                status->setToolTip(tr("「设置…」是恢复入口，不可隐藏"));
                statusLay->addWidget(label, 1);
                controlLay->addWidget(status);
                item.fixedStatus = status;
            }
            control->setFixedWidth(controlsWidthLocal);
            return item;
        };

        // 1) 一级主菜单：按布局顺序（含已提升的 Leaf / Fixed）。
        const auto mains = AppMenu::sortedChildren(QStringLiteral("main"), layout);
        for (const AppMenu::Node *node : mains) {
            const QString ep = AppMenu::effectiveParent(*node, layout);
            const QString parentId = ep == QLatin1String("main") ? QString() : ep;
            st->rows.append(makeRow(node, parentId, 0, true));
        }
        // 2) 根组（默认隐藏，由「显示分组总开关」显示）与分组卡片及其子项。
        const auto roots = AppMenu::sortedChildren(QString(), layout);
        for (const AppMenu::Node *root : roots) {
            OutlineRow sectionRow = makeRow(root, QString(), 0, false);
            st->rows.append(sectionRow);
            for (const AppMenu::Node *child : AppMenu::sortedChildren(sectionRow.id, layout)) {
                if (AppMenu::isMainEntryNode(*child, layout))
                    continue;
                if (child->kind != AppMenu::Group)
                    continue;
                OutlineRow groupRow = makeRow(child, sectionRow.id, 0, false);
                st->rows.append(groupRow);
                std::function<void(const QString &, int)> addChildren =
                    [&](const QString &parentId, int depth) {
                        for (const AppMenu::Node *sub : AppMenu::sortedChildren(parentId, layout)) {
                            if (AppMenu::isMainEntryNode(*sub, layout))
                                continue;
                            OutlineRow childRow = makeRow(sub, parentId, depth, false);
                            st->rows.append(childRow);
                            if (sub->kind == AppMenu::Parent)
                                addChildren(childRow.id, depth + 1);
                        }
                    };
                addChildren(groupRow.id, 1);
            }
        }
        // 稳定分区：一级主菜单在前，分组/子项居中，分组总开关行在后。
        const auto groups = std::stable_partition(st->rows.begin(), st->rows.end(),
            [](const OutlineRow &item) { return item.mainEntry; });
        std::stable_partition(groups, st->rows.end(),
            [](const OutlineRow &item) { return !item.sectionSwitch; });

        for (const OutlineRow &row : std::as_const(st->rows)) {
            if (row.cardGap)
                bodyLay->addWidget(row.cardGap);
            bodyLay->addWidget(row.row);
        }
        bodyLay->addSpacing(10);
        bodyLay->addWidget(st->sectionSwitches);
        bodyLay->addWidget(st->empty);
        bodyLay->addStretch();
        if (st->installRowFilters)
            st->installRowFilters();
    };
    st->rebuildOutline = buildRows;
    buildRows();
    st->scroll->rowWidgetAt = [st](const QPoint &pos) -> OutlineRowWidget * {
        QWidget *viewport = st->scroll->viewport();
        for (const OutlineRow &item : std::as_const(st->rows)) {
            if (!item.row || !item.row->isVisible())
                continue;
            const QPoint topLeft = item.row->mapTo(viewport, QPoint(0, 0));
            if (QRect(topLeft, item.row->size()).contains(pos))
                return item.row;
        }
        return nullptr;
    };

    m_layoutAppMenuOutline = [st](int width) { st->updateColumns(width); };
    m_saveAppMenuScroll = [st]() -> std::function<void()> {
        const OutlineAnchor anchor = st->anchor();
        return [st, anchor]() { st->restoreAnchor(anchor); };
    };
    m_refreshAppMenuStyle = [st]() {
        st->searchIcon->setIcon(QIcon(MenuIcons::pixmap(QStringLiteral("search"),
                                                       UiStyle::fluent::descColor(), 14)));
        st->clearSearch->setIcon(QIcon(MenuIcons::pixmap(QStringLiteral("x"),
                                                        UiStyle::fluent::descColor(), 12)));
        st->refresh();
    };
    m_refreshAppMenuStyle();
    // 预览 → 大纲：展开祖先、滚入视口并聚焦对应行（只定位，不执行命令）
    if (auto *preview = qobject_cast<AppMenuPreview *>(m_appMenuPreview)) {
        preview->setLocalizeOutlineFn([st](const QString &id) {
            for (const OutlineRow &item : std::as_const(st->rows)) {
                if (item.id == id && item.mainEntry) {
                    st->mainHeader->setChecked(true);
                    break;
                }
            }
            // 临时展开祖先以带出目标行：只改内存，不写 INI，不覆盖用户的展开状态
            const auto parentOfLayout = [st](const QString &child) -> QString {
                const AppMenu::Node *n = AppMenu::find(child);
                return n ? AppMenu::effectiveParent(*n, st->layout) : QString();
            };
            for (QString p = parentOfLayout(id);
                 !p.isEmpty() && p != QLatin1String("main"); p = parentOfLayout(p)) {
                if (!st->expanded.value(p)) {
                    st->expanded.insert(p, true);
                }
            }
            st->refresh();
            for (const OutlineRow &item : std::as_const(st->rows)) {
                if (item.id == id) {
                    st->scroll->ensureWidgetVisible(item.row, 0, 2);
                    item.primaryControl()->setFocus(Qt::OtherFocusReason);
                    break;
                }
            }
        });
    }
    refreshAppMenuPreview();

    // Record the exact control before focus moves into the query, even for mouse entry.
    connect(qApp, &QApplication::focusChanged, page, [this, st](QWidget *old, QWidget *now) {
        const OutlineRow *oldRow = st->rowFor(old);
        const OutlineRow *newRow = st->rowFor(now);
        if (oldRow && oldRow != newRow)
            oldRow->row->setChildFocused(false);
        if (newRow)
            newRow->row->setChildFocused(true);
        if (st->query.isEmpty() && now == st->find) {
            if (const OutlineRow *row = st->rowFor(old)) {
                st->priorFocusId = row->id;
                st->priorFocus = old;
            } else {
                st->priorFocusId.clear();
                st->priorFocus.clear();
            }
        }
        if (const OutlineRow *row = st->rowFor(now); row) {
            if (keyboardInputMode()) {
                st->scroll->ensureWidgetVisible(row->row, 0, 2);
            }
            // 大纲选中 → 预览对应行轻量定位高亮（分组标题定位其首个可见入口）
            if (auto *preview = qobject_cast<AppMenuPreview *>(m_appMenuPreview)) {
                preview->highlightFromOutline(row->id);
            }
        }
    });

    connect(st->find, &QLineEdit::textChanged, this, [st](const QString &text) {
        st->clearSearch->setVisible(!text.isEmpty());
        const QString query = text.trimmed();
        if (query == st->query) {
            return;
        }
        if (st->query.isEmpty()) {
            st->priorAnchor = st->anchor();
            if (const OutlineRow *row = st->rowFor(QApplication::focusWidget())) {
                st->priorFocusId = row->id;
                st->priorFocus = QApplication::focusWidget();
            }
        }
        st->query = query;
        st->searchPath.clear();
        st->searchAncestors.clear();
        int hits = 0;
        if (!query.isEmpty()) {
            for (const OutlineRow &item : std::as_const(st->rows)) {
                if (!item.label.contains(query, Qt::CaseInsensitive)) {
                    continue;
                }
                ++hits;
                st->searchPath.insert(item.id);
                for (QString parent = item.parentId; !parent.isEmpty(); parent = AppMenu::parentOf(parent)) {
                    st->searchPath.insert(parent);
                    st->searchAncestors.insert(parent);
                }
            }
        }
        st->count->setText(query.isEmpty() ? QString() : tr("%1 项匹配").arg(hits));
        st->empty->setVisible(!query.isEmpty() && hits == 0);
        st->refresh();
        if (!query.isEmpty()) {
            st->scroll->verticalScrollBar()->setValue(0);
            return;
        }

        const QString priorId = std::exchange(st->priorFocusId, QString());
        const QPointer<QWidget> prior = std::exchange(st->priorFocus, {});
        const OutlineAnchor anchor = st->priorAnchor;
        // Expanding the original tree changes the scroll range after this input event.
        QTimer::singleShot(0, st->scroll, [st, priorId, prior, anchor]() {
            if (!st->query.isEmpty()) {
                return;
            }
            for (const OutlineRow &item : std::as_const(st->rows)) {
                if (item.id == priorId && item.row->isVisible()) {
                    QWidget *target = prior && prior->isEnabled() ? prior.data() : item.primaryControl();
                    target->setFocus(Qt::OtherFocusReason);
                    break;
                }
            }
            st->restoreAnchor(anchor);
        });
    });

    connect(reset, &QPushButton::clicked, this, [this, st, refreshQuick]() {
        if (!Config::instance().resetAppMenuVisibility()) {
            QMessageBox::warning(this, tr("查看器右键菜单"), tr("无法恢复默认菜单，配置未写入。"));
            return;
        }
        // #110：恢复默认菜单同时清掉 layout_order / layout_parent / promoted_actions，
        // 大纲按出厂顺序与层级重建，再刷新快捷区与右侧预览。
        st->layout = appMenuLayoutFromConfig();
        if (st->rebuildOutline)
            st->rebuildOutline();
        // 同一组复位也包含 config/appmenu/quick_actions：快捷区回到出厂五项
        // （打开 / 复制 / 重命名 / 删除 / 设置），槽位条与预览同步刷新。
        refreshQuick(-1);
        st->refresh();
        refreshAppMenuPreview(false);
    });

    struct KeyRelay : QObject {
        std::function<bool(QWidget *, QKeyEvent *)> handle;
        bool eventFilter(QObject *object, QEvent *event) override
        {
            return event->type() == QEvent::KeyPress
                   && handle(static_cast<QWidget *>(object), static_cast<QKeyEvent *>(event));
        }
    };
    auto *relay = new KeyRelay;
    relay->setParent(page);
    relay->handle = [st](QWidget *widget, QKeyEvent *event) {
        if (event->key() == Qt::Key_Escape && !st->find->text().isEmpty()) {
            st->find->clear();
            return true;
        }

        QVector<const OutlineRow *> visible;
        for (const OutlineRow &item : std::as_const(st->rows)) {
            if (item.row->isVisible()) {
                visible.append(&item);
            }
        }
        const auto focusRow = [st, &visible](qsizetype index) {
            if (index >= 0 && index < visible.size()) {
                const OutlineRow *item = visible.at(index);
                st->scroll->ensureWidgetVisible(item->row, 0, 2);
                item->primaryControl()->setFocus(Qt::OtherFocusReason);
            }
        };
        if (widget == st->find) {
            if (event->key() == Qt::Key_Down && !visible.isEmpty()) {
                focusRow(0);
                return true;
            }
            return false;
        }
        const OutlineRow *current = st->rowFor(widget);
        const qsizetype index = visible.indexOf(current);
        if (index < 0) {
            return false;
        }
        switch (event->key()) {
        case Qt::Key_Up:
            focusRow(index - 1);
            return true;
        case Qt::Key_Down:
            focusRow(index + 1);
            return true;
        case Qt::Key_Right:
            if (current->chev && current->chev->isEnabled() && !st->isExpanded(current->id)) {
                current->chev->click();
            } else if (index + 1 < visible.size() && visible.at(index + 1)->parentId == current->id) {
                focusRow(index + 1);
            }
            return true;
        case Qt::Key_Left:
            if (current->chev && current->chev->isEnabled() && st->isExpanded(current->id)) {
                current->chev->click();
            } else {
                for (qsizetype parent = index - 1; parent >= 0; --parent) {
                    if (visible.at(parent)->id == current->parentId) {
                        focusRow(parent);
                        break;
                    }
                }
            }
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            // Display-only rows consume Enter as well, so it cannot save the dialog.
            if (!event->isAutoRepeat()) {
                QWidget *target = widget == current->row ? current->primaryControl() : widget;
                if (auto *button = qobject_cast<QAbstractButton *>(target); button && button->isEnabled()) {
                    button->click();
                }
            }
            return true;
        default:
            return false;
        }
    };
    st->find->installEventFilter(relay);
    st->installRowFilters = [st, relay]() {
        for (const OutlineRow &item : std::as_const(st->rows)) {
            item.row->installEventFilter(relay);
            if (item.chev)
                item.chev->installEventFilter(relay);
            if (item.toggle)
                item.toggle->installEventFilter(relay);
        }
    };
    st->installRowFilters();
}

void SettingsDialog::setAppMenuRunState(const AppMenuRunState &state)
{
    m_appMenuRunState = state;
    refreshAppMenuPreview();
}

// 由 Config::appMenuVisible（生效可见性 = 本项 × 各级祖先总开关）生成两级模型，
// 顺序与 MainWindow::buildContextMenu 一致：五段之间插分段线，空段整段省略。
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

void SettingsDialog::refreshAppMenuPreview(bool relayout)
{
    Q_UNUSED(relayout);
    auto *preview = qobject_cast<AppMenuPreview *>(m_appMenuPreview);
    if (!preview) {
        return;
    }
    const Config &cfg = Config::instance();
    const AppMenuRunState &s = m_appMenuRunState;

    auto checkedOf = [&s](const QString &id) {
        return s.checked.value(id, false);
    };
    auto enabledOf = [&s](const QString &id) {
        return s.enabled.value(id, true);
    };
    // 无图时与真实菜单一致：依赖当前图片的命令禁用（预览照常显示，供对照）
    auto needsImage = [](const QString &id) {
        static const QSet<QString> kImageCmds = {
            QStringLiteral("nav_next"), QStringLiteral("nav_prev"), QStringLiteral("nav_first"),
            QStringLiteral("nav_last"), QStringLiteral("nav_next10"), QStringLiteral("nav_prev10"),
            QStringLiteral("nav_rand_back"), QStringLiteral("nav_rand_fwd"),
            QStringLiteral("nav_folder_next"), QStringLiteral("nav_folder_prev"),
            QStringLiteral("parent_nav"), QStringLiteral("parent_sort"), QStringLiteral("parent_view"),
            QStringLiteral("parent_zoom"), QStringLiteral("zoom_in"), QStringLiteral("zoom_out"),
            QStringLiteral("zoom_100"), QStringLiteral("zoom_in1"), QStringLiteral("zoom_out1"),
            QStringLiteral("parent_interp"), QStringLiteral("parent_fx"), QStringLiteral("parent_rotate"),
            QStringLiteral("parent_transition"), QStringLiteral("image_info"),
            QStringLiteral("copy_clipboard"), QStringLiteral("copy_folder"),
            QStringLiteral("copy_exif"), QStringLiteral("copy_path"),
            QStringLiteral("copy_visible"), QStringLiteral("copy_file"),
            QStringLiteral("open_editor"), QStringLiteral("delete_file"),
            QStringLiteral("wallpaper"), QStringLiteral("print"),
        };
        return kImageCmds.contains(id);
    };

    // 运行态：排序 / 浏览方式 / 插值 / 过渡 / 旋转为互斥单选，其余为勾选
    auto markOf = [&](const QString &id, bool *radio) {
        *radio = false;
        const QString view = s.currentViewMode;
        if (id == QLatin1String("sort_name") || id == QLatin1String("sort_time")
            || id == QLatin1String("sort_size") || id == QLatin1String("sort_type")) {
            *radio = true;
            const int idx = id == QLatin1String("sort_name") ? 0
                          : id == QLatin1String("sort_time") ? 1
                          : id == QLatin1String("sort_size") ? 2 : 3;
            return s.sortMode >= 0 && s.sortMode == idx;
        }
        if (id == QLatin1String("view_actual")) { *radio = true; return view == QLatin1String("actual"); }
        if (id == QLatin1String("view_fit")) { *radio = true; return view == QLatin1String("fit"); }
        if (id == QLatin1String("view_fitwidth")) { *radio = true; return view == QLatin1String("fitwidth"); }
        if (id == QLatin1String("view_two_l2r")) { *radio = true; return view == QLatin1String("spread_l2r"); }
        if (id == QLatin1String("view_two_r2l")) { *radio = true; return view == QLatin1String("spread_r2l"); }
        if (id == QLatin1String("interp_bilinear")) { *radio = true; return s.currentInterp == QLatin1String("fast"); }
        if (id == QLatin1String("interp_bicubic")) { *radio = true; return s.currentInterp == QLatin1String("smooth"); }
        if (id == QLatin1String("interp_lanczos")) { *radio = true; return s.currentInterp == QLatin1String("lanczos"); }
        if (id == QLatin1String("fx_none")) { *radio = true; return s.currentEffect == QLatin1String("none"); }
        if (id == QLatin1String("fx_soften")) { *radio = true; return s.currentEffect == QLatin1String("soften"); }
        if (id == QLatin1String("fx_sharpen")) { *radio = true; return s.currentEffect == QLatin1String("sharpen"); }
        if (id == QLatin1String("rot_none")) { *radio = true; return s.netRotation == 0 && !s.flippedH && !s.flippedV; }
        if (id == QLatin1String("rot_left")) { *radio = true; return s.netRotation == 90; }
        if (id == QLatin1String("rot_right")) { *radio = true; return s.netRotation == 270; }
        if (id == QLatin1String("rot_180")) { *radio = true; return s.netRotation == 180; }
        if (id == QLatin1String("sort_desc")) return s.sortDescending;
        if (id == QLatin1String("always_on_top")) return s.alwaysOnTop;
        if (id == QLatin1String("zoom_lock")) return s.zoomLocked;
        if (id == QLatin1String("fx_negative")) return s.negative;
        if (id == QLatin1String("fx_flipv")) return s.flippedV;
        if (id == QLatin1String("fx_fliph")) return s.flippedH;
        return checkedOf(id);
    };

    auto makeRow = [&](const AppMenu::Node &n, bool group) {
        AppMenuPreview::Row r;
        r.id = QLatin1String(n.id);
        r.label = AppMenu::label(r.id);
        r.icon = QLatin1String(n.icon);
        r.shortcut = AppMenu::shortcut(r.id);
        r.isGroup = group;
        r.danger = r.id == QLatin1String("delete_file");
        bool radio = false;
        const bool on = markOf(r.id, &radio);
        r.checked = on && !radio;
        r.radioOn = on && radio;
        // 互斥组里非当前项画空圈（排序 / 浏览方式 / 插值 / 过渡 / 旋转）
        r.radioOff = radio && !on;
        // 一级子菜单入口（Parent）在真实菜单里始终可展开：无图时只是子项灰显，
        // 入口本身仍是 enabled，预览不能抢先按 needsImage 把它画灰。
        const bool menuEntry = n.kind == AppMenu::Parent;
        r.enabled = enabledOf(r.id)
                    && (menuEntry || s.hasImage || !needsImage(r.id));
        return r;
    };
    auto visible = [&cfg](const AppMenu::Node &n) {
        return AppMenu::canConfigure(n)
                   ? cfg.appMenuVisible(QLatin1String(n.id))
                   : cfg.appMenuVisible(AppMenu::parentOf(QLatin1String(n.id)));
    };

    QVector<AppMenuPreview::Row> level1;
    QHash<QString, QVector<AppMenuPreview::Row>> children;
    bool hasContent = false;      // 已有可见入口（决定要不要画分段线）
    bool segmentStarted = true;   // 当前分段是否已经开始

    // 顶部快捷区（#88）：预览顶端一条「顶部快捷区（N 项）」入口，点开就是快捷格
    // 里的命令；进了快捷区的命令正文不再重复（与真实菜单同一套去重规则），
    // 所以预览与实际弹出顺序一致。全部被关掉 / 用户清空时不画这一条。
    const QStringList quickAll = cfg.appMenuQuickActions();
    QStringList quickIds;
    for (const QString &id : quickAll) {
        if (!cfg.appMenuQuickVisible(id)) {
            continue;
        }
        if (id == QLatin1String("copy_clipboard") && !cfg.contextCopy()) {
            continue;
        }
        if (quickIds.size() >= cfg.appMenuQuickMax()) {
            break;
        }
        quickIds.append(id);
    }
    auto hiddenByQuick = [&quickIds](const QString &id) {
        return AppMenu::bodyHiddenByQuick(quickIds, id);
    };
    const AppMenu::Layout layout = appMenuLayoutFromConfig();
    auto effectiveVisible = [&cfg, &layout, &visible](const AppMenu::Node &node) {
        if (!visible(node))
            return false;
        for (QString p = AppMenu::effectiveParent(node, layout);
             !p.isEmpty() && p != QLatin1String("main");) {
            const AppMenu::Node *pn = AppMenu::find(p);
            if (!pn)
                break;
            if (!cfg.appMenuOwnVisible(p))
                return false;
            const QString next = AppMenu::effectiveParent(*pn, layout);
            if (next == p)
                break;
            p = next;
        }
        return true;
    };

    auto beginSegment = [&]() {
        if (hasContent && !segmentStarted) {
            AppMenuPreview::Row sep;
            sep.id = QStringLiteral("__sep__");
            sep.separator = true;
            sep.enabled = false;
            level1.append(sep);
        }
        segmentStarted = true;
    };
    auto addLeaf = [&](const AppMenu::Node &n) {
        if (!effectiveVisible(n) || hiddenByQuick(QLatin1String(n.id))) {
            return;
        }
        beginSegment();
        level1.append(makeRow(n, false));
        hasContent = true;
    };
    auto addMenu = [&](const AppMenu::Node &n) {
        if (!effectiveVisible(n)) {
            return;
        }
        QVector<AppMenuPreview::Row> kids;
        for (const AppMenu::Node *c : AppMenu::sortedChildren(QLatin1String(n.id), layout)) {
            if (!effectiveVisible(*c) || hiddenByQuick(QLatin1String(c->id))) {
                continue;
            }
            if (c->kind == AppMenu::Parent) {
                for (const AppMenu::Node *gc :
                     AppMenu::sortedChildren(QLatin1String(c->id), layout)) {
                    if (effectiveVisible(*gc) && !hiddenByQuick(QLatin1String(gc->id))) {
                        kids.append(makeRow(*gc, false));
                    }
                }
            } else {
                kids.append(makeRow(*c, false));
            }
        }
        if (kids.isEmpty()) {
            return;
        }
        beginSegment();
        const AppMenuPreview::Row row = makeRow(n, true);
        level1.append(row);
        children.insert(row.id, kids);
        hasContent = true;
    };

    if (!quickIds.isEmpty()) {
        for (const QString &id : quickIds) {
            if (const AppMenu::Node *n = AppMenu::find(id)) {
                AppMenuPreview::Row r = makeRow(*n, false);
                r.label = AppMenu::quickLabel(id);
                r.quick = true;
                level1.append(r);
            }
        }
        hasContent = true;
        segmentStarted = true;   // 正文第一段之前补分段线，和真实菜单一致
    }

    // 一级主菜单（含提升的 Leaf / Fixed）：顺序按布局全序，段间保留分段线。
    segmentStarted = false;
    QString lastMainSeg;
    for (const AppMenu::Node *n : AppMenu::sortedChildren(QStringLiteral("main"), layout)) {
        if (!effectiveVisible(*n) || hiddenByQuick(QLatin1String(n->id))) {
            continue;
        }
        const AppMenu::Node *fp = AppMenu::find(QLatin1String(n->parent));
        const QString seg = (fp && fp->kind == AppMenu::Section)
                                ? QString::fromLatin1(fp->id) : QStringLiteral("main");
        if (!lastMainSeg.isEmpty() && seg != lastMainSeg) {
            segmentStarted = false;
        }
        lastMainSeg = seg;
        beginSegment();
        level1.append(makeRow(*n, false));
        hasContent = true;
    }

    // 分组与子菜单：按布局顺序与有效父级重建；已提升到一级主菜单的命令不再重复。
    for (const AppMenu::Node *root : AppMenu::sortedChildren(QString(), layout)) {
        if (!cfg.appMenuOwnVisible(QLatin1String(root->id))) {
            continue;
        }
        segmentStarted = false;   // 新的一段：首个可见入口前插分段线
        for (const AppMenu::Node *n :
             AppMenu::sortedChildren(QLatin1String(root->id), layout)) {
            if (AppMenu::isMainEntryNode(*n, layout)) {
                continue;
            }
            if (n->kind == AppMenu::Parent) {
                addMenu(*n);
            } else if (n->kind == AppMenu::Group) {
                if (!effectiveVisible(*n)) {
                    continue;
                }
                if (QLatin1String(n->id) == QLatin1String("group_file")) {
                    addMenu(*n);   // 文件操作：一级一个入口，二级四命令直达
                } else {
                    for (const AppMenu::Node *p :
                         AppMenu::sortedChildren(QLatin1String(n->id), layout)) {
                        if (AppMenu::isMainEntryNode(*p, layout)) {
                            continue;
                        }
                        if (p->kind == AppMenu::Parent) {
                            addMenu(*p);
                        } else {
                            addLeaf(*p);
                        }
                    }
                }
            } else {
                addLeaf(*n);
            }
        }
    }

    preview->setModel(level1, children, preview->expandedId());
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
        s.setValue(full, kv.second);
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
    // 插值档的兼容桥键 config/interpolation 由运行态 setter 写；桥表其它键
    // （滚轮/中键）与本批无关，这里仍走同一入口保持一致性。
    writeBridgeKeys();
    updateLiveNote(item.key, data);
    refreshDockStyleCards();
}

// DOCK-2：按隐藏孪生下拉的当前值刷新三张预览卡的高亮 / 勾选态。
void SettingsDialog::applyDockLayout(const QStringList &keys, bool persist)
{
    if (!m_dockPreview)
        return;
    QStringList clean = keys.isEmpty() ? DockLayout::defaultOrder()
                                       : DockLayout::sanitize(keys);
    const QString joined = DockLayout::serialize(clean);
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    QString error;
    if (host && !host->applyLiveSetting(QStringLiteral("dock/buttons"), joined, &error)) {
        // 运行态没接受：列表退回当前生效顺序，不留半套状态。
        const QString rawBase = Config::instance().settings()
                                    .value(QStringLiteral("config/dock/buttons"), QString())
                                    .toString();
        clean = rawBase.trimmed().isEmpty() ? DockLayout::defaultOrder()
                                            : DockLayout::sanitize(rawBase);
        if (DockLayout::isDefault(clean))
            clean = DockLayout::defaultOrder();
        m_dockKeys = clean;
        static_cast<DockPreviewBar *>(m_dockPreview)->setKeys(clean);
        if (m_rebuildDockPalette)
            m_rebuildDockPalette();
        if (m_refreshDockSelBar)
            m_refreshDockSelBar();
        QMessageBox::warning(this, tr("设置"),
                             tr("底栏按钮布局未能即时生效：%1（已恢复原值）").arg(error));
        return;
    }
    m_dockKeys = clean;
    static_cast<DockPreviewBar *>(m_dockPreview)->setKeys(clean);
    if (m_rebuildDockPalette)
        m_rebuildDockPalette();
    if (m_refreshDockSelBar)
        m_refreshDockSelBar();
    if (!persist)
        return;
    if (DockLayout::isDefault(clean)) {
        // 出厂序 = 未自定义：删键，未编辑过不产生配置。
        QSettings &s = Config::instance().settings();
        s.remove(QStringLiteral("config/dock/buttons"));
        s.sync();
    } else {
        applyInstantValue(QStringLiteral("dock/buttons"), joined);
    }
}

void SettingsDialog::resetDockLayout()
{
    applyDockLayout(DockLayout::defaultOrder(), true);
}

void SettingsDialog::refreshDockStyleCards()
{
    const QString cur = m_dockStyleCombo
                            ? m_dockStyleCombo->currentData().toString()
                            : QStringLiteral("floating");
    for (QWidget *w : m_dockCards) {
        // 列表项全部为本文件内 DockStyleCard，直转即可（该类无 Q_OBJECT，不能 qobject_cast）。
        auto *card = static_cast<DockStyleCard *>(w);
        if (card)
            card->setSelected(card->key == cur);
    }
    // #110：预览条跟着样式联动（胶囊全圆角 / 贴底只留下方圆角）。
    if (auto *bar = static_cast<DockPreviewBar *>(m_dockPreview))
        bar->setStyleKey(cur);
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
    note->setText(tr("「%1」已即时生效：%2 · %3；无需保存，按「取消」/ Esc 会回到进入设置时的状态。")
                      .arg(name, valueText, premise.isEmpty() ? tr("即时可见") : premise));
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
    for (const char *key : { "imageproc/preview_mode", "imageproc/interpolate",
                             "imageproc/pageturn_fx", "imageproc/gif_transparent",
                             "imageproc/canvas_bg", "dock/style", "dock/buttons" }) {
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
        if (key == QLatin1String("dock/style"))
            refreshDockStyleCards();   // 阻断器下卡片高亮跟随基线回刷
        if (key == QLatin1String("dock/buttons") && m_dockPreview) {
            // 空配置 = 出厂布局：回填出厂序，不能拿 sanitize("") 的骨架当用户布局。
            QStringList baseKeys = base.trimmed().isEmpty() ? DockLayout::defaultOrder()
                                                            : DockLayout::sanitize(base);
            if (DockLayout::isDefault(baseKeys))
                baseKeys = DockLayout::defaultOrder();
            m_dockKeys = baseKeys;
            static_cast<DockPreviewBar *>(m_dockPreview)->setKeys(baseKeys);
            if (m_rebuildDockPalette)
                m_rebuildDockPalette();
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
    // 出厂序 = 未自定义：回滚到出厂序时删键，别留一个「看起来像自定义」的空串。
    if (m_imgProcBaseline.contains(QStringLiteral("dock/buttons"))
        && m_imgProcBaseline.value(QStringLiteral("dock/buttons")).toString().trimmed().isEmpty()) {
        QSettings &s = Config::instance().settings();
        s.remove(QStringLiteral("config/dock/buttons"));
        s.sync();
    }
    // 拆页后这批即时项分居「渲染与画质 / 缓存与载入 / 画面信息 / 底栏与工具栏」：
    // 回滚结论贴到全部相关页的状态行，浏览页那条保持自己的翻页口径。
    for (QLabel *note : m_liveNotes) {
        if (!note || note == m_viewLiveNote)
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
    m_pendingWrites.clear();
    QSettings &s = Config::instance().settings();
    // 只删本页登记的键：缺键即出厂默认，默认值由 Config 的读取口提供。
    // 迁移标记（*_migrated）不在任何页的键表里，因此不会被页级重置清掉。
    for (const QString &k : keys)
        s.remove(QStringLiteral("config/") + k);
    m_forceSync = true;   // 批量内存变更，下面统一 sync
    loadFromConfig();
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
// 键盘自定义（批次 D1）：冲突检测 + 验收探针
// ===========================================================================

// 高亮以整行为单位（QSS QWidget[conflict="true"]，行 widget 已开 WA_StyledBackground）
void SettingsDialog::setKeyRowConflict(int index, bool on)
{
    if (index < 0 || index >= m_keyRows.size())
        return;
    QWidget *row = m_keyRows[index].row;
    if (row->property("conflict").toBool() == on)
        return;
    row->setProperty("conflict", on);
    row->style()->unpolish(row);
    row->style()->polish(row);
    row->update();
}

void SettingsDialog::clearKeyConflicts()
{
    for (int i = 0; i < m_keyRows.size(); ++i)
        setKeyRowConflict(i, false);
}

// 实时冲突反馈：与保存前的检测同一套判定，但每次键位/勾选变化都重算一次
// （规格 §焦点与键盘状态：冲突态要指出动作与键位、键帽与行内文字标红、
// 保存按钮不可用；修正后自动清除并恢复保存）。
void SettingsDialog::refreshKeyConflictBanner()
{
    if (m_keyRows.isEmpty())
        return;
    const QString msg = keyboardConflicts();   // 内部会逐行设置 conflict 属性
    const bool has = !msg.isEmpty();

    if (m_keyBanner && m_keyBannerText) {
        m_keyBannerText->setText(msg.split(QLatin1Char('\n')).join(QStringLiteral("  ")));
        m_keyBanner->setVisible(has);
        m_keyBanner->setAccessibleName(msg);
        m_keyBanner->setAccessibleDescription(msg);
    }
    // 冲突时用红条顶替页首说明，避免两条提示叠在一起（设计图 06）。
    if (m_keyHint)
        m_keyHint->setVisible(!has);
    if (m_btnOk) {
        // 冲突时保存不可用：enabled=false 负责拦截点击/回车，颜色用控件级声明
        // 覆盖（Qt 的 QStyleSheetStyle 对运行期 :disabled 伪状态不重解析，实测
        // 对话框级 `#btnPrimary:disabled` 不生效；控件级声明优先级最高，稳）。
        // #110 原型：冲突时主按钮文案变成「存在冲突」并置灰。
        m_btnOk->setEnabled(!has);
        m_btnOk->setText(has ? tr("存在冲突") : tr("完成"));
        if (has) {
            m_btnOk->setStyleSheet(QStringLiteral("background:%1; color:%2;")
                                       .arg(QLatin1String(UiStyle::apple::fieldBg()),
                                            QLatin1String(UiStyle::apple::disabled())));
        } else {
            m_btnOk->setStyleSheet(QString());
        }
        m_btnOk->style()->unpolish(m_btnOk);
        m_btnOk->style()->polish(m_btnOk);
        m_btnOk->update();
    }
    if (m_footerNote) {
        if (has) {
            // 原型：冲突时底栏说明直接换成冲突信息（琥珀色）。
            m_footerNote->setText(msg.split(QLatin1Char('\n')).join(QStringLiteral("  ")));
            m_footerNote->setProperty("dirty", true);
            m_footerNote->style()->unpolish(m_footerNote);
            m_footerNote->style()->polish(m_footerNote);
        } else {
            updatePendingNote();
        }
    }

    for (const KeyRow &r : m_keyRows) {
        if (!r.stateLab)
            continue;
        const bool bad = r.row->property("conflict").toBool();
        if (bad) {
            r.stateLab->setText(tr("冲突"));
            r.stateLab->setProperty("state", QStringLiteral("conflict"));
            r.stateLab->show();
        } else if (!r.stateLab->property("state").toString()
                       .compare(QLatin1String("conflict"))) {
            // 冲突解除后交还给录入态判定
            r.stateLab->setProperty("state", QString());
            r.stateLab->hide();
        }
        r.stateLab->style()->unpolish(r.stateLab);
        r.stateLab->style()->polish(r.stateLab);
    }
    refreshKeyEditingState();
}

// 批次13：该行当前是否真的挂着键。口径与 MainWindow::applyShortcutConfig 一致：
// 保存过 _key 时以保存值为准（空串 = 用户显式清空），从未保存则取出厂键位。
bool SettingsDialog::keyRowHasEffectiveKey(int index) const
{
    if (index < 0 || index >= m_keyRows.size())
        return false;
    const KeyRow &r = m_keyRows.at(index);
    const Config &cfg = Config::instance();
    QString stored = r.defHotkey;
    if (!r.cmd.isEmpty()) {
        // 命令 ID 化（H1-7）：键位真源是 config/keyboard/<CMD>_keys；用户确认过
        // 绑定（_keys_set）才以保存值为准，从未保存则仍看出厂键位。
        if (cfg.commandKeysSaved(r.cmd))
            stored = cfg.commandKeys(r.cmd).value(0);
    } else if (cfg.hasActionKey(r.action)) {
        // 命令映射缺失的降级路径：退回旧槽位键。
        stored = cfg.actionKey(r.action);
    }
    return !QKeySequence::fromString(stored, QKeySequence::PortableText).isEmpty();
}

// 「启用」可用性：行内没有可用热键时灰显并给出原因，不让用户点出一个永远
// 不响应的开关（出厂空键的幻灯片/裁剪行默认就落在这里）。
void SettingsDialog::refreshKeyRowAvail(int index)
{
    if (index < 0 || index >= m_keyRows.size())
        return;
    const KeyRow &r = m_keyRows.at(index);
    const bool hasKey = keyRowHasEffectiveKey(index);
    if (r.cb->isEnabled() != hasKey)
        r.cb->setEnabled(hasKey);
    const QString tip = hasKey
        ? tr("勾选即时生效：在热键栏按所录键即可触发，不必保存或重启")
        : tr("本行还没有热键：先在热键栏录入并保存，再启用；空热键时勾选不会生效");
    r.cb->setToolTip(tip);
    if (r.row)
        r.row->setToolTip(tip);
    refreshKeyEditingState();
}

// 录入态：只有真正持有键盘焦点的热键框显示「正在录入」，页首说明同步切换。
void SettingsDialog::refreshKeyEditingState()
{
    if (m_keyRows.isEmpty())
        return;
    bool anyEditing = false;
    for (int i = 0; i < m_keyRows.size(); ++i) {
        const KeyRow &r = m_keyRows.at(i);
        const bool editing = r.edit
            && (r.edit->hasFocus() || (r.edit->focusProxy() && r.edit->focusProxy()->hasFocus()));
        if (r.row->property("editing").toBool() != editing) {
            r.row->setProperty("editing", editing);
            r.row->style()->unpolish(r.row);
            r.row->style()->polish(r.row);
            r.row->update();
        }
        if (editing)
            anyEditing = true;
        if (!r.stateLab)
            continue;
        if (r.row->property("conflict").toBool())
            continue;   // 冲突优先，红字不被「正在录入」/「无热键」覆盖
        if (editing) {
            // 原型键帽本身在录入态显示「按下组合键…」，行内不再叠第二份状态字。
            r.stateLab->setText(QString());
            r.stateLab->setProperty("state", QString());
            r.stateLab->hide();
        } else if (!keyRowHasEffectiveKey(i)) {
            // 空热键行：键帽占位已是「未设置」且启用开关灰显，行内不再重复「无热键」。
            r.stateLab->setText(QString());
            r.stateLab->setProperty("state", QString());
            r.stateLab->hide();
        } else {
            r.stateLab->setText(QString());
            r.stateLab->setProperty("state", QString());
            r.stateLab->hide();
        }
        r.stateLab->style()->unpolish(r.stateLab);
        r.stateLab->style()->polish(r.stateLab);
    }
    setKeyHintMode(anyEditing);
}

void SettingsDialog::setKeyHintMode(bool editing)
{
    if (!m_keyHint)
        return;
    const QString text = editing
        ? tr("按下新的组合键。Esc 清空当前热键。")
        : tr("双击热键录入，Esc 清空。勾选即时生效，改绑需保存。");
    if (m_keyHint->text() != text)
        m_keyHint->setText(text);
}

// 键盘页冲突检测（保存前调用）。生效语义与 MainWindow::applyShortcutConfig
// 一一对应，判定基准是「保存后每个动作实际会装什么键」：
//   出厂态行（启用 + 绑自身 + 键为空或等于出厂主键）= 基线，自身不参与冲突，
//   其动作按出厂完整键位表生效；其余为自定义行（将顶掉出厂键位）。
// 多个启用行指向同一动作是合法用法（第 15 期：open 行可改绑 openfolder，
// 两个槽位的键聚合到同一动作）；同一动作内部重复的键只算一次，不报冲突。
// 两类冲突（只由自定义行触发，且目标动作不同）：
//   1) 两个自定义行键位相同；
//   2) 自定义行键位撞上「仍处于出厂态的其他动作」的任何键（含 PageUp/Backspace
//      等副键）或固定动作（打印 Ctrl+P 等 13 个之外的动作）的任何键。
// 有冲突：高亮全部冲突行并返回提示文案（每条冲突一行，指出键位与冲突的两个动作）；
// 无冲突返回空串。
QString SettingsDialog::keyboardConflicts()
{
    struct RowState {
        bool enabled = false;
        QString target;
        QKeySequence key;
        bool factory = false;
    };
    QList<RowState> st;
    for (const KeyRow &r : m_keyRows) {
        RowState s;
        s.enabled = r.cb->isChecked();
        s.target = r.action;   // 动作只读，目标恒等于行自身动作
        s.key = r.edit->keySequence();
        const QKeySequence defSeq =
            QKeySequence::fromString(r.defHotkey, QKeySequence::PortableText);
        s.factory = s.enabled && s.target == r.action
                    && (s.key.isEmpty() || s.key == defSeq);
        st.append(s);
    }

    // 动作 id → 显示名（「操作」列已改只读标签，直接从行里取）
    QHash<QString, QString> labelOf;
    for (const KeyRow &r : m_keyRows) {
        labelOf.insert(r.action, r.label);
    }
    auto label = [&labelOf](const QString &id) { return labelOf.value(id, id); };
    auto rowIndexOfAction = [this](const QString &action) -> int {
        for (int i = 0; i < m_keyRows.size(); ++i) {
            if (m_keyRows[i].action == action)
                return i;
        }
        return -1;
    };

    // 占用表（显示名 → 键位列表）：仍处于出厂态的可配置动作（含副键）+ 固定动作
    QList<QPair<QString, QList<QKeySequence>>> occupied;
    QList<QString> occupiedIds;   // 与 occupied 平行；空串 = 固定动作
    if (MainWindow *mw = qobject_cast<MainWindow *>(parent())) {
        const auto factory = mw->factoryShortcutLists();
        for (auto it = factory.constBegin(); it != factory.constEnd(); ++it) {
            // 只有当该动作自己的行处于出厂态时，它的出厂键位才仍然在岗
            const int own = rowIndexOfAction(it.key());
            if (own >= 0 && st[own].factory) {
                occupied.append({ label(it.key()), it.value() });
                occupiedIds.append(it.key());
            }
        }
        QHash<QString, QList<QKeySequence>> merged;
        const auto fixedEntries = mw->fixedShortcutActions();
        for (const auto &f : fixedEntries)
            merged[f.first].append(f.second);
        for (auto it = merged.constBegin(); it != merged.constEnd(); ++it) {
            occupied.append({ it.key(), it.value() });
            occupiedIds.append(QString());
        }
    }

    QSet<int> bad;
    QStringList msgs;
    auto markBad = [&bad, &msgs](QList<int> rows, const QString &m) {
        for (int r : rows)
            bad.insert(r);
        if (!msgs.contains(m))
            msgs.append(m);
    };
    auto keyText = [](const QKeySequence &s) {
        return s.toString(QKeySequence::NativeText);
    };

    // 1) 两个已启用且已改绑的行键位相同（同目标动作内部重复由 MainWindow 聚合去重，不算冲突）
    for (int i = 0; i < st.size(); ++i) {
        if (!st[i].enabled || st[i].factory || st[i].key.isEmpty())
            continue;
        for (int j = i + 1; j < st.size(); ++j) {
            if (!st[j].enabled || st[j].factory || st[j].key.isEmpty())
                continue;
            if (st[i].target == st[j].target)
                continue;
            if (st[i].key == st[j].key)
                markBad({ i, j },
                        tr("按键「%1」冲突：『%2』与『%3』被绑到同一组合键。")
                            .arg(keyText(st[i].key), label(st[i].target),
                                 label(st[j].target)));
        }
    }
    // 2) 已启用的改绑行 vs 出厂/固定键位（停用行不占键；目标动作自己的出厂表不参与）
    for (int i = 0; i < st.size(); ++i) {
        if (!st[i].enabled || st[i].factory || st[i].key.isEmpty())
            continue;
        for (int k = 0; k < occupied.size(); ++k) {
            if (!occupiedIds[k].isEmpty() && occupiedIds[k] == st[i].target)
                continue;
            if (occupied[k].second.contains(st[i].key)) {
                // 规格：冲突的两行都要标红（键帽 + 行内文字）。占用的若是
                // 可配置动作，把它对应的行一起标记；固定动作没有行，只标自己。
                QList<int> rows{i};
                if (!occupiedIds[k].isEmpty()) {
                    const int other = rowIndexOfAction(occupiedIds[k]);
                    if (other >= 0 && other != i)
                        rows.append(other);
                }
                markBad(rows,
                        tr("按键「%1」冲突：『%2』与『%3』被绑到同一组合键。")
                            .arg(keyText(st[i].key), label(st[i].target),
                                 occupied[k].first));
            }
        }
    }

    for (int i = 0; i < st.size(); ++i)
        setKeyRowConflict(i, bad.contains(i));
    return msgs.join(QStringLiteral("\n"));
}

// —— 主题切换验收探针（--smoke settheme:<mode>）——
void SettingsDialog::probeTheme(const QString &theme)
{
    // 「主题与材质」页自 2026-11-16 起改为延后构建（首次进入才建），而设置页默认停在
    // 「通用」。探针若直接读 m_themeCombo 会是空指针、静默不执行；这里先按用户真实路径
    // 把该页建出来（下标取构造期登记的 m_themePageIndex，拆页后不再写死序号）。
    if (!m_themeCombo && m_themePageIndex >= 0)
        ensurePageBuilt(m_themePageIndex);
    if (!m_themeCombo)
        return;
    const int idx = m_themeCombo->findData(theme);
    if (idx >= 0 && idx != m_themeCombo->currentIndex())
        m_themeCombo->setCurrentIndex(idx);   // → currentIndexChanged → applyThemePreview
}

// —— 验收探针（--smoke keyconflict）——
void SettingsDialog::probeKeyConflict()
{
    // 切到键盘页，让冲突行高亮进截图（下标取构造期登记值，拆页后不再写死序号）
    selectPage(m_keyboardPageIndex);
    // 把「删除」行热键改成 Ctrl+P（固定动作「打印」的主键），走真实保存链路：
    // 应弹「Ctrl+P 已被『打印』占用」、冲突行高亮、config 不落盘。
    for (const KeyRow &r : m_keyRows) {
        if (r.action == QLatin1String("del")) {
            r.edit->setKeySequence(QKeySequence(QStringLiteral("Ctrl+P")));
            break;
        }
    }
    // 冲突提示框是 exec 阻塞的：先定时在嵌套循环里截提示框证据再关掉它
    QTimer::singleShot(600, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            mb->grab().save(QStringLiteral("Temp/keys-conflict-msg.png"));
            mb->close();   // exec 随之返回，保存已被阻止
        }
    });
    if (!onAccepted()) {
        // 冲突行高亮态：窗口此时未被关闭（P0-1 之前这里已被 accept() 关掉）。
        grab().save(QStringLiteral("Temp/keys-conflict-row.png"));
    }
    close();
}

// —— 验收探针（--smoke saveprompt）：关闭设置时的三选一（第 4 批弹窗验收）——
// 只造一条真实待保存草稿（键盘页「删除」改绑），随后调 reject() 走与 ✕ / Esc
// 完全同一条关闭链路；三选一框的排版顺序、角色、默认钮、初始焦点落盘，供回执取证。
void SettingsDialog::probeSavePrompt(const QString &out)
{
    selectPage(m_keyboardPageIndex);   // 键盘页：背景有真实热键行，待保存草稿可见
    for (const KeyRow &r : m_keyRows) {
        if (r.action == QLatin1String("del")) {
            // 不冲突的键位，避免先弹「占用」框把三选一挡掉
            r.edit->setKeySequence(QKeySequence(QStringLiteral("Ctrl+Alt+F12")));
            break;
        }
    }
    updatePendingNote();

    QTimer::singleShot(500, this, [this, out]() {
        auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!mb)
            return;
        // buttons() 是加入顺序，不是视觉顺序；按 x 排序还原实际排版
        QList<QAbstractButton *> bs = mb->buttons();
        std::sort(bs.begin(), bs.end(), [](QAbstractButton *a, QAbstractButton *b) {
            return a->mapToGlobal(QPoint(0, 0)).x() < b->mapToGlobal(QPoint(0, 0)).x();
        });
        QString dump;
        QTextStream ts(&dump);
        ts << "pending=" << pendingChangeNames().join(QLatin1Char('|')) << "\n";
        ts << "msgbox=" << mb->windowTitle() << " | text=" << mb->text()
           << " | size=" << mb->width() << "x" << mb->height() << "\n";
        const QAbstractButton *def = mb->defaultButton();
        ts << "default=" << (def ? def->text() : QStringLiteral("(none)")) << "\n";
        int i = 0;
        for (QAbstractButton *b : bs) {
            auto *pb = qobject_cast<QPushButton *>(b);
            ts << "btn" << i++ << ": text=" << b->text()
               << " role=" << int(mb->buttonRole(b))
               << " default=" << (b == def ? 1 : 0)
               << " focus=" << (b->hasFocus() ? 1 : 0)
               << " enabled=" << (b->isEnabled() ? 1 : 0)
               << " obj=" << b->objectName()
               << " geom=" << b->mapToGlobal(QPoint(0, 0)).x() << ","
               << b->mapToGlobal(QPoint(0, 0)).y() << " " << b->width() << "x"
               << b->height() << "\n";
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
            f.write(dump.toUtf8());
    });

    reject();   // 阻塞在 box.exec()：外层的 --screenshot-ui 定时器仍会在嵌套循环里触发
}

// —— 批次13 键盘页即时化验收探针（--smoke kblive:<action>+<step>…）——
// 全部走真实控件链路：点勾选 = QCheckBox::click → toggled → applyInstantValue
// （写盘）+ MainWindow::applyLiveSetting（切换点重装热键表）；录入 = 向
// QKeySequenceEdit 派发真实 QKeyEvent（与用户按键同一路径）；保存 = 保存按钮。
// 每步把「勾选 / 可用 / 行内状态 / 配置原始值 / 运行态键位表 / 待保存提示」
// 追加到 outPath，用于「设置页仍开着」的会话内取证。
void SettingsDialog::probeKeyLive(const QString &spec, const QString &outPath)
{
    const QString out = outPath.isEmpty() ? QStringLiteral("Temp/key-live-probe.txt") : outPath;
    // 失败注入（QUIKVIEW_TEST_LIVE_FAIL）与写盘失败会弹模态提示：挂自动点掉器，
    // 否则 exec 卡住、后续 dump 永远不出。截图留证。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            mb->grab().save(QStringLiteral("Temp/key-live-msg.png"));
            if (auto *ok = mb->button(QMessageBox::Ok))
                ok->click();
        }
    });
    autoOk->start();
    // 关窗流程要 dump 关窗后的结果，对象留到进程退出（调用方设过 WA_DeleteOnClose）。
    setAttribute(Qt::WA_DeleteOnClose, false);

    QFile::remove(out);

    const auto rowIndex = [this](const QString &action) {
        for (int i = 0; i < m_keyRows.size(); ++i) {
            if (m_keyRows.at(i).action == action)
                return i;
        }
        return -1;
    };
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());

    const auto dump = [this, out, rowIndex, host](const QString &tag, const QString &action) {
        QString text;
        QTextStream ts(&text);
        ts << "[" << tag << "]\n";
        const int i = rowIndex(action);
        if (i < 0) {
            ts << "action=" << action << " missing=1\n";
        } else {
            const KeyRow &r = m_keyRows.at(i);
            QSettings &s = Config::instance().settings();
            const Config &cfg = Config::instance();
            const QString enabledFull = QStringLiteral("config/keyboard/%1_enabled").arg(action);
            const QString keyFull = QStringLiteral("config/keyboard/%1_key").arg(action);
            const QString state = r.stateLab ? r.stateLab->property("state").toString() : QString();
            ts << "action=" << action << "\n"
               << "checked=" << (r.cb->isChecked() ? 1 : 0)
               << " cb_enabled=" << (r.cb->isEnabled() ? 1 : 0)
               << " edit=\"" << r.edit->keySequence().toString(QKeySequence::PortableText)
               << "\"\n"
               << "row_state=" << (state.isEmpty() ? QStringLiteral("-") : state)
               << " state_text=" << (r.stateLab ? r.stateLab->text() : QString()) << "\n"
               // 命令 ID 化（H1-7）后的真源：<CMD>_enabled / <CMD>_keys(_set)。
               << "cmd=" << (r.cmd.isEmpty() ? QStringLiteral("-") : r.cmd)
               << " cmd_enabled="
               << (cfg.commandEnabled(r.cmd, !r.defHotkey.isEmpty() || cfg.commandKeysSaved(r.cmd))
                       ? 1 : 0)
               << " cmd_keys_saved=" << (cfg.commandKeysSaved(r.cmd) ? 1 : 0)
               << " cmd_keys=\"" << cfg.commandKeys(r.cmd).join(QLatin1Char('|')) << "\"\n"
               // 旧槽位镜像（降级回退用），确认两份数据不打架。
               << "cfg_enabled=" << (s.value(enabledFull).toBool() ? 1 : 0)
               << " cfg_enabled_present=" << (s.contains(enabledFull) ? 1 : 0)
               << " cfg_key=\"" << s.value(keyFull).toString()
               << "\" cfg_key_present=" << (s.contains(keyFull) ? 1 : 0) << "\n"
               << "pending="
               << (m_footerNote && m_footerNote->isVisible() ? m_footerNote->text()
                                                             : QStringLiteral("-"))
               << "\n"
               << "pending_names=" << pendingChangeNames().join(QStringLiteral("|")) << "\n"
               << "runtime_slideshow=" << (host && host->slideshowRunning() ? 1 : 0) << "\n"
               // 冲突时保存按钮由 refreshKeyConflictBanner 置灰：这里把它的可用态
               // 一起记下来，「点保存被拦」既有按钮态证据、也有配置未变的证据。
               << "btn_ok_enabled=" << (m_btnOk ? (m_btnOk->isEnabled() ? 1 : 0) : -1) << "\n";
            if (host)
                ts << "keys=" << host->shortcutsReport() << "\n";
            ts << "dialog_open=" << (isVisible() ? 1 : 0) << "\n";
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write(text.toUtf8());
    };

    // 三选一确认框：先按目标按钮名挂一次性点击器，再走真实 reject()。
    const auto answerBox = [this](const QString &wanted) {
        QTimer::singleShot(200, this, [this, wanted]() {
            QMessageBox *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!mb)
                return;
            for (QAbstractButton *b : mb->buttons()) {
                if (b->text() == wanted) {
                    b->click();
                    return;
                }
            }
        });
    };

    // 逐步执行（每步之间留一个事件循环，保证写盘/布局/热键重装都跑完）。
    // 步骤链跨多次事件循环存活，用 shared_ptr 持有自身，避免悬空引用。
    auto runner = std::make_shared<std::function<void(int)>>();
    *runner = [this, spec, out, rowIndex, dump, answerBox, host, runner](int stepIndex) {
        const QStringList parts = spec.split(u'+');
        if (stepIndex >= parts.size()) {
            // 结束：设置页自身截图（--screenshot 抓主窗口抓不到它）。
            grab().save(QStringLiteral("Temp/key-live-settings.png"));
            return;
        }
        const QString step = parts.at(stepIndex).trimmed();
        const QString action = parts.value(0).trimmed();
        const int i = rowIndex(action);
        if (step.startsWith(QLatin1String("dump"))) {
            const QString tag = step.mid(5).isEmpty() ? QStringLiteral("dump%1").arg(stepIndex)
                                                      : step.mid(5).trimmed();
            dump(tag, action);
        } else if ((step == QLatin1String("on") || step == QLatin1String("off")) && i >= 0) {
            const bool want = step == QLatin1String("on");
            if (!m_keyRows.at(i).cb->isEnabled()) {
                QFile f(out);
                if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                    f.write(QStringLiteral("[step%1] click_skipped=1 reason=cb_disabled\n")
                                .arg(stepIndex).toUtf8());
                }
            } else if (m_keyRows.at(i).cb->isChecked() != want) {
                m_keyRows.at(i).cb->click();   // 真实点击链路
            }
        } else if (step.startsWith(QLatin1String("record:")) && i >= 0) {
            QKeySequenceEdit *edit = m_keyRows.at(i).edit;
            const QKeySequence seq(step.mid(7).trimmed());
            if (!seq.isEmpty()) {
                edit->clear();
                edit->setFocus(Qt::OtherFocusReason);
                QApplication::processEvents();
                const int key = seq[0].toCombined();
                const Qt::KeyboardModifiers mods = Qt::KeyboardModifiers(key & Qt::KeyboardModifierMask);
                const int baseKey = (key & ~Qt::KeyboardModifierMask);
                QKeyEvent press(QEvent::KeyPress, baseKey, mods,
                                seq.toString(QKeySequence::NativeText));
                QApplication::sendEvent(edit, &press);
                QKeyEvent release(QEvent::KeyRelease, baseKey, mods);
                QApplication::sendEvent(edit, &release);
                // 结束录制（等价用户按完键后离开输入框）：QKeySequenceEdit 在焦点
                // 离开时才把草稿定稿并发 keySequenceChanged，冲突提示随之刷新。
                edit->clearFocus();
                QApplication::processEvents();
            }
        } else if (step == QLatin1String("clear") && i >= 0) {
            QKeySequenceEdit *edit = m_keyRows.at(i).edit;
            edit->setFocus(Qt::OtherFocusReason);
            QApplication::processEvents();
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(edit, &esc);
        } else if (step == QLatin1String("save") && m_btnOk) {
            if (!m_btnOk->isEnabled()) {
                // 冲突态下保存按钮本来就点不动：显式记下来，别让「没反应」被读成链路断。
                QFile f(out);
                if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                    f.write(QStringLiteral("[step%1] save_skipped=1 reason=btn_disabled\n")
                                .arg(stepIndex).toUtf8());
                }
            } else {
                m_btnOk->click();   // 走 accept() → onAccepted() 唯一保存入口
            }
        } else if (step == QLatin1String("reapply") && host) {
            // 保存后按关窗同一函数重装热键表（真实关窗时由 onSettings / destroyed
            // 触发；探针里设置页对象还在，显式调一次以便同进程取证键位切换）。
            host->reapplyShortcuts();
        } else if (step.startsWith(QLatin1String("shot:"))) {
            grab().save(QStringLiteral("Temp/%1").arg(step.mid(5).trimmed()));
        } else if (step.startsWith(QLatin1String("close:"))) {
            const QString how = step.mid(6).trimmed();
            if (how == QLatin1String("discard"))
                answerBox(tr("不保存"));
            else if (how == QLatin1String("keep"))
                answerBox(tr("继续编辑"));
            else if (how == QLatin1String("save"))
                answerBox(tr("保存并关闭"));
            QMetaObject::invokeMethod(this, [this]() { reject(); }, Qt::QueuedConnection);
        }
        // QKeySequenceEdit 在「松键后 1 秒」才把录入定稿并发 keySequenceChanged，
        // 录入步之后多等一会儿再 dump，否则读到的是「正在录入」而不是定稿结果。
        const int gap = step.startsWith(QLatin1String("record:")) ? 1200 : 320;
        QTimer::singleShot(gap, this, [runner, stepIndex]() { (*runner)(stepIndex + 1); });
    };

    // 先切到键盘页（按导航文案定位，避免写死页序号）；再开始执行。
    QTimer::singleShot(350, this, [this]() {
        for (QAbstractButton *b : m_tabs) {
            if (b->text().contains(tr("键盘"))) {
                b->click();
                break;
            }
        }
    });
    QTimer::singleShot(700, this, [runner]() { (*runner)(1); });
}

// —— 批次22 即时化验收探针（--smoke etcprobe:<spec>）——
// 走真实 PillToggle::click → applyLiveCheck（下发运行态 + 写盘 + 失败回退），
// 不绕过任何链路。dump 同一会话内「控件态 / Config getter / QSettings 原始值」
// 证明写盘即被运行态读到（QSettings 单实例），且页面内控件态随切换即时更新。
void SettingsDialog::probeEtcLive(const QString &spec)
{
    const auto dump = [this](const QString &tag) {
        Config &cfg = Config::instance();
        QSettings &s = cfg.settings();
        const auto b = [&s](const char *full) { return s.value(QString::fromLatin1(full)).toBool(); };
        QString out;
        QTextStream ts(&out);
        ts << "[" << tag << "]\n";
        const struct { const char *key; const char *full; bool getter; bool checked; } rows[] = {
            { "etc/raw_thumbnail",       "config/etc/raw_thumbnail",       cfg.rawThumbnail(),       false },
            { "etc/fit_window_to_image", "config/etc/fit_window_to_image", cfg.fitWindowToImage(),   false },
            { "etc/disable_screensaver", "config/etc/disable_screensaver", cfg.disableScreensaver(), false },
        };
        for (auto &r : rows) {
            bool checked = false;
            for (PillToggle *t : findChildren<PillToggle *>())
                if (t->property("cfgKey").toString() == QLatin1String(r.key)) { checked = t->isChecked(); break; }
            ts << r.key
               << " checked=" << (checked ? "true" : "false")
               << " getter=" << (r.getter ? "true" : "false")
               << " stored=" << (b(r.full) ? "true" : "false")
               << " present=" << (s.contains(QString::fromLatin1(r.full)) ? "1" : "0") << "\n";
        }
        // 联动项 #82 noRawLoad 不被误伤：单独 dump
        ts << "etc/no_raw_load getter=" << (cfg.noRawLoad() ? "true" : "false") << "\n";
        QFile f(QStringLiteral("Temp/etc-live-probe.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            f.write(out.toUtf8());
        }
    };

    QTimer::singleShot(400, this, [this, spec, dump]() {
        // 十三页拆分后三个探针开关分居两页：先建「通用」（按图调窗 / 禁用屏保），
        // 再进「缓存与载入」（RAW 缩略图）；延后构建页首次进入才建控件。
        const auto navs = findChildren<QPushButton *>(QStringLiteral("navItem"));
        for (QPushButton *b : navs) {
            if (b->text().contains(tr("通用"))) { b->click(); break; }
        }
        QTimer::singleShot(350, this, [this, spec, dump]() {
        const auto navs2 = findChildren<QPushButton *>(QStringLiteral("navItem"));
        for (QPushButton *b : navs2) {
            if (b->text().contains(tr("缓存与载入"))) { b->click(); break; }
        }
        QTimer::singleShot(500, this, [this, spec, dump]() {
            QFile::remove(QStringLiteral("Temp/etc-live-probe.txt"));
            dump(QStringLiteral("before"));
            // spec: "key=on|off+key=on|off"（+ 分隔：--smoke 用逗号拆命令）
            const QStringList items = spec.split(u'+');
            for (const QString &item : items) {
                const int eq = item.indexOf(u'=');
                if (eq < 0) continue;
                const QString key = item.left(eq).trimmed();
                const bool want = item.mid(eq + 1).trimmed() == QLatin1String("on");
                for (PillToggle *t : findChildren<PillToggle *>()) {
                    if (t->property("cfgKey").toString() != key) continue;
                    if (t->isChecked() != want)
                        t->click();   // 真实链路：applyLiveCheck → applyLiveSetting → 写盘
                    break;
                }
            }
            QTimer::singleShot(500, this, [this, dump]() {
                dump(QStringLiteral("after"));
                // 设置页自身 grab（--screenshot 抓的是主窗口，抓不到模态设置页）
                grab().save(QStringLiteral("Temp/etc-live-settings.png"));
            });
        });
        });
    });
}


// —— 批次18 验收探针（--smoke folderprobe:<root>）——
// 全部走真实控件链路：输入框 textChanged → 300ms 防抖 → applyPhotoFolderLive
// （applyLiveSetting 下发 + applyInstantValue 写盘 + 行内状态行）；「浏览…」回填同一条；
// 「打开」读已生效的配置值。root 由调用方给独立临时目录，样本图与落点都在里面。
void SettingsDialog::probeFolderLive(const QString &root)
{
    QDir().mkpath(root);
    const QString dirA = root + QStringLiteral("/valid-a");
    const QString dirB = root + QStringLiteral("/valid-b");
    QDir().mkpath(dirA);
    QDir().mkpath(dirB);
    const QString missing = root + QStringLiteral("/missing");
    const QString logPath = root + QStringLiteral("/folder1-live-probe.txt");
    const QString sample = root + QStringLiteral("/sample.png");
    {
        QImage img(24, 24, QImage::Format_ARGB32);
        img.fill(QColor(198, 120, 48));
        img.save(sample);
    }
    QFile::remove(logPath);

    // 兜底截图位：任何非预期模态（例如失败注入下的「未能即时生效」）都留一张图。
    m_probeModalShot = root + QStringLiteral("/99-modal.png");

    const auto append = [logPath](const QString &line) {
        QFile f(logPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write(line.toUtf8());
    };

    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    if (host)
        host->openFileFitting(sample);   // 真实打开一张图，下面的复制动作才有源文件

    // 模态提示（空 / 不存在两态）：先截图再关掉，避免 exec 把后续步骤卡死。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(150);
    connect(autoOk, &QTimer::timeout, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (!m_probeModalShot.isEmpty())
                mb->grab().save(m_probeModalShot);
            mb->close();
        }
    });
    autoOk->start();

    const auto dump = [this, append](const QString &tag) {
        QSettings &s = Config::instance().settings();
        const QString key = QStringLiteral("config/etc/photo_folder_1");
        const QString line =
            QStringLiteral("[%1] edit=%2 stored=%3 present=%4 status=%5\n")
                .arg(tag,
                     m_photoFolder1 ? m_photoFolder1->text() : QStringLiteral("-"),
                     s.value(key).toString(),
                     s.contains(key) ? QStringLiteral("1") : QStringLiteral("0"),
                     m_photoFolder1Status ? m_photoFolder1Status->text()
                                         : QStringLiteral("-"));
        append(line);
    };
    // 复制动作走菜单同一实现（transferCurrentToFolder 现读 config），落点即运行态证据。
    const auto copyCheck = [host, append](const QString &tag) {
        QString dest;
        QString error;
        const bool ok = host ? host->transferCurrentToFolder(
                                   QStringLiteral("config/etc/photo_folder_1"), false, &dest, &error)
                             : false;
        append(QStringLiteral("[%1] copy_ok=%2 dest=%3 dest_exists=%4 error=%5\n")
                   .arg(tag, ok ? QStringLiteral("1") : QStringLiteral("0"), dest,
                        (!dest.isEmpty() && QFileInfo::exists(dest)) ? QStringLiteral("1")
                                                                     : QStringLiteral("0"),
                        error));
    };
    const auto grabPage = [this, root, append](const QString &name) {
        const bool ok = grab().save(root + QLatin1Char('/') + name);
        append(QStringLiteral("[shot] %1 ok=%2\n")
                   .arg(name, ok ? QStringLiteral("1") : QStringLiteral("0")));
    };
    // 顺序步骤（每 700ms 一步，走真实控件；模态提示由上面的定时器收掉）。
    auto *steps = new QList<std::function<void()>>;
    steps->append([this]() {
        for (QPushButton *b : findChildren<QPushButton *>(QStringLiteral("navItem")))
            if (b->text().contains(tr("浏览"))) { b->click(); break; }
    });
    steps->append([dump, grabPage]() { dump(QStringLiteral("initial")); grabPage(QStringLiteral("00-initial.png")); });
    steps->append([this, missing]() { m_photoFolder1->setText(missing); });
    steps->append([dump, copyCheck, grabPage]() {
        dump(QStringLiteral("invalid-typed"));
        copyCheck(QStringLiteral("invalid"));
        grabPage(QStringLiteral("01-invalid.png"));
    });
    steps->append([this]() { m_photoFolder1->setText(QString()); });
    steps->append([dump, copyCheck, grabPage]() {
        dump(QStringLiteral("empty"));
        copyCheck(QStringLiteral("empty"));
        grabPage(QStringLiteral("02-empty.png"));
    });
    steps->append([this, dirA]() { m_photoFolder1->setText(dirA); });
    steps->append([dump, copyCheck, grabPage]() {
        dump(QStringLiteral("valid-a"));
        copyCheck(QStringLiteral("valid-a"));
        grabPage(QStringLiteral("03-valid-a.png"));
    });
    steps->append([this, dirB]() { m_photoFolder1->setText(dirB); });
    steps->append([dump, copyCheck, grabPage]() {
        dump(QStringLiteral("valid-b"));
        copyCheck(QStringLiteral("valid-b"));
        grabPage(QStringLiteral("04-valid-b.png"));
    });
    steps->append([this, root]() {
        m_photoFolder1->setText(QString());
        m_probeModalShot = root + QStringLiteral("/05-open-empty.png");
        for (QPushButton *b : m_photoFolder1->parentWidget()->findChildren<QPushButton *>())
            if (b->text() == tr("打开")) { b->click(); break; }
    });
    steps->append([dump]() { dump(QStringLiteral("open-empty")); });
    steps->append([this, root, missing]() {
        m_probeModalShot = root + QStringLiteral("/06-open-missing.png");
        m_photoFolder1->setText(missing);
        QTimer::singleShot(250, this, [this]() {
            for (QPushButton *b : m_photoFolder1->parentWidget()->findChildren<QPushButton *>())
                if (b->text() == tr("打开")) { b->click(); break; }
        });
    });
    steps->append([dump]() { dump(QStringLiteral("open-missing")); });
    steps->append([this, root, dirA]() {
        m_probeModalShot = root + QStringLiteral("/07-open-valid.png");
        m_photoFolder1->setText(dirA);
        QTimer::singleShot(250, this, [this]() {
            for (QPushButton *b : m_photoFolder1->parentWidget()->findChildren<QPushButton *>())
                if (b->text() == tr("打开")) { b->click(); break; }
        });
    });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("open-valid"));
        grabPage(QStringLiteral("08-final.png"));
    });
    steps->append([this]() { close(); });

    auto *runner = new QTimer(this);
    auto *idx = new int(0);
    runner->setInterval(700);
    connect(runner, &QTimer::timeout, this, [runner, idx, steps]() {
        if (*idx >= steps->size()) {
            runner->stop();
            runner->deleteLater();
            delete steps;
            delete idx;
            return;
        }
        (*steps)[(*idx)++]();
    });
    runner->start();
}

// —— 新进程读回探针（--smoke folderrestore:<root>）——
void SettingsDialog::probeFolderRestore(const QString &root)
{
    QDir().mkpath(root);
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(900);
    connect(timer, &QTimer::timeout, this, [this, root]() {
        for (QPushButton *b : findChildren<QPushButton *>(QStringLiteral("navItem")))
            if (b->text().contains(tr("浏览"))) { b->click(); break; }
        QTimer::singleShot(600, this, [this, root]() {
            QSettings &s = Config::instance().settings();
            const QString key = QStringLiteral("config/etc/photo_folder_1");
            QFile f(root + QStringLiteral("/folder1-restore.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                ts << "edit=" << (m_photoFolder1 ? m_photoFolder1->text() : QStringLiteral("-"))
                   << " stored=" << s.value(key).toString()
                   << " present=" << (s.contains(key) ? 1 : 0)
                   << " status=" << (m_photoFolder1Status ? m_photoFolder1Status->text()
                                                          : QStringLiteral("-"))
                   << "\n";
            }
            grab().save(root + QStringLiteral("/09-restore.png"));
            close();
        });
    });
    timer->start();
}


// —— 验收探针（--smoke viewprobe / viewcancel / vievesc / viewclose / viewsave，
//    见 MainWindow::runSmokeCommand）——
// spec: "key=on+key=off"（+ 分隔：--smoke 用逗号拆命令）。每切换一项立刻 dump
// 一次（tag = step:<key>=<on|off>），最后 dump after / 截图 / 按 closeMode 走
// 真实关闭链路，再 dump after-close（用于三链路回滚取证）。
void SettingsDialog::probeViewLive(const QString &spec, int closeMode, bool thenSave)
{
    // 「失败注入」时 applyLiveCheck 会弹模态 warning，探针要先挂一个自动点掉它的
    // 定时器，否则 exec 卡住、后面的 dump 永远不出。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            // 失败注入的取证：把「未能即时生效」提示原样存一张，再点掉。
            mb->grab().save(QStringLiteral("Temp/view-live-fail.png"));
            if (auto *ok = mb->button(QMessageBox::Ok))
                ok->click();
        }
    });
    autoOk->start();
    // reject / accept 会关窗；探针要在关窗之后继续 dump 回滚结果，所以去掉
    // WA_DeleteOnClose（MainWindow 建这个探针对话框时设的），对象留到进程退出。
    setAttribute(Qt::WA_DeleteOnClose, false);

    const auto dump = [this](const QString &tag) {
        Config &cfg = Config::instance();
        QSettings &s = cfg.settings();
        const auto b = [&s](const char *full) { return s.value(QString::fromLatin1(full)).toBool(); };
        const auto present = [&s](const char *full) { return s.contains(QString::fromLatin1(full)) ? 1 : 0; };
        QString out;
        QTextStream ts(&out);
        ts << "[" << tag << "]\n";
        const struct { const char *key; const char *full; bool getter; } rows[] = {
            { "view/save_zoom_state", "config/view/save_zoom_state", cfg.saveZoomState() },
            { "view/overlay_filename", "config/view/overlay_filename", cfg.overlayFilename() },
            { "view/show_anim_control", "config/view/show_anim_control", cfg.showAnimControl() },
            { "view/show_tooltip", "config/view/show_tooltip", cfg.showTooltip() },
        };
        for (const auto &r : rows) {
            bool checked = false;
            for (PillToggle *t : findChildren<PillToggle *>())
                if (t->property("cfgKey").toString() == QLatin1String(r.key)) {
                    checked = t->isChecked();
                    break;
                }
            ts << r.key
               << " checked=" << (checked ? "true" : "false")
               << " getter=" << (r.getter ? "true" : "false")
               << " stored=" << (b(r.full) ? "true" : "false")
               << " present=" << present(r.full);
            if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
                ts << " runtime=" << host->liveSettingValue(QString::fromLatin1(r.key)).toBool();
            ts << "\n";
        }
        if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget())) {
            ts << "mainwin " << host->viewLiveStateDump() << "\n";
            // 同页回归项 #12/#14/#16：只 dump 落盘值与运行态（getter 在 Config 里
            // 各有实现，这里统一走 liveSettingValue，与设置页显示同一个来源）。
            for (const char *k : { "view/show_side_arrow", "view/show_zoom_control",
                                   "view/exif_small_font" }) {
                const QString key = QString::fromLatin1(k);
                ts << "regress " << key
                   << " stored=" << (b(("config/" + key).toLatin1().constData()) ? "true" : "false")
                   << " present=" << (s.contains(QStringLiteral("config/") + key) ? 1 : 0)
                   << " runtime=" << host->liveSettingValue(key).toBool() << "\n";
            }
        }
        ts << "dialogVisible=" << (isVisible() ? 1 : 0)
           << " note=\""
           << (m_browseLiveNote && m_browseLiveNote->isVisible()
                   ? m_browseLiveNote->text() : QStringLiteral("(hidden)"))
           << "\"\n";
        QFile f(QStringLiteral("Temp/view-live-probe.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write(out.toUtf8());
    };

    const auto clickToggle = [this](const QString &key, bool want) {
        for (PillToggle *t : findChildren<PillToggle *>()) {
            if (t->property("cfgKey").toString() != key)
                continue;
            if (t->isChecked() != want)
                t->click();   // 真实链路：applyLiveCheck → applyLiveSetting → 写盘
            return true;
        }
        return false;
    };

    QTimer::singleShot(400, this, [this, spec, closeMode, thenSave, dump, clickToggle, autoOk]() {
        // 「画面信息」是延后构建页：先进页把视觉开关建出来（与用户点导航同一路径）。
        const auto navs = findChildren<QPushButton *>(QStringLiteral("navItem"));
        for (QPushButton *b : navs) {
            if (b->text().contains(tr("画面信息"))) { b->click(); break; }
        }
        QTimer::singleShot(500, this, [this, spec, closeMode, thenSave, dump, clickToggle, autoOk]() {
            QFile::remove(QStringLiteral("Temp/view-live-probe.txt"));
            dump(QStringLiteral("before"));
            const QStringList items = spec.split(u'+');
            for (const QString &item : items) {
                const int eq = item.indexOf(u'=');
                if (eq < 0)
                    continue;
                const QString key = item.left(eq).trimmed();
                const bool want = item.mid(eq + 1).trimmed() == QLatin1String("on");
                // 悬浮提示的真实行为取证：切到「关」之前先点亮一个系统工具提示，
                // 切换后 dump 出的 tipvis 应为 0（隐藏发生在 applyLiveSetting 里）。
                if (key == QLatin1String("view/show_tooltip") && !want
                    && !QToolTip::isVisible()) {
                    QToolTip::showText(QCursor::pos(), QStringLiteral("probe-tip"), this);
                    dump(QStringLiteral("tip-primed"));
                }
                if (!clickToggle(key, want))
                    dump(QStringLiteral("step-missing:") + item);
                dump(QStringLiteral("step:") + item);
            }
            QTimer::singleShot(600, this, [this, closeMode, thenSave, dump, autoOk]() {
                dump(QStringLiteral("after"));
                grab().save(QStringLiteral("Temp/view-live-settings.png"));
                // 真实关闭链路：1 = footer「取消」钮；2 = Esc 键；3 = 标题栏 ✕（close()）；
                // 4 = footer「保存设置」（accept → 保留）。都落在同一个 reject() / accept()。
                if (closeMode == 1) {
                    for (QPushButton *b : findChildren<QPushButton *>())
                        if (b->text() == tr("取消")) { b->click(); break; }
                } else if (closeMode == 2) {
                    QKeyEvent ev(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                    QApplication::sendEvent(this, &ev);
                } else if (closeMode == 3) {
                    close();
                } else if (closeMode == 4 || thenSave) {
                    if (m_btnOk)
                        m_btnOk->click();
                }
                if (closeMode != 0 || thenSave) {
                    dump(QStringLiteral("after-close"));
                    autoOk->stop();
                } else {
                    autoOk->stop();
                }
            });
        });
    });
}

// —— 验收探针（--smoke iprobe / ipcancel / ipesc / ipclose / ipsave，
//    见 MainWindow::runSmokeCommand）——
// spec: "strong_sharpen=on+cache_image=off+cache_size=64+align_top_when_large=off"
// （+ 分隔：--smoke 用逗号拆命令）。每项走真实控件链路：
// PillToggle::click → applyLiveCheck → applyLiveSetting → 写盘；数值框 setValue →
// applyCacheSizeLive → applyLiveSetting → 写盘。每切一项 dump 一次，最后按 closeMode
// 走真实关闭链路再 dump after-close，用于三链路回滚取证。
void SettingsDialog::probeImageProcLive(const QString &spec, int closeMode, bool thenSave)
{
    // 失败注入会弹模态 warning：探针先挂自动点掉它的定时器，顺带留一张提示原文。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            mb->grab().save(QStringLiteral("Temp/ip-live-fail.png"));
            if (auto *ok = mb->button(QMessageBox::Ok))
                ok->click();
        }
    });
    autoOk->start();
    setAttribute(Qt::WA_DeleteOnClose, false);   // 关窗后还要 dump 回滚结果

    const auto dump = [this](const QString &tag) {
        Config &cfg = Config::instance();
        QSettings &s = cfg.settings();
        const auto stored = [&s](const char *full) {
            return s.value(QString::fromLatin1(full)).toBool() ? "true" : "false";
        };
        const auto present = [&s](const char *full) {
            return s.contains(QString::fromLatin1(full)) ? 1 : 0;
        };
        QString out;
        QTextStream ts(&out);
        ts << "[" << tag << "]\n";
        const struct { const char *key; const char *full; QString getter; } rows[] = {
            { "imageproc/strong_sharpen", "config/imageproc/strong_sharpen",
              cfg.strongSharpen() ? QStringLiteral("true") : QStringLiteral("false") },
            { "imageproc/cache_image", "config/imageproc/cache_image",
              cfg.cacheNextImage() ? QStringLiteral("true") : QStringLiteral("false") },
            { "imageproc/cache_size_mb", "config/imageproc/cache_size_mb",
              QString::number(cfg.cacheSizeMb()) },
            { "imageproc/align_top_when_large", "config/imageproc/align_top_when_large",
              cfg.alignTopWhenLarge() ? QStringLiteral("true") : QStringLiteral("false") },
        };
        for (const auto &r : rows) {
            QString checked = QStringLiteral("na");
            for (PillToggle *t : findChildren<PillToggle *>()) {
                if (t->property("cfgKey").toString() == QLatin1String(r.key)) {
                    checked = t->isChecked() ? QStringLiteral("true") : QStringLiteral("false");
                    break;
                }
            }
            if (QLatin1String(r.key) == QLatin1String("imageproc/cache_size_mb") && m_cacheSize)
                checked = QString::number(m_cacheSize->value());
            ts << r.key << " checked=" << checked
               << " getter=" << r.getter
               << " stored=" << stored(r.full)
               << " present=" << present(r.full);
            if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
                ts << " runtime=" << host->liveSettingValue(QString::fromLatin1(r.key)).toString();
            ts << "\n";
        }
        if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
            ts << "mainwin " << host->imageProcLiveStateDump() << "\n";
        ts << "dialogVisible=" << (isVisible() ? 1 : 0) << " note=\""
           << (m_imageProcLiveNote && m_imageProcLiveNote->isVisible()
                   ? m_imageProcLiveNote->text() : QStringLiteral("(hidden)"))
           << "\"\n";
        QFile f(QStringLiteral("Temp/ip-live-probe.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write(out.toUtf8());
    };

    QTimer::singleShot(400, this, [this, spec, closeMode, thenSave, dump, autoOk]() {
        // 四项分居「渲染与画质」（#20）与「缓存与载入」（#21/#22）、「浏览」（#23）：
        // 先补齐全部页再切到「缓存与载入」，保证 status line 截图与所有控件都已在位。
        ensureAllPagesBuilt();
        int pageIdx = -1;
        for (int i = 0; i < m_pageTitles.size(); ++i) {
            if (m_pageTitles.at(i).contains(tr("缓存与载入"))) {
                pageIdx = i;
                break;
            }
        }
        if (pageIdx >= 0)
            selectPage(pageIdx);
        QTimer::singleShot(500, this, [this, spec, closeMode, thenSave, dump, autoOk]() {
            QFile::remove(QStringLiteral("Temp/ip-live-probe.txt"));
            dump(QStringLiteral("before"));
            const QStringList items = spec.split(u'+');
            for (const QString &item : items) {
                const int eq = item.indexOf(u'=');
                if (eq < 0)
                    continue;
                const QString key0 = item.left(eq).trimmed();
                // 允许简写：cache_size → imageproc/cache_size_mb；其余无页前缀时补 imageproc/。
                QString key = key0;
                if (key == QLatin1String("cache_size"))
                    key = QStringLiteral("imageproc/cache_size_mb");
                else if (!key.contains(u'/'))
                    key = QStringLiteral("imageproc/") + key;
                const QString value = item.mid(eq + 1).trimmed();
                if (key == QLatin1String("imageproc/cache_size_mb")) {
                    // setValue 会同步发 valueChanged → applyCacheSizeLive（真实链路）；
                    // keyboardTracking=false 只影响键入过程，不影响程序化赋值。
                    if (m_cacheSize)
                        m_cacheSize->setValue(value.toInt());
                } else {
                    const bool want = value == QLatin1String("on");
                    for (PillToggle *t : findChildren<PillToggle *>()) {
                        if (t->property("cfgKey").toString() != key)
                            continue;
                        if (t->isChecked() != want)
                            t->click();   // 真实链路
                        break;
                    }
                }
                dump(QStringLiteral("step:") + item);
            }
            // 预读是异步的（单飞解码）：留一段时间让「打开后真的读了相邻图」
            // 在 cache_insert / preload_start 日志里落下来。
            QTimer::singleShot(1500, this, [this, closeMode, thenSave, dump, autoOk]() {
                dump(QStringLiteral("after"));
                grab().save(QStringLiteral("Temp/ip-live-settings.png"));
                if (closeMode == 1) {
                    for (QPushButton *b : findChildren<QPushButton *>())
                        if (b->text() == tr("取消")) { b->click(); break; }
                } else if (closeMode == 2) {
                    QKeyEvent ev(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                    QApplication::sendEvent(this, &ev);
                } else if (closeMode == 3) {
                    close();
                } else if (closeMode == 4 || thenSave) {
                    if (m_btnOk)
                        m_btnOk->click();
                }
                if (closeMode != 0 || thenSave) {
                    dump(QStringLiteral("after-close"));
                }
                autoOk->stop();
            });
        });
    });
}

// —— 验收探针（--smoke iprobe:<k=v+k=v> / ipstep:<k=v+…> / ipclose:<mode>）——
// 全走真实控件链路：下拉 currentIndexChanged → applyLiveCombo → applyLiveSetting
// → 写盘；开关 → applyLiveCheck。不直接改 QSettings，验的是「切一下即时生效」本身。
void SettingsDialog::probeImgProcDump(const QString &tag)
{
    // 一行一档：「控件当前值 / ini 原始值 / 主窗口运行态」，外加主窗运行态串与
    // 三条页内状态行的可见性与文案——验收看的是「画面/运行态真的变了」。
    const QSettings &s = Config::instance().settings();
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    QString outPath = qEnvironmentVariable("SOLEVIEW_PROBE_OUT");
    if (outPath.isEmpty())
        outPath = qEnvironmentVariable("QUIKVIEW_PROBE_OUT",
                                       QStringLiteral("Temp/imgproc-live-probe.txt"));
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return;
    QTextStream ts(&f);
    ts << "[" << tag << "]\n";
    const struct { const char *key; const char *full; } rows[] = {
        { "imageproc/interpolate", "config/imageproc/interpolate" },
        { "imageproc/preview_mode", "config/imageproc/preview_mode" },
        { "imageproc/pageturn_fx", "config/imageproc/pageturn_fx" },
        { "imageproc/gif_transparent", "config/imageproc/gif_transparent" },
        { "imageproc/canvas_bg", "config/imageproc/canvas_bg" },
    };
    for (const auto &r : rows) {
        const QString key = QString::fromLatin1(r.key);
        QString ui = QStringLiteral("(unbuilt)");
        for (const LiveCombo &item : m_liveCombos)
            if (item.key == key)
                ui = item.combo->currentData().toString();
        for (const LiveCheck &item : m_liveChecks)
            if (key == QString::fromLatin1(item.key))
                ui = item.cb->isChecked() ? QStringLiteral("on") : QStringLiteral("off");
        ts << key << " ui=" << ui
           << " ini=\"" << s.value(QString::fromLatin1(r.full)).toString() << "\""
           << " present=" << (s.contains(QString::fromLatin1(r.full)) ? 1 : 0);
        if (host)
            ts << " runtime=\"" << host->liveSettingValue(key).toString() << "\"";
        ts << "\n";
    }
    if (host)
        ts << "mainwin " << host->imageProcLiveStateDump() << "\n";
    for (const QLabel *n : { m_imageProcLiveNote, m_viewLiveNote, m_browseLiveNote })
        ts << "note[" << (n && n->isVisible() ? "shown" : "hidden") << "]=\""
           << (n ? n->text() : QString()) << "\"\n";
    ts << "dialogVisible=" << (isVisible() ? 1 : 0) << "\n";
}

// #96：四档「性能预算」+ 缓存大小联动的自动化取证探针。
// 每步一行，字段口径：
//   step=<原样 step>  tier=<下拉当前 data>  cache=<数值框当前值>
//   ini_tier / ini_cache = QSettings 原始值（present=0 表示从未落盘）
//   cfg_tier / cfg_cache = Config getter（cfg_tier=-1 即「自动」）
//   ledger_main_mb / ledger_inflight_mb = 账本当前档位（按本机物理内存自动选档）
//   runtime_cache = 主窗口运行态真实值（ImageCache 淘汰水位）
void SettingsDialog::probePerfBudget(const QString &spec)
{
    // 下发失败会弹模态 warning：挂一个自动点掉它的定时器，否则后续 dump 出不来。
    // 「取消关闭」若撞上「保存更改？」确认框（意外出现草稿），点「不保存」继续，
    // 否则 box.exec() 会把整个用例挂到超时。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, []() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (auto *ok = mb->button(QMessageBox::Ok)) {
                ok->click();
                return;
            }
            const auto buttons = mb->buttons();
            for (QAbstractButton *b : buttons) {
                if (mb->buttonRole(b) == QMessageBox::DestructiveRole) {
                    b->click();
                    return;
                }
            }
        }
    });
    autoOk->start();
    // 关窗（取消）后还要 dump 回滚结果：对象留到进程退出。
    setAttribute(Qt::WA_DeleteOnClose, false);

    QTimer::singleShot(400, this, [this, spec]() {
        ensureAllPagesBuilt();
        int pageIdx = -1;
        for (int i = 0; i < m_pageTitles.size(); ++i) {
            if (m_pageTitles.at(i).contains(tr("缓存与载入"))) {
                pageIdx = i;
                break;
            }
        }
        if (pageIdx >= 0)
            selectPage(pageIdx);
        QTimer::singleShot(500, this, [this, spec]() {
            QString outPath = qEnvironmentVariable("SOLEVIEW_PROBE_OUT");
            if (outPath.isEmpty())
                outPath = qEnvironmentVariable("QUIKVIEW_PROBE_OUT",
                                               QStringLiteral("Temp/perfbudget-probe.txt"));
            QFile::remove(outPath);
            const auto dump = [this, outPath](const QString &step) {
                MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
                const QSettings &s = Config::instance().settings();
                const MemoryBudgetLedger::Limits lim =
                    DecodeService::instance().ledger().limits();
                QFile f(outPath);
                if (!f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                    return;
                QTextStream ts(&f);
                const QString tierKey = QStringLiteral("config/imageproc/perf_budget");
                const QString cacheKey = QStringLiteral("config/imageproc/cache_size_mb");
                ts << "step=" << step
                   << " tier=" << (m_perfBudget ? m_perfBudget->currentData().toString()
                                                : QStringLiteral("(unbuilt)"))
                   << " cache=" << (m_cacheSize ? QString::number(m_cacheSize->value())
                                                : QStringLiteral("(unbuilt)"))
                   << " ini_tier=\"" << s.value(tierKey).toString() << "\""
                   << " ini_tier_present=" << (s.contains(tierKey) ? 1 : 0)
                   << " ini_cache=\"" << s.value(cacheKey).toString() << "\""
                   << " ini_cache_present=" << (s.contains(cacheKey) ? 1 : 0)
                   << " cfg_tier=" << Config::instance().perfBudgetTier()
                   << " cfg_cache=" << Config::instance().cacheSizeMb()
                   << " ledger_main_mb=" << (lim.mainCacheBytes / (1024 * 1024))
                   << " ledger_inflight_mb=" << (lim.inFlightBytes / (1024 * 1024));
                if (host)
                    ts << " runtime_cache="
                       << host->liveSettingValue(QStringLiteral("imageproc/cache_size_mb"))
                              .toString()
                       << " runtime_tier="
                       << host->liveSettingValue(QStringLiteral("imageproc/perf_budget"))
                              .toString();
                ts << "\n";
            };
            dump(QStringLiteral("initial"));
            for (const QString &raw : spec.split(u'+', Qt::SkipEmptyParts)) {
                const QString item = raw.trimmed();
                const int eq = item.indexOf(u'=');
                const QString op = eq < 0 ? item : item.left(eq).trimmed();
                const QString arg = eq < 0 ? QString() : item.mid(eq + 1).trimmed();
                if (op == QLatin1String("tier") && m_perfBudget) {
                    const int idx = m_perfBudget->findData(arg);
                    if (idx >= 0)
                        m_perfBudget->setCurrentIndex(idx);   // 真实链路：currentIndexChanged
                } else if (op == QLatin1String("cache") && m_cacheSize) {
                    bool ok = false;
                    const int mb = arg.toInt(&ok);
                    if (ok)
                        m_cacheSize->setValue(mb);   // 真实链路：valueChanged → applyCacheSizeLive
                } else if (op == QLatin1String("save")) {
                    // 走「保存设置」真实链路（accept）。必须放在最后一步：accept 会关窗并
                    // 因 WA_DeleteOnClose 销毁本对象，之后不能再 dump。
                    if (m_btnOk)
                        m_btnOk->click();
                    return;
                } else if (op == QLatin1String("close")) {
                    // 走「取消」真实链路（reject）：挡位与缓存大小必须一起回到进入设置时
                    // 的基线，不能留「档位保留、缓存回滚」的半状态。切档/改缓存都是
                    // 即时项，无待保存草稿时 reject 不弹确认框；关窗后仍然 dump。
                    reject();
                    dump(QStringLiteral("after-close"));
                    return;
                }
                dump(item);
            }
        });
    });
}

void SettingsDialog::probeImgProcApply(const QString &spec)
{
    const auto pageFor = [this](const QString &key) {
        if (key == QLatin1String("imageproc/pageturn_fx"))
            return tr("浏览");
        if (key == QLatin1String("imageproc/gif_transparent")
            || key == QLatin1String("imageproc/canvas_bg"))
            return tr("画面信息");
        if (key == QLatin1String("dock/style"))
            return tr("底栏与工具栏");
        // 拆页后原「图像处理」分两页：插值 / 强锐化在「渲染与画质」，
        // 预读 / 缓存 / 性能预算在「缓存与载入」。
        if (key == QLatin1String("imageproc/interpolate")
            || key == QLatin1String("imageproc/strong_sharpen"))
            return tr("渲染与画质");
        return tr("缓存与载入");
    };
    // 涉及的页先点开（延后构建页与用户点导航同一条路径）。
    QStringList pages;
    for (const QString &item : spec.split(u'+')) {
        const int eq = item.indexOf(u'=');
        if (eq < 0)
            continue;
        const QString p = pageFor(item.left(eq).trimmed());
        if (!pages.contains(p))
            pages << p;
    }
    for (const QString &p : pages) {
        for (QPushButton *b : findChildren<QPushButton *>(QStringLiteral("navItem"))) {
            if (b->text().contains(p)) {
                b->click();
                break;
            }
        }
    }
    for (const QString &item : spec.split(u'+')) {
        if (item.trimmed().isEmpty())
            continue;
        const int eq = item.indexOf(u'=');
        if (eq < 0)
            continue;
        const QString key = item.left(eq).trimmed();
        const QString want = item.mid(eq + 1).trimmed();
        bool acted = false;
        for (LiveCombo &lc : m_liveCombos) {
            if (lc.key != key)
                continue;
            const int idx = lc.combo->findData(want);
            if (idx >= 0 && lc.combo->currentIndex() != idx)
                lc.combo->setCurrentIndex(idx);   // 真实链路：currentIndexChanged
            acted = true;
            break;
        }
        if (!acted) {
            for (PillToggle *t : findChildren<PillToggle *>()) {
                if (t->property("cfgKey").toString() != key)
                    continue;
                const bool on = want == QLatin1String("on") || want == QLatin1String("1");
                if (t->isChecked() != on)
                    t->click();   // 真实链路：applyLiveCheck
                acted = true;
                break;
            }
        }
        probeImgProcDump(acted ? QStringLiteral("step:") + key + QStringLiteral("=") + want
                               : QStringLiteral("step-missing:") + item);
    }
}

void SettingsDialog::probeImgProcLive(const QString &spec, const QString &closeMode)
{
    // 失败注入会弹模态 warning：挂一个自动点掉它的定时器，否则后面 dump 出不来。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            mb->grab().save(QStringLiteral("Temp/imgproc-live-fail.png"));
            if (auto *ok = mb->button(QMessageBox::Ok))
                ok->click();
        }
    });
    autoOk->start();

    // 一条命令跑完整链路：切档 → 当屏 dump + 画布像素截图 → 按方式关窗 →
    // 关窗后再 dump（用主窗口指针，避开 WA_DeleteOnClose 把 this 销毁）。
    QObject *keepAlive = new QObject(qApp);   // 关窗后仍存活的上下文
    QPointer<MainWindow> host = qobject_cast<MainWindow *>(parentWidget());
    QPointer<QTimer> autoOkGuard(autoOk);
    QTimer::singleShot(400, this, [this, spec]() {
        QString probeOut = qEnvironmentVariable("SOLEVIEW_PROBE_OUT");
        if (probeOut.isEmpty())
            probeOut = qEnvironmentVariable("QUIKVIEW_PROBE_OUT",
                                            QStringLiteral("Temp/imgproc-live-probe.txt"));
        if (!QFile::exists(probeOut))
            probeImgProcDump(QStringLiteral("before-open"));
        if (!spec.isEmpty())
            probeImgProcApply(spec);
    });
    // 可选动作（翻页 / 旋转这类要看画面的场景）：SOLEVIEW_PROBE_ACTIONS=next,rotateright
    QTimer::singleShot(700, this, [this, host]() {
        QString acts = qEnvironmentVariable("SOLEVIEW_PROBE_ACTIONS");
        if (acts.isEmpty())
            acts = qEnvironmentVariable("QUIKVIEW_PROBE_ACTIONS");
        if (!host || acts.isEmpty())
            return;
        for (const QString &a : acts.split(u','))
            if (!a.trimmed().isEmpty())
                host->runSmokeCommand(a.trimmed());
    });
    QTimer::singleShot(1500, this, [this, closeMode, host, autoOk]() {
        probeImgProcDump(QStringLiteral("before-close"));
        QString shot = qEnvironmentVariable("SOLEVIEW_PROBE_SHOT");
        if (shot.isEmpty())
            shot = qEnvironmentVariable("QUIKVIEW_PROBE_SHOT");
        if (!shot.isEmpty())
            grab().save(shot);
        QString canvasShot = qEnvironmentVariable("SOLEVIEW_PROBE_CANVAS");
        if (canvasShot.isEmpty())
            canvasShot = qEnvironmentVariable("QUIKVIEW_PROBE_CANVAS");
        if (host && !canvasShot.isEmpty())
            host->grabCanvasTo(canvasShot);
        QString jsonOut = qEnvironmentVariable("SOLEVIEW_PROBE_JSON");
        if (jsonOut.isEmpty())
            jsonOut = qEnvironmentVariable("QUIKVIEW_PROBE_JSON");
        if (host && !jsonOut.isEmpty()) {
            QFile jf(jsonOut);
            if (jf.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                jf.write(QStringLiteral("%1\n").arg(host->imageProcLiveStateDump()).toUtf8());
        }
        if (closeMode == QLatin1String("cancel")) {
            for (QPushButton *b : findChildren<QPushButton *>())
                if (b->text() == tr("取消")) { b->click(); break; }
        } else if (closeMode == QLatin1String("esc")) {
            QKeyEvent ev(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(this, &ev);
        } else if (closeMode == QLatin1String("close")) {
            close();
        } else if (closeMode == QLatin1String("save")) {
            if (m_btnOk)
                m_btnOk->click();
        }
    });
    QTimer::singleShot(2400, keepAlive, [host, autoOkGuard, keepAlive]() {
        if (host) {
            QString outPath = qEnvironmentVariable("SOLEVIEW_PROBE_OUT");
            if (outPath.isEmpty())
                outPath = qEnvironmentVariable(
                    "QUIKVIEW_PROBE_OUT", QStringLiteral("Temp/imgproc-live-probe.txt"));
            QFile f(outPath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                QTextStream ts(&f);
                ts << "[after-close] " << host->imageProcLiveStateDump() << "\n";
            }
            QString jsonOut = qEnvironmentVariable("SOLEVIEW_PROBE_JSON");
            if (jsonOut.isEmpty())
                jsonOut = qEnvironmentVariable("QUIKVIEW_PROBE_JSON");
            if (!jsonOut.isEmpty()) {
                QFile jf(jsonOut);
                if (jf.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                    jf.write(QStringLiteral("%1 | after-close\n")
                                 .arg(host->imageProcLiveStateDump()).toUtf8());
            }
            QString afterShot = qEnvironmentVariable("SOLEVIEW_PROBE_CANVAS_AFTER");
            if (afterShot.isEmpty())
                afterShot = qEnvironmentVariable("QUIKVIEW_PROBE_CANVAS_AFTER");
            if (!afterShot.isEmpty())
                host->grabCanvasTo(afterShot);
        }
        if (autoOkGuard)
            autoOkGuard->stop();
        keepAlive->deleteLater();
    });
}

// —— 验收探针（--smoke setcfglive:<cfgKey>=on|off）——
// 只走真实控件点击链路（PillToggle::click → chkBind → applyLiveSetting → 写盘），
// 不直接改 QSettings，确保验的是「改开关即时生效」本身。
void SettingsDialog::probeCfgLive(const QString &spec)
{
    const int eq = spec.indexOf(u'=');
    const QString key = eq < 0 ? spec : spec.left(eq).trimmed();
    const QString want = eq >= 0 ? spec.mid(eq + 1).trimmed() : QString();
    QTimer::singleShot(400, this, [this, key, want]() {
        const auto navs = findChildren<QPushButton *>(QStringLiteral("navItem"));
        for (QPushButton *b : navs) {
            if (b->text().contains(tr("渲染与画质"))) {
                b->click();
                break;
            }
        }
        QTimer::singleShot(700, this, [this, key, want]() {
            const auto dump = [this, key](const char *tag) {
                Config &cfg = Config::instance();
                const QString out = QStringLiteral("[%1] key=%2 mode=%3 stored=%4 present=%5\n")
                    .arg(QString::fromLatin1(tag), key)
                    .arg(cfg.rotateSaveMode())
                    .arg(cfg.settings().value(QStringLiteral("config/rotate_save_mode"), 0).toInt())
                    .arg(cfg.settings().contains(QStringLiteral("config/rotate_save_mode")) ? QStringLiteral("1")
                                                                                            : QStringLiteral("0"));
                QFile f(QStringLiteral("Temp/cfg-live-probe.txt"));
                if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                    f.write(out.toUtf8());
            };
            QFile::remove(QStringLiteral("Temp/cfg-live-probe.txt"));
            dump("before");
            if (!want.isEmpty()) {
                for (QComboBox *cb : findChildren<QComboBox *>()) {
                    const int idx = cb->findData(want);
                    if (idx >= 0 && cb->currentIndex() != idx) {
                        cb->setCurrentIndex(idx);   // 真实 currentIndexChanged 链路
                        break;
                    }
                }
            }
            QTimer::singleShot(500, this, [this, dump]() {
                dump("after");
                grab().save(QStringLiteral("Temp/cfg-live-settings.png"));
            });
        });
    });
}

// —— 九页逐项即时化取证探针（--smoke cfgclick:<页名>|<key>=<值>+…）——
// 九页台账收口用：逐项按真实控件链路切换，落一行可核的「控件态 / ini 原始值 /
// present / 运行态 / 是否达到目标态」。开关与下拉统一走绑定表定位，不按文案猜。
void SettingsDialog::probeCfgClick(const QString &spec)
{
    const int bar = spec.indexOf(u'|');
    const QString page = bar < 0 ? QString() : spec.left(bar).trimmed();
    const QStringList items = (bar < 0 ? spec : spec.mid(bar + 1))
                                  .split(u'+', Qt::SkipEmptyParts);

    QTimer::singleShot(350, this, [this, page, items]() {
        if (!page.isEmpty()) {
            // 页名可写文案片段，也可写 0 起的页序号（自动化传中文参数在
            // Windows 命令行上容易踩编码，序号是最稳的定位方式）。
            bool isIndex = false;
            const int idx = page.toInt(&isIndex);
            if (isIndex && idx >= 0 && idx < m_pages.size()) {
                selectPage(idx);
            } else {
                const auto navs = findChildren<QPushButton *>(QStringLiteral("navItem"));
                for (QPushButton *b : navs) {
                    if (b->text().contains(page)) { b->click(); break; }
                }
            }
        }
        QTimer::singleShot(500, this, [this, page, items]() {
            MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
            QString out;
            QTextStream ts(&out);
            int okCount = 0;
            int missCount = 0;
            ts << "[page=" << (page.isEmpty() ? QStringLiteral("(current)") : page)
               << "] items=" << items.size() << "\n";
            for (const QString &raw : items) {
                const int eq = raw.indexOf(u'=');
                if (eq <= 0) {
                    ts << "item=" << raw << " ok=0 reason=bad-spec\n";
                    ++missCount;
                    continue;
                }
                const QString key = raw.left(eq).trimmed();
                const QString want = raw.mid(eq + 1).trimmed();
                QSettings &s = Config::instance().settings();
                const QString full = QStringLiteral("config/") + key;

                bool found = false;
                bool ok = false;
                QString uiState;
                for (const ChkBind &b : m_chkBinds) {
                    if (QString::fromLatin1(b.key) != key)
                        continue;
                    found = true;
                    const bool wantOn = want.compare(QLatin1String("on"), Qt::CaseInsensitive) == 0;
                    if (b.cb->isChecked() != wantOn && b.cb->isEnabled())
                        b.cb->click();   // 真实链路：chkBind → applyLiveCheck → 写盘
                    uiState = QStringLiteral("checked=%1")
                                  .arg(b.cb->isChecked() ? QStringLiteral("true")
                                                         : QStringLiteral("false"));
                    ok = b.cb->isChecked() == wantOn;
                    if (!b.cb->isEnabled())
                        uiState += QStringLiteral(" disabled=1");
                    break;
                }
                if (!found) {
                    for (const ComboBind &b : m_comboBinds) {
                        if (QString::fromLatin1(b.key) != key)
                            continue;
                        found = true;
                        int idx = -1;
                        for (int i = 0; i < b.combo->count(); ++i) {
                            if (b.combo->itemData(i, Qt::UserRole).toString() == want) {
                                idx = i;
                                break;
                            }
                        }
                        for (int i = 0; idx < 0 && i < b.combo->count(); ++i) {
                            if (b.combo->itemText(i) == want) {
                                idx = i;
                                break;
                            }
                        }
                        const int asIndex = want.toInt();
                        if (idx < 0 && asIndex >= 0 && asIndex < b.combo->count())
                            idx = asIndex;
                        if (idx >= 0 && b.combo->currentIndex() != idx)
                            b.combo->setCurrentIndex(idx);
                        uiState = QStringLiteral("idx=%1 data=\"%2\"")
                                      .arg(b.combo->currentIndex())
                                      .arg(b.combo->currentData().toString());
                        ok = idx >= 0 && b.combo->currentIndex() == idx;
                        break;
                    }
                }
                // 三类不挂在 m_chkBinds / m_comboBinds 上的行，按各自锚点补上：
                // 主题（独立成员下拉）、查看器右键菜单（appMenuId 属性）、
                // Windows 集成右键开关（accessibleName = "ctxmenu.<leaf>"）。
                if (!found && key == QLatin1String("theme") && m_themeCombo) {
                    found = true;
                    int idx = -1;
                    for (int i = 0; i < m_themeCombo->count(); ++i) {
                        if (m_themeCombo->itemData(i).toString() == want) { idx = i; break; }
                    }
                    if (idx < 0)
                        idx = want.toInt();
                    if (idx >= 0 && idx < m_themeCombo->count()
                        && m_themeCombo->currentIndex() != idx)
                        m_themeCombo->setCurrentIndex(idx);
                    uiState = QStringLiteral("idx=%1 data=\"%2\"")
                                  .arg(m_themeCombo->currentIndex())
                                  .arg(m_themeCombo->currentData().toString());
                    ok = idx >= 0 && m_themeCombo->currentIndex() == idx;
                }
                if (!found && key.startsWith(QLatin1String("appmenu/"))) {
                    const QString id = key.mid(8);
                    const bool wantOn = want.compare(QLatin1String("on"), Qt::CaseInsensitive) == 0;
                    for (PillToggle *t : findChildren<PillToggle *>()) {
                        if (t->property("appMenuId").toString() != id)
                            continue;
                        found = true;
                        if (t->isChecked() != wantOn && t->isEnabled())
                            t->click();   // 真实链路：appMenuId 绑定 → 写盘 + 预览刷新
                        uiState = QStringLiteral("checked=%1")
                                      .arg(t->isChecked() ? QStringLiteral("true")
                                                          : QStringLiteral("false"));
                        ok = t->isChecked() == wantOn;
                        if (!t->isEnabled())
                            uiState += QStringLiteral(" disabled=1");
                        break;
                    }
                }
                if (!found && key.startsWith(QLatin1String("ctxmenu/"))) {
                    const QString acc = QStringLiteral("ctxmenu.") + key.mid(8);
                    const bool wantOn = want.compare(QLatin1String("on"), Qt::CaseInsensitive) == 0;
                    for (PillToggle *t : findChildren<PillToggle *>()) {
                        if (t->accessibleName() != acc)
                            continue;
                        found = true;
                        if (t->isChecked() != wantOn && t->isEnabled())
                            t->click();   // 真实链路：壳扩展同键写入
                        uiState = QStringLiteral("checked=%1")
                                      .arg(t->isChecked() ? QStringLiteral("true")
                                                          : QStringLiteral("false"));
                        ok = t->isChecked() == wantOn;
                        if (!t->isEnabled())
                            uiState += QStringLiteral(" disabled=1");
                        break;
                    }
                }
                if (!found) {
                    ts << "item=" << key << " ok=0 reason=not-built-or-missing\n";
                    ++missCount;
                    continue;
                }
                const QVariant runtime = host ? host->liveSettingValue(key) : QVariant();
                ts << "item=" << key << " " << uiState << " want=" << want
                   << " stored=\"" << s.value(full).toString() << "\""
                   << " present=" << (s.contains(full) ? 1 : 0)
                   << " runtime="
                   << (runtime.isValid() ? QStringLiteral("\"") + runtime.toString()
                                                         + QStringLiteral("\"")
                                         : QStringLiteral("(n/a)"))
                   << " ok=" << (ok ? 1 : 0) << "\n";
                okCount += ok ? 1 : 0;
            }
            ts << "[after] ok=" << okCount << " missing=" << missCount << "\n";
            ts.flush();
            QFile f(QStringLiteral("Temp/cfgclick-probe.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                f.write(out.toUtf8());
            grab().save(QStringLiteral("Temp/cfgclick-settings.png"));
        });
    });
}

// —— 验收探针（--smoke switchprobe:<cfgKey>=on|off[:page]）——
// 2026-11-21 启动恢复单新增：与 setcfglive 同一条真实链路（PillToggle::click →
// chkBind → applyLiveSetting → 写盘），但 getter 与配置键由调用方给，不写死键。
// 通用页（page=0）先切页再点，保证量到的是用户看到的那一行。
void SettingsDialog::probeOneSwitch(const QString &key, bool want,
                                    const std::function<bool()> &getter,
                                    const QString &outFile)
{
    QTimer::singleShot(400, this, [this, key, want, getter, outFile]() {
        selectPage(0);   // 启动恢复开关在「通用」页
        QTimer::singleShot(600, this, [this, key, want, getter, outFile]() {
            QFile::remove(outFile);
            // dump 不绑 this：close() 后对话框会被 WA_DeleteOnClose 销毁，
            // 收尾那条「关窗不回滚」还要读配置真值。
            const auto dump = [key, getter, outFile, guard = QPointer<SettingsDialog>(this)]
                              (const char *tag) {
                PillToggle *t = nullptr;
                if (guard) {
                    for (PillToggle *cand : guard->findChildren<PillToggle *>()) {
                        if (cand->property("cfgKey").toString() == key) {
                            t = cand;
                            break;
                        }
                    }
                }
                QSettings &s = Config::instance().settings();
                QFile f(outFile);
                if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                    QTextStream ts(&f);
                    ts << '[' << tag << "] key=" << key
                       << " found=" << (t ? 1 : 0)
                       << " checked=" << ((t && t->isChecked()) ? "true" : "false")
                       << " getter=" << (getter() ? "true" : "false")
                       << " stored="
                       << (s.contains(key) ? s.value(key).toString() : QStringLiteral("<absent>"))
                       << " present=" << (s.contains(key) ? 1 : 0)
                       << '\n';
                }
            };
            dump("before");
            PillToggle *t = nullptr;
            for (PillToggle *cand : findChildren<PillToggle *>()) {
                if (cand->property("cfgKey").toString() == key) {
                    t = cand;
                    break;
                }
            }
            if (t && t->isChecked() != want) {
                t->click();   // 真实点击链路：PillToggle::click → 写盘
            }
            QTimer::singleShot(500, this, [this, dump]() {
                dump("after-click");
                grab().save(QStringLiteral("Temp/restore-switch-settings.png"));
                // 不点「保存设置」直接关：即时化语义下已写盘的值不应回滚
                close();
                QTimer::singleShot(400, qApp, [dump]() { dump("after-close-no-save"); });
            });
        });
    });
}

// —— 验收探针（--smoke keyreset）——
void SettingsDialog::probeResetDefaults()
{
    // footer「恢复默认」→「是否要初始化设置？」自动答「是」→ 回默认值；
    // 再按真实「确定」链路写盘并 accept（accept 不走快照回滚）。
    QTimer::singleShot(400, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (auto *yes = mb->button(QMessageBox::Yes))
                yes->click();
        }
    });
    if (m_btnReset)
        m_btnReset->click();
    onAccepted();
    accept();
}

void SettingsDialog::probeResetPage(int page)
{
    selectPage(page);
    QTimer::singleShot(400, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (auto *yes = mb->button(QMessageBox::Yes))
                yes->click();
        }
    });
    onResetPage();
}

// —— 验收探针（--smoke settingsgeo:<page>:<W>x<H>[:bottom][:fold]）——
// 最小窗口验收：先把窗口摆到指定尺寸，再切页，保证页面在紧凑档布局下重建/重排；
// 「:bottom」再加一步滚到页底，「:fold」点开「支持的格式」折叠体（Windows 集成页）。
void SettingsDialog::probePageAtSize(int page, int w, int h, bool toBottom,
                                     bool expandFormats)
{
    if (w > 0 && h > 0)
        resize(w, h);
    QTimer::singleShot(300, this, [this, page, toBottom, expandFormats]() {
        selectPage(page);
        if (expandFormats && m_formatsToggleBtn && m_formatsFoldBody
            && !m_formatsFoldBody->isVisible())
            m_formatsToggleBtn->click();
        if (!toBottom || !m_stack)
            return;
        QTimer::singleShot(250, this, [this]() {
            if (auto *sa = qobject_cast<QScrollArea *>(m_stack->currentWidget()))
                sa->verticalScrollBar()->setValue(sa->verticalScrollBar()->maximum());
        });
    });
}


// —— 验收探针（--smoke settingscombo，见 MainWindow::runSmokeCommand）——
void SettingsDialog::probeOpenCombo(int page, int index)
{
    selectPage(page);
    QTimer::singleShot(500, this, [this, index]() {
        QList<QComboBox *> combos;
        for (QComboBox *c : findChildren<QComboBox *>()) {
            if (c->isVisible()) {
                combos << c;
            }
        }
        // 清单落盘：索引是「可见下拉」的创建顺序，换顺序时应以这份清单为准
        if (QFile f(QStringLiteral("Temp/settings-combos.txt")); f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            for (int i = 0; i < combos.size(); ++i) {
                ts << i << ": current=\"" << combos.at(i)->currentText()
                   << "\" items=" << combos.at(i)->count() << "\n";
            }
        }
        if (index >= 0 && index < combos.size()) {
            combos.at(index)->showPopup();
        }
    });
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
    if (isMaximized())
        path.addRect(QRectF(rect()));
    else
        path.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 12, 12);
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
    // 6px 以内算边框（含四角），其余仍走客户区，标题栏拖动不受影响。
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
            constexpr int kEdge = 6;
            const bool left = local.x() < kEdge;
            const bool right = local.x() >= width() - kEdge;
            const bool top = local.y() < kEdge;
            const bool bottom = local.y() >= height() - kEdge;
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
        rollbackImgProcBaseline();      // 批次05：图像处理/外观五项同口径回滚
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
