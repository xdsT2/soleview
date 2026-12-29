#pragma once

#include <QFontMetrics>
#include <QHash>
#include <QMenu>
#include <QRect>

#include "UiStyle.h"

class QHelpEvent;
class QPainter;

// 应用内纯菜单（汉堡菜单 / 顶栏下拉 / 右键菜单的各级子菜单）的自绘层。
// ---------------------------------------------------------------------------
// #98 / #99 拆类（2026-12-09）：本类**完全不包含**顶部快捷区的任何概念
// （m_quick / 占位 QWidgetAction / ctxQuickMenu QSS），因此宽度口径可以无条件
// 对齐 Qt 原生布局：
//   - sizeHint() 宽度 = max(m_minWidth, 正文内容宽, QMenu::sizeHint().width())，
//     自绘窗口右缘永远不窄于 Qt 的 actionGeometry().right()（#99 子菜单贴合）；
//   - paintEvent() / actionToolTip() 的右边界一律取窗口真实右缘 rect().right()，
//     快捷键列右对齐后不会被裁成「Ctrl+…」（#98）。
// 带顶部快捷区的顶层右键菜单由子类 CtxMenu 单独负责，它自己覆写 sizeHint()
// 维持「1~5 格按内容口径、不继承 Qt 宽度」的既有约束。
//
// 只接管绘制与尺寸，导航/级联/快捷键/Esc 仍走 QMenu 原生行为：
//   - 行高 32px、菜单圆角 10px、行圆角 6px、分隔线上下各 4px（几何仍由
//     全局 QSS 的 QMenu 规则给出，绘制在 actionGeometry 的行矩形内完成）；
//   - 16px 线性图标（MenuIcons）+ 14px 标签 + 12px 右对齐快捷键列（最小 76px）；
//   - 勾选用勾、单选用实心圆点，画在快捷键列左侧的独立位置；
//   - 正文键盘选中与悬停共用行底色；
//   - 危险行（删除）：图标危险色、悬停低饱和危险底，文字保持中性；
//   - 禁用行灰色并跳过键盘导航（QMenu 原生已跳过）。
// 显示标签/图标/快捷键通过 QAction 动态属性给定，不改动动作本体文字，
// 因此同一 QAction 挂到其他菜单不受本设计影响。
class StyledMenu : public QMenu
{
    Q_OBJECT

public:
    // #115 2026-12-16 尺寸基线（Wave 2 在 MainWindow 组装菜单时使用；本类默认仍
    // 尊重显式 setMinWidth，避免破坏 #98/#99 的既有测试与调用）。
    static constexpr int kHamburgerMinWidth = UiStyle::apple::main::HamburgerMenuWidth;
    static constexpr int kHamburgerSubmenuMinWidth = 204;
    static constexpr int kMenuRadius = 13;

    enum class Presentation { ContextMenu, OriginalActions };
    explicit StyledMenu(QWidget *parent = nullptr,
                        Presentation presentation = Presentation::ContextMenu);
    void setActionIcon(const QAction *action, const char *iconId, const char *hintId = nullptr);
    void setActionLabel(const QAction *action, const QString &label);
    void setHintId(const QAction *action, const char *hintId);
    void setItemHint(const QAction *action, const QString &hint) { m_items[action].hint = hint; }
    QString itemHint(const QAction *action) const;
    QString displayLabel(const QAction *action) const;
    QString displayShortcut(const QAction *action) const;

    // QAction 动态属性键（组装方写入，paintEvent 读取）
    static constexpr const char *kIconProp     = "appmenu.icon";     // MenuIcons id
    static constexpr const char *kLabelProp    = "appmenu.label";    // 显示标签（覆盖 text 的 \t 前段）
    static constexpr const char *kShortcutProp = "appmenu.shortcut"; // 显示快捷键（覆盖 \t 后段/shortcut()）
    static constexpr const char *kDangerProp   = "appmenu.danger";   // 危险行
    static constexpr const char *kRadioProp    = "appmenu.radio";    // 单选（实心圆点）
    static constexpr const char *kLockProp     = "appmenu.lock";     // 标签后画固定锁（设置…）
    static constexpr const char *kIdProp       = "appmenu.id";       // MenuCatalog id（探针按 id 寻址）

    // 顶层最小宽（规格）；更宽按最长标签 + 快捷键列 / Qt 原生宽度扩。
    void setMinWidth(int w);

    QSize sizeHint() const override;

protected:
    bool event(QEvent *event) override;
    void showMenuTip(QHelpEvent *event, const QString &text, const QRect &area);
    void paintEvent(QPaintEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

    // 子类扩展点：非正文动作（CtxMenu 用它跳过顶部快捷区占位）。
    // 所有遍历 actions() 的位置（绘制/几何/sizeHint/键盘/tooltip）都必须尊重它。
    virtual bool isNonBodyAction(const QAction *action) const;
    bool hasShortcutColumn(const QList<QAction *> &actions) const;
    bool hasArrowColumn(const QList<QAction *> &actions) const;
    // 与 paintEvent 同口径复算行内列宽预算；返回需要提示的完整文本，未截断返回空串。
    QString actionToolTip(const QAction *action, const QRect &row,
                          bool shortcutCol, bool arrowCol,
                          const QFontMetrics &fmL, const QFontMetrics &fmS) const;
    // 正文最宽行所需宽度（含外框内边距）；与 paintEvent 的列预算同源。
    int contentWidth(const QList<QAction *> &actions, bool shortcutCol, bool arrowCol) const;
    // 末条动作行下沿（+1），高度底线用。
    int rowsBottom(const QList<QAction *> &actions) const;
    void paintBackground(QPainter &painter) const;
    void paintRows(QPainter &painter);
    void refreshToolTips();
    // 子类扩展样式（CtxMenu 的快捷区 item min-width）；与基类 padding/行高合并。
    void setStyleExtra(const QString &extra);
    int labelFontPx() const;
    int shortcutFontPx() const;
    int iconTextGapPx() const;
    static constexpr int kMenuPadX = 6;

    Presentation m_presentation;
    bool m_keyboardNavigation = false;
    struct ItemText {
        QString hint;
        QString icon;
        QString hintId;
        QString label;
    };
    QHash<const QAction *, ItemText> m_items;
    int m_minWidth = 0;
    QString m_baseQss;
    QString m_styleExtra;
};
