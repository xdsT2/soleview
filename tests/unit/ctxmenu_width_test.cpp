// #98 / #99 回归单测：拆类后 StyledMenu（纯菜单）与 CtxMenu（右键快捷菜单）的
// 宽度 / 右边界口径。
//
// 根因：自绘宽度与 Qt 原生布局口径不一致——旧代码在 sizeHint() 里一刀切禁用
// QMenu::sizeHint().width()（为了避免 1 格快捷区被 Qt 算成 508px 双倍宽），结果
// 连没有快捷区的汉堡菜单与二级子菜单也被压窄：
//   - paintEvent / actionToolTip 按 actionGeometry().right() 画快捷键列 → 越界被裁
//     成「Ctrl+…」（#98）；
//   - Qt 按 actionGeometry().right() 定位二级子菜单 → 与父菜单之间露出缝隙（#99）。
// 拆类后 StyledMenu 无条件以 Qt 宽度为下限，CtxMenu 只在 1~5 格时维持内容口径。
//
// 覆盖：
//   1) StyledMenu（汉堡菜单 / 二级子菜单，含 Ctrl+Shift+P / Ctrl+S 与子菜单项）：
//      sizeHint().width() >= QMenu::sizeHint().width()；每行 actionGeometry().right()
//      不越过 rect().right()；窗口被外部压窄时超长行挂完整文本 tooltip、未截断行不挂。
//   2) CtxMenu：0 格退回纯菜单口径（无残留占位/QSS），1 格不发生双倍宽膨胀，
//      4 / 5 格按快捷行撑宽且所有快捷格右缘不越过 rect().right()。
#include "CtxMenu.h"
#include "StyledMenu.h"
#include "UiStyle.h"

#include <QAction>
#include <QApplication>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScreen>
#include <QToolTip>
#include <QWidget>

#include <cstdio>

namespace {

int g_failures = 0;

void check(bool ok, const char *what)
{
    if (!ok) {
        ++g_failures;
        std::fprintf(stderr, "FAIL: %s\n", what);
    } else {
        std::printf("OK: %s\n", what);
    }
}

QAction *addRow(StyledMenu *menu, const QString &id, const QString &label,
                const QString &shortcut = QString())
{
    QAction *a = menu->addAction(QString());
    a->setProperty(StyledMenu::kIconProp, QLatin1String("info"));
    a->setProperty(StyledMenu::kLabelProp, label);
    a->setProperty(StyledMenu::kIdProp, id);
    if (!shortcut.isEmpty()) {
        a->setProperty(StyledMenu::kShortcutProp, shortcut);
    }
    return a;
}

bool allRowsWithinWindow(StyledMenu *menu, const char *what)
{
    bool ok = true;
    for (QAction *a : menu->actions()) {
        if (a->isSeparator() || CtxMenu::isQuickSpacer(a)) {
            continue;
        }
        const QRect g = menu->actionGeometry(a);
        if (!g.isValid()) {
            continue;
        }
        if (g.right() > menu->rect().right()) {
            std::fprintf(stderr, "  row %s right=%d window.right=%d\n",
                         qPrintable(a->property(StyledMenu::kIdProp).toString()),
                         g.right(), menu->rect().right());
            ok = false;
        }
    }
    check(ok, what);
    return ok;
}

// 汉堡菜单 + 二级子菜单同构（StyledMenu，OriginalActions 之外的 ContextMenu 口径）。

void runShortcutSpacingCase(QWidget *host)
{
    StyledMenu menu(host);
    menu.setMinWidth(120);
    auto *path = addRow(&menu, "copy_path", QStringLiteral("复制完整路径"), "Ctrl+Alt+Shift+C");
    menu.popup(host->mapToGlobal(QPoint(24, 24)));
    QApplication::processEvents();
    check(!menu.itemHint(path).isEmpty() && path->toolTip() == menu.itemHint(path),
          "long shortcut reserves its label gap and does not truncate Copy full path");
    menu.close();
}

class PaintCounter final : public QObject {
public:
    int paints = 0;
    bool eventFilter(QObject *, QEvent *event) override
    {
        if (event->type() == QEvent::Paint)
            ++paints;
        return false;
    }
};

void runKeyboardSubmenuCase(QWidget *host)
{
    StyledMenu menu(host);
    StyledMenu child(&menu);
    auto *parent = menu.addMenu(&child);
    parent->setProperty(StyledMenu::kLabelProp, QStringLiteral("More"));
    auto *first = addRow(&child, "image_info", "Info");
    addRow(&child, "locate_file", "Locate");
    menu.popup(host->mapToGlobal(QPoint(20, 20)));
    QApplication::processEvents();
    for (int key : {Qt::Key_Down, Qt::Key_Right}) {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QApplication::sendEvent(&menu, &press);
        QApplication::processEvents();
    }
    check(child.isVisible() && child.activeAction() == first, "keyboard opens submenu on first row");
    if (child.isVisible()) {
        const auto pixmap = child.grab();
        const QPoint sample(34, child.actionGeometry(first).center().y());
        check(pixmap.toImage().pixelColor(sample * pixmap.devicePixelRatio()) == UiStyle::feedback::hover(),
              "first keyboard selection in the child is visible before another keypress");
    }
    child.close();
    menu.close();
}

void runFeedbackCase(QWidget *host, UiStyle::Scheme scheme)
{
    UiStyle::setScheme(scheme);
    qApp->setStyleSheet(UiStyle::appQss());
    CtxMenu menu(host);
    auto *quick = new QAction(QStringLiteral("Open"), &menu);
    menu.setQuickActions({quick});
    auto *first = addRow(&menu, "image_info", "Info");
    auto *second = addRow(&menu, "locate_file", "Locate");
    auto *disabled = addRow(&menu, "copy_file", "Copy");
    disabled->setEnabled(false);
    const auto send = [&](QEvent::Type type, QPoint pos, Qt::MouseButtons buttons = {}) {
        const auto button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
        QMouseEvent event(type, pos, menu.mapToGlobal(pos), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(&menu, &event);
    };
    const auto sample = [&](QPoint point) {
        const auto pixmap = menu.grab();
        return pixmap.toImage().pixelColor(point * pixmap.devicePixelRatio());
    };
    const auto rowPoint = [&](QAction *row) {
        return QPoint(34, menu.actionGeometry(row).center().y());
    };
    const auto hover = UiStyle::feedback::hover();
    const auto press = UiStyle::feedback::press();
    check(hover.red() == hover.blue() && hover.red() == hover.green()
          && press.red() == press.blue() && press.red() == press.green()
          && hover != press && (UiStyle::isLight() ? press.lightness() < hover.lightness()
                                                   : press.lightness() > hover.lightness()),
          "neutral hover and distinct restrained press in either scheme");

    menu.popup(host->mapToGlobal(QPoint(20, 20)));
    QApplication::processEvents();
    const auto a = rowPoint(first), b = rowPoint(second);
    const auto base = sample(a);
    const QPoint boundary(75, menu.actionGeometry(second).top());
    send(QEvent::MouseMove, boundary - QPoint(0, 1));
    check(sample(a) == hover && sample(b) == base, "only upper row before shared edge");
    send(QEvent::MouseMove, boundary);
    check(menu.actionAt(boundary) == second && sample(a) == base && sample(b) == hover,
          "shared edge highlights only the row Qt would trigger");
    // 连续移动经过同一命令时不应逐次重绘，移入其他行仍须刷新。
    send(QEvent::MouseMove, b);
    QApplication::processEvents();
    PaintCounter counter;
    menu.installEventFilter(&counter);
    for (int i = 1; i <= 12; ++i) {
        send(QEvent::MouseMove, b + QPoint(i, 0));
        QApplication::processEvents();
    }
    check(counter.paints < 12, "repeated moves in one row do not each cause a repaint");
    counter.paints = 0;
    send(QEvent::MouseMove, rowPoint(disabled));
    QApplication::processEvents();
    menu.removeEventFilter(&counter);
    check(counter.paints > 0, "moving off the active row repaints the previous highlight");
    check(sample(b) == base && sample(rowPoint(disabled)) == base, "disabled row is not hot");
    menu.setActiveAction(first);
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QApplication::sendEvent(&menu, &down);
    check(sample(a) == base && sample(b) == hover, "keyboard focus replaces pointer selection");
    send(QEvent::MouseMove, a);
    check(sample(a) == hover && sample(b) == base, "pointer takes back a single highlight");
    const auto button = menu.quickButtonRect(0);
    const auto quickSample = QPoint(button.left() + 10, button.center().y());
    send(QEvent::MouseMove, button.center());
    check(sample(a) == base && sample(quickSample) == hover, "quick hover clears body");
    send(QEvent::MouseButtonPress, button.center(), Qt::LeftButton);
    check(sample(quickSample) == press, "quick press");
    int triggers = 0;
    QObject::connect(first, &QAction::triggered, &menu, [&] { ++triggers; });
    QObject::connect(quick, &QAction::triggered, &menu, [&] { ++triggers; });
    send(QEvent::MouseMove, a, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, a);
    check(triggers == 0 && sample(quickSample) == base && sample(a) == hover,
          "dragging out of quick cell cancels without leaving a second highlight");
    send(QEvent::MouseButtonPress, a, Qt::LeftButton);
    check(sample(a) == press && triggers == 0, "press has feedback without triggering");
    send(QEvent::MouseButtonRelease, a);
    check(triggers == 1, "release triggers once, without an animation delay");
    menu.hide();
    menu.popup(host->mapToGlobal(QPoint(20, 20)));
    QApplication::processEvents();
    check(sample(a) != press && sample(quickSample) != press, "reopen clears press");
    menu.close();
}

void runStyledMenuCase(QWidget *host)
{
    std::printf("\n=== StyledMenu (pure menu + submenu) ===\n");
    auto *menu = new StyledMenu(host);
    menu->setMinWidth(256);
    addRow(menu, QStringLiteral("saveas"), QStringLiteral("另存为…"), QStringLiteral("Ctrl+Shift+P"));
    addRow(menu, QStringLiteral("print"), QStringLiteral("打印预览…"), QStringLiteral("Ctrl+S"));
    addRow(menu, QStringLiteral("prefs"), QStringLiteral("设置…"), QStringLiteral("Ctrl+,"));
    addRow(menu, QStringLiteral("long"), QStringLiteral("这是一个比较长的菜单项用于验证省略与右边界"));
    QAction *subAction = addRow(menu, QStringLiteral("fileops"), QStringLiteral("文件操作"));
    auto *sub = new StyledMenu(menu);
    sub->setMinWidth(238);
    addRow(sub, QStringLiteral("open"), QStringLiteral("打开"), QStringLiteral("Enter"));
    addRow(sub, QStringLiteral("copy"), QStringLiteral("复制路径"), QStringLiteral("Ctrl+Shift+C"));
    subAction->setMenu(sub);
    UiStyle::polishMenu(menu);
    UiStyle::polishSubmenu(sub, /*rounded=*/true);

    menu->popup(host->mapToGlobal(QPoint(80, 80)));
    QApplication::processEvents();

    const int hintW = menu->sizeHint().width();
    const int qtHintW = menu->QMenu::sizeHint().width();
    std::printf("styled menu: hintW=%d qtHintW=%d windowW=%d\n", hintW, qtHintW, menu->width());
    check(hintW >= qtHintW, "StyledMenu 宽度不低于 Qt 口径（#98/#99 前提）");
    check(menu->width() >= qtHintW, "弹窗实际宽度不低于 Qt 口径");
    allRowsWithinWindow(menu, "StyledMenu 所有行 actionGeometry 不越过窗口右缘（#98）");

    const QRect subGeo = menu->actionGeometry(subAction);
    check(subGeo.right() <= menu->rect().right(),
          "带子菜单的父行右缘在窗口内（子菜单定位不越界，#99）");

    const int subHintW = sub->sizeHint().width();
    const int subQtHintW = sub->QMenu::sizeHint().width();
    std::printf("submenu: hintW=%d qtHintW=%d\n", subHintW, subQtHintW);
    check(subHintW >= subQtHintW, "二级子菜单宽度不低于 Qt 口径（#99）");

    menu->close();
    menu->deleteLater();
    QApplication::processEvents();
}

// 窗口被外部压窄（setMaximumWidth）时：超长行挂完整文本 tooltip，未截断行不挂。
void runTooltipCase(QWidget *host)
{
    std::printf("\n=== StyledMenu tooltip (narrow window) ===\n");
    auto *menu = new StyledMenu(host);
    menu->setMinWidth(120);
    const QString longLabel = QStringLiteral("这是一个非常非常长的菜单项标签用于强制省略号出现");
    QAction *longRow = addRow(menu, QStringLiteral("long"), longLabel);
    QAction *shortRow = addRow(menu, QStringLiteral("short"), QStringLiteral("打开"));
    UiStyle::polishMenu(menu);
    menu->setMaximumWidth(160);

    menu->popup(host->mapToGlobal(QPoint(60, 60)));
    QApplication::processEvents();

    std::printf("tooltip: long=%s short=%s\n",
                qPrintable(longRow->toolTip()), qPrintable(shortRow->toolTip()));
    check(longRow->toolTip() == longLabel, "超长行挂完整文本 tooltip");
    check(shortRow->toolTip().isEmpty(), "未截断行不挂 tooltip");
    allRowsWithinWindow(menu, "压窄窗口下行仍不越过窗口右缘");

    menu->close();
    menu->deleteLater();
    QApplication::processEvents();
}

// #105 回归：菜单里只要有一行带快捷键，旧口径就给每一行都加 ≥76px 快捷键列，
// 长文本行被白撑宽。无快捷键行不再让位后，混合菜单宽度应与「同一张菜单去掉
// 快捷键」一致（差值只允许来自 Qt 原生口径的几像素抖动）。
void runNoShortcutInflationCase(QWidget *host)
{
    std::printf("\n=== #105 no-shortcut row inflation ===\n");
    const QString longLabel = QStringLiteral("这是一个比较长的菜单项用于验证省略与右边界");
    auto build = [&](bool withShortcut) {
        auto *m = new StyledMenu(host);
        addRow(m, QStringLiteral("long"), longLabel);
        addRow(m, QStringLiteral("save"), QStringLiteral("保存"),
               withShortcut ? QStringLiteral("Ctrl+S") : QString());
        UiStyle::polishMenu(m);
        m->popup(host->mapToGlobal(QPoint(40, 40)));
        QApplication::processEvents();
        return m;
    };
    StyledMenu *withSc = build(true);
    StyledMenu *withoutSc = build(false);
    const int wWith = withSc->sizeHint().width();
    const int wWithout = withoutSc->sizeHint().width();
    std::printf("mixed: withShortcut=%d withoutShortcut=%d\n", wWith, wWithout);
    check(qAbs(wWith - wWithout) <= 4, "无快捷键行不再白留快捷键列（#105）");
    allRowsWithinWindow(withSc, "混合菜单所有行仍在窗口内（#98 不回退）");

    withSc->close();
    withoutSc->close();
    withSc->deleteLater();
    withoutSc->deleteLater();
    QApplication::processEvents();
}

QList<QAction *> makeQuick(CtxMenu *menu, int cells)
{
    QList<QAction *> quick;
    for (int i = 0; i < cells; ++i) {
        QAction *qa = new QAction(QStringLiteral("q%1").arg(i), menu);
        qa->setProperty(CtxMenu::kIconProp, QLatin1String("info"));
        qa->setProperty(CtxMenu::kQuickLabelProp, QStringLiteral("Q%1").arg(i));
        qa->setProperty(CtxMenu::kIdProp, QStringLiteral("quick%1").arg(i));
        quick.append(qa);
    }
    return quick;
}

// 顶层右键菜单：0 / 1 / 4 / 5 格快捷区的宽度口径与按钮右缘。
void runCtxMenuCase(QWidget *host, int cells)
{
    std::printf("\n=== CtxMenu quick cells: %d ===\n", cells);
    auto *menu = new CtxMenu(host);
    menu->setMinWidth(256);
    addRow(menu, QStringLiteral("open"), QStringLiteral("打开"), QStringLiteral("Ctrl+O"));
    addRow(menu, QStringLiteral("copy"), QStringLiteral("复制"), QStringLiteral("Ctrl+C"));
    menu->setQuickActions(makeQuick(menu, cells));
    UiStyle::polishMenu(menu);

    menu->popup(host->mapToGlobal(QPoint(120, 120)));
    QApplication::processEvents();

    const int w = menu->width();
    const int qtHintW = menu->QMenu::sizeHint().width();
    std::printf("ctx menu cells=%d windowW=%d qtHintW=%d\n", cells, w, qtHintW);
    check(w >= 245, "右键菜单宽度不小于 245px 原型基线");

    int spacerCount = 0;
    for (QAction *a : menu->actions()) {
        if (CtxMenu::isQuickSpacer(a)) {
            ++spacerCount;
        }
    }
    check(spacerCount == (cells > 0 ? 1 : 0), "快捷区占位数量正确（0 格不留占位）");

    for (int i = 0; i < cells; ++i) {
        const QRect r = menu->quickButtonRect(i);
        std::printf("  quick[%d] rect=(%d,%d %dx%d) windowW=%d\n", i, r.x(), r.y(),
                    r.width(), r.height(), w);
        check(!r.isNull() && r.left() >= 0 && r.right() <= menu->rect().right(),
              "快捷格右缘不越过窗口右缘");
    }
    if (cells) {
        const auto firstRect = menu->quickButtonRect(0);
        const auto lastRect = menu->quickButtonRect(cells - 1);
        check(firstRect.left() == 6 && w - 1 - lastRect.right() == firstRect.left(),
              "快捷区左右各留 6px，与正文悬停底色对齐");
        const auto screen = menu->screen()->availableGeometry();
        menu->quickActions().last()->setText(QStringLiteral("设置…"));
        menu->setItemHint(menu->quickActions().last(), QStringLiteral("调整看图、界面、快捷键和菜单等偏好"));
        for (bool rightEdge : {false, true}) {
            menu->move(rightEdge ? screen.right() - w : screen.left() + 1, screen.top() + 6);
            QApplication::processEvents();
            QHelpEvent hover(QEvent::ToolTip, lastRect.center(), menu->mapToGlobal(lastRect.center()));
            QApplication::sendEvent(menu, &hover);
            QApplication::processEvents();
            QRect tip;
            for (auto *win : QApplication::topLevelWidgets())
                if (win->windowType() == Qt::ToolTip && win->isVisible())
                    tip = win->frameGeometry();
            const auto frame = menu->frameGeometry();
            std::printf("  screen=%dx%d menu=(%d,%d %dx%d) tip=(%d,%d %dx%d)\n",
                        screen.width(), screen.height(), frame.x(), frame.y(), frame.width(),
                        frame.height(), tip.x(), tip.y(), tip.width(), tip.height());
            check(tip.isValid() && screen.contains(tip) && !tip.intersects(menu->frameGeometry()),
                  "靠屏幕边缘悬停末格时，说明完整可见且不挡菜单");
        }
    }
    allRowsWithinWindow(menu, "正文行不越过窗口右缘");

    // help 事件（tooltip 通道）不得因宽度口径改动崩溃。
    QAction *first = menu->actions().first();
    const QRect g = menu->actionGeometry(first);
    QHelpEvent help(QEvent::ToolTip, g.center(), menu->mapToGlobal(g.center()));
    QApplication::sendEvent(menu, &help);
    check(true, "悬停 help 事件正常处理");

    if (cells == 0) {
        // 0 格：完全退回纯菜单口径，宽度以 Qt 原生宽度为下限。
        check(menu->sizeHint().width() >= qtHintW, "0 格退回 StyledMenu 宽度口径");
    } else {
        // 清空快捷区后同一菜单回到纯正文口径：1 格不得改变宽度（历史回归：无条件
        // 并入 Qt 宽度会把 1 格菜单撑到 508px / 双倍宽）；4/5 格只按快捷行撑宽。
        menu->close();
        menu->setQuickActions({});
        menu->popup(host->mapToGlobal(QPoint(120, 120)));
        QApplication::processEvents();
        const int clearedW = menu->width();
        std::printf("  cleared quick area -> windowW=%d\n", clearedW);
        if (cells == 1) {
            check(w == clearedW, "1 格快捷区不改变菜单宽度（双倍宽膨胀回归）");
        } else {
            check(w >= clearedW && w < 2 * clearedW, "多格快捷区仅按快捷行撑宽，不发生双倍膨胀");
        }
    }

    menu->close();
    menu->deleteLater();
    QApplication::processEvents();
}

void runSharedHintCase(QWidget *host)
{
    QAction shared(QStringLiteral("另存为…(&S)"), host);
    shared.setToolTip(QStringLiteral("工具栏自己的提示"));
    StyledMenu fileMenu(host, StyledMenu::Presentation::OriginalActions);
    StyledMenu anotherMenu(host);
    fileMenu.addAction(&shared);
    anotherMenu.addAction(&shared);
    fileMenu.setHintId(&shared, "save_as");
    anotherMenu.setHintId(&shared, "copy_file");
    check(fileMenu.displayLabel(&shared) == QStringLiteral("另存为…"),
          "自绘汉堡菜单去掉助记符标记");
    check(!fileMenu.itemHint(&shared).isEmpty()
              && anotherMenu.itemHint(&shared) != fileMenu.itemHint(&shared),
          "复用 QAction 时各自菜单说明互不污染");
    fileMenu.popup(host->mapToGlobal(QPoint(30, 30)));
    QApplication::processEvents();
    const auto p = fileMenu.actionGeometry(&shared).center();
    QHelpEvent event(QEvent::ToolTip, p, fileMenu.mapToGlobal(p));
    QApplication::sendEvent(&fileMenu, &event);
    const auto lines = QToolTip::text().split(u'\n');
    check(lines.join(QString()) == fileMenu.itemHint(&shared), "悬停提示换行后仍完整匹配菜单专属文字");
    check(lines.size() == 1 || lines.constLast().size() > 1, "窄屏的另存为提示不把末字单独挤到下一行");
    check(QToolTip::text().contains(QStringLiteral("指定位置")), "另存为提示优先保留完整短语");
    check(shared.toolTip() == QStringLiteral("工具栏自己的提示"),
          "弹出或重排菜单不覆盖共用动作的原提示");
    fileMenu.close();
}

} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    qApp->setStyleSheet(UiStyle::appQss());
    QWidget host;
    host.resize(600, 400);
    host.show();

    runStyledMenuCase(&host);
    runTooltipCase(&host);
    runSharedHintCase(&host);
    runNoShortcutInflationCase(&host);
    runCtxMenuCase(&host, 0);
    runCtxMenuCase(&host, 1);
    runCtxMenuCase(&host, 4);
    runCtxMenuCase(&host, 5);
    runCtxMenuCase(&host, 6);
    runShortcutSpacingCase(&host);
    runKeyboardSubmenuCase(&host);
    runFeedbackCase(&host, UiStyle::Scheme::Light);
    runFeedbackCase(&host, UiStyle::Scheme::Dark);

    if (g_failures == 0) {
        std::printf("\nctxmenu-width.pure: PASS\n");
        return 0;
    }
    std::printf("\nctxmenu-width.pure: FAIL (%d)\n", g_failures);
    return 1;
}
