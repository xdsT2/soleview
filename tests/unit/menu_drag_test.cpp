// Qt 窗内事件回归。仅操作本进程创建的控件，不控制系统鼠标，不读写配置。
#include "AppMenuPreview.h"
#include "MenuOutlineWidgets.h"
#include "MenuQuickStrip.h"

#include "WidgetTestEvents.h"

#include <QHelpEvent>
#include <QPointer>
#include <QToolTip>
#include <QVBoxLayout>

#include <cstdio>

using namespace WidgetTest;

namespace {
int failures = 0;

void check(bool ok, const char *message)
{
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        ++failures;
    }
}

void checkPreview()
{
    QPointer<QWidget> popup;
    {
        AppMenuPreview preview;
        preview.setAttribute(Qt::WA_DontShowOnScreen);
        preview.resize(180, 240);
        AppMenuPreview::Row row;
        row.id = QStringLiteral("copy_path");
        row.label = QStringLiteral("Copy the full image path");
        row.shortcut = QStringLiteral("Ctrl+Alt+Shift+C");
        preview.setModel({row}, {});
        preview.show();
        QApplication::processEvents();
        popup = preview.findChild<QWidget *>(QStringLiteral("appMenuPreviewPopup"));
        check(popup && popup->isWindow(), "preview owns its floating submenu window");
        const QPoint pt = preview.probeRowRect(row.id).center();
        QHelpEvent help(QEvent::ToolTip, pt, preview.mapToGlobal(pt));
        QApplication::sendEvent(&preview, &help);
        check(QToolTip::text() == row.label, "a clipped preview command has a full label");
        QToolTip::hideText();
    }
    check(!popup, "closing preview releases the secondary window");
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    checkPreview();
    QWidget page;
    page.setAttribute(Qt::WA_DontShowOnScreen);
    MenuEditor::DragController drag(&page);
    MenuEditor::QuickSlotStrip strip(&page, &drag);
    strip.resize(500, 58);
    strip.setIds(AppMenu::defaultQuickActions(), -1);
    int picked = 0, removed = 0, moved = 0, removedIndex = -1;
    strip.onPick = [&](int) { ++picked; };
    strip.onRemove = [&](int index) { ++removed; removedIndex = index; };
    strip.onReorder = [&](int from, int to) {
        check(from == 0 && to == 4, "first quick item must be inserted at the end");
        auto next = strip.ids;
        next.move(from, to);
        strip.setIds(next, to);
        ++moved;
    };

    MenuEditor::OutlineScroll scroll(&page);
    scroll.setGeometry(0, 60, 500, 170);
    auto *body = new QWidget;
    auto *layout = new QVBoxLayout(body);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    const auto order = AppMenu::parseLayout({}, {});
    QVector<MenuEditor::OutlineRowWidget *> rows;
    for (const auto *node : AppMenu::sortedChildren("main", order)) {
        auto *row = new MenuEditor::OutlineRowWidget(false, body, &drag);
        row->setProperty("appMenuId", QString::fromLatin1(node->id));
        row->setFixedHeight(40);
        row->setDragEnabled(true);
        row->setDropEnabled(true);
        rows.append(row);
        layout->addWidget(row);
    }
    if (rows.size() < 8)
        return 2;
    scroll.setWidget(body);
    scroll.currentLayout = [&]() -> const AppMenu::Layout & { return order; };
    scroll.rowWidgetAt = [&](QPoint point) -> MenuEditor::OutlineRowWidget * {
        for (auto *row : rows)
            if (row->rect().contains(row->mapFrom(scroll.viewport(), point)))
                return row;
        return nullptr;
    };
    int drops = 0;
    std::optional<AppMenu::Layout> result;
    drag.hover = [&](const auto &item, QPoint p) {
        strip.hover(item, p);
        scroll.hover(item, p);
    };
    drag.clear = [&]() { strip.clearDrag(); scroll.clear(); };
    drag.drop = [&](const auto &item, QPoint p) {
        ++drops;
        if (strip.rect().contains(strip.mapFromGlobal(p)))
            strip.release(item, p);
        else
            result = scroll.release(item, p);
    };
    page.resize(520, 250);
    page.show();
    QApplication::processEvents();
    const auto ghost = [&]() {
        for (auto *label : page.findChildren<QLabel *>("appMenuDragGhost"))
            if (label->isVisible())
                return true;
        return false;
    };

    const QPoint first = strip.mapToGlobal(QPoint(45, 30));
    const QPoint last = strip.mapToGlobal(QPoint(480, 30));
    mouse(&strip, QEvent::MouseButtonPress, first);
    mouse(&strip, QEvent::MouseMove, first + QPoint(4, 0));
    check(!ghost(), "four pixels are still a click");
    mouse(&strip, QEvent::MouseButtonRelease, first);
    check(picked == 1 && !drops, "short click opens the picker exactly once");
    mouse(&strip, QEvent::MouseButtonPress, first);
    key(&strip, Qt::Key_Escape);
    mouse(&strip, QEvent::MouseButtonRelease, first);
    check(picked == 1 && !drops, "escape before threshold cancels the click");

    mouse(&strip, QEvent::MouseButtonPress, first);
    mouse(&strip, QEvent::MouseMove, first + QPoint(3, 4));
    check(ghost(), "five pixels start a drag");
    key(&strip, Qt::Key_Delete);
    key(&strip, Qt::Key_Escape);
    mouse(&strip, QEvent::MouseButtonRelease, last);
    check(!removed && !drops && !ghost(), "delete during a drag cannot bypass escape");

    for (auto type : {QEvent::UngrabMouse, QEvent::WindowDeactivate}) {
        mouse(&strip, QEvent::MouseButtonPress, first);
        mouse(&strip, QEvent::MouseMove, last);
        QEvent e(type);
        QApplication::sendEvent(type == QEvent::UngrabMouse ? static_cast<QWidget *>(&strip) : &page, &e);
        mouse(&strip, QEvent::MouseButtonRelease, last);
        check(!ghost() && !drops && picked == 1, "lost capture cancels the gesture");
    }
    mouse(&strip, QEvent::MouseButtonPress, first);
    mouse(&strip, QEvent::MouseMove, last);
    mouse(&strip, QEvent::MouseMove, first);
    mouse(&strip, QEvent::MouseMove, last);
    // 在最后一格的 × 上松手，鼠标不再移动。此时旧格不能残留悬停状态。
    const QPoint removeLast = strip.mapToGlobal(QPoint(485, 15));
    mouse(&strip, QEvent::MouseButtonRelease, removeLast);
    check(drops == 1 && moved == 1 && !ghost(), "fast reversal commits once at release");
    check(removed == 0 && picked == 1, "a drop over the remove button only reorders");
    mouse(&strip, QEvent::MouseButtonPress, removeLast);
    mouse(&strip, QEvent::MouseButtonRelease, removeLast);
    check(removed == 1 && removedIndex == 4 && picked == 1,
          "the removal affordance follows the release point without an extra mouse move");

    // 指针不动，滚动一行；提示必须移到新目标，释放使用相同的目标。
    auto *source = rows.first();
    const QPoint origin = source->mapToGlobal(QPoint(12, 18));
    const QPoint target = scroll.viewport()->mapToGlobal(QPoint(190, 90));
    const auto hint = [&](int i) { return rows.at(i)->property("menuDropHint").toInt(); };
    mouse(source, QEvent::MouseButtonPress, origin);
    mouse(source, QEvent::MouseMove, target);
    check(hint(2) == 1, "initial insertion line is before row 2");
    auto *bar = scroll.verticalScrollBar();
    bar->setValue(40);
    check(!hint(2) && hint(3) == 1, "scroll updates the insertion line without a mouse move");
    mouse(source, QEvent::MouseButtonRelease, target);
    check(drops == 2 && result && !hint(3)
              && result->order.indexOf(QLatin1String("open_image")) + 1
                 == result->order.indexOf(rows[3]->property("appMenuId").toString()),
          "release agrees with the new insertion line");
    check(!source->graphicsEffect(), "source opacity restored on release");

    bar->setValue(0);
    mouse(source, QEvent::MouseButtonPress, origin);
    const QPoint bottom = scroll.viewport()->mapToGlobal(QPoint(150, scroll.viewport()->height() - 2));
    mouse(source, QEvent::MouseMove, bottom);
    waitForEvents(150);
    const int down = bar->value();
    check(down > 0, "holding the pointer near the bottom scrolls");
    mouse(source, QEvent::MouseMove, scroll.viewport()->mapToGlobal(QPoint(150, 2)));
    waitForEvents(100);
    check(bar->value() < down, "moving to the top reverses auto-scroll");
    mouse(source, QEvent::MouseMove, bottom);
    key(source, Qt::Key_Escape);
    const int stop = bar->value();
    waitForEvents(80);
    mouse(source, QEvent::MouseButtonRelease, bottom);
    check(drops == 2 && stop == bar->value() && !ghost() && !source->graphicsEffect(),
          "escape stops the timer and restores the source");
    bar->setValue(bar->maximum() / 2);
    const int middle = bar->value();
    const QPoint visible = scroll.viewport()->mapToGlobal(QPoint(80, 78));
    auto *middleRow = scroll.rowWidgetAt(QPoint(80, 78));
    if (!middleRow)
        return 2;
    mouse(middleRow, QEvent::MouseButtonPress, visible);
    mouse(middleRow, QEvent::MouseMove, scroll.viewport()->mapToGlobal(QPoint(80, 0)));
    waitForEvents(70);
    const int up = bar->value();
    key(middleRow, Qt::Key_Escape);
    waitForEvents(60);
    mouse(middleRow, QEvent::MouseButtonRelease, visible);
    check(up < middle && up == bar->value() && drops == 2 && !ghost(),
          "escape during upward auto-scroll leaves the position fixed");
    const int removedBeforeKey = removed;
    key(&strip, Qt::Key_Delete);
    check(removed == removedBeforeKey + 1, "normal keyboard handling resumes after drag");
    return failures ? 1 : 0;
}
