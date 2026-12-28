#include "SettingsStyle.h"
#include "UiStyle.h"

namespace {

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

} // namespace

QString SettingsStyle::sheet()
{
    return UiStyle::dialogQss() + withColorTokens(QStringLiteral(R"(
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
/* 行高由 setFixedHeight(NavItemButton::RowHeight) 独占：这里不能再写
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
/* #124：功能整体禁用（如 Beta 通道未注册壳扩展时的 Windows 集成开关行）时，
   禁止悬停再提亮出一块突兀的矩形底色，首行与下方行视觉保持统一。 */
QWidget#settingRow[ctrlUsable="false"],
QWidget#settingRow[ctrlUsable="false"]:hover { background: transparent; }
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


/* 保存按钮在冲突时禁用：中性底 + 压暗文字，不保留强调描边 */
QPushButton#btnPrimary:disabled { color: @GenDisabled@; border-color: @GenCtrlLine@;
    background: @GenCtrlBg@; }

/* ===== 关于页链接行（2026-11-22）========================================
   链接按钮的样式写在控件内联（取值 UiStyle::fluent::link() / focus()），
   这里不留 #linkBtn 规则：懒构建页上窗口级 QSS 命中不到该按钮的文字色与
   底色（2026-11-22 实测只压掉边框），两处各写一份只会互相打架。 */
)"));
}
