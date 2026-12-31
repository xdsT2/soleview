#pragma once

#include "DockEditor.h"
#include "DockPalette.h"
#include "DockPreviewBar.h"
#include "SettingsDialog.h"
#include "WidgetTestEvents.h"

#include <QAbstractButton>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTextStream>
#include <QWindow>

// 只向当前测试窗口发送事件。跨屏时读取 Qt 实际接管窗口的屏幕与 DPR。
// 鼠标拖动以 Esc 取消，测试不提交工具栏改动。
namespace SettingsNavigationChecks {

inline void run(SettingsDialog *dialog, DockEditor *editor, const QDir &dir)
{
    using namespace WidgetTest;
    QFile file(dir.filePath("navigation.txt"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream out(&file);
    const auto check = [&out](bool ok, const char *reason) {
        if (!ok)
            out << "FAIL " << reason << '\n';
    };
    auto *rail = dialog->findChild<QWidget *>("navRail");
    auto *search = dialog->findChild<QLineEdit *>("navSearch");
    auto *stack = dialog->findChild<QStackedWidget *>();
    const auto tabs = dialog->findChildren<QAbstractButton *>("navItem");
    if (!rail || !editor || !stack || !search || tabs.size() != 13) {
        out << "FAIL initial page registration\n";
        return;
    }
    const auto verifyRail = [&]() {
        check(rail->width() == 232, "rail width");
        for (const auto *tab : tabs) {
            check(tab->height() == 32, "navigation row height");
            check(tab->width() == tabs.front()->width(), "navigation row width");
        }
    };
    const QStringList names = { "general", "browse", "appearance", "dock", "picture",
        "render", "cache", "keyboard", "mouse", "rightclick", "windows", "extensions", "about" };
    const QSize original = dialog->size();
    dialog->resize(dialog->minimumSize());
    for (int i = 0; i < tabs.size(); ++i) {
        check(dialog->probePageIndex(names.at(i)) == i, "named page index");
        check(dialog->probePageIndex(QString::number(i)) == i, "numeric page index");
        tabs.at(i)->click();
        QApplication::processEvents();
        check(stack->currentIndex() == i && tabs.at(i)->isChecked(), "page activation");
        auto *page = qobject_cast<QScrollArea *>(stack->currentWidget());
        check(page && page->horizontalScrollBar()->maximum() == 0, "horizontal page overflow");
        verifyRail();
    }
    check(dialog->probePageIndex("image") == 5 && dialog->probePageIndex("assoc") == 10
          && dialog->probePageIndex("does-not-exist") == -1, "legacy alias or unknown name");
    const int dock = dialog->probePageIndex("dock");
    const int menu = dialog->probePageIndex("rightclick");
    if (dock < 0 || menu < 0)
        return;
    const auto gaps = rail->findChildren<QWidget *>("navGroupGap");
    check(gaps.size() == 4, "group gap count");
    search->setText(tabs.at(dock)->text());
    waitForEvents(50);
    check(!tabs.at(dock)->isHidden() && !tabs.at(dock)->text().isEmpty(), "page title search");
    if (tabs.front()->isHidden() && tabs.at(1)->isHidden())
        check(!gaps.isEmpty() && gaps.front()->isHidden(), "leading gap during search");
    search->clear();
    waitForEvents(40);
    for (auto *gap : gaps)
        check(!gap->isHidden(), "restore grouping after search");

    const bool proof = qEnvironmentVariableIsSet("SOLEVIEW_NAV_SHOTS");
    const auto shot = [&](const QString &name) {
        if (proof)
            check(dialog->grab().save(dir.filePath(name + ".png")), "capture failed");
    };
    tabs.at(menu)->click();
    auto arrows = dialog->findChildren<QAbstractButton *>("outlineChevron");
    auto *main = dialog->findChild<QAbstractButton *>("appMenuMainDrop");
    check(main && !arrows.isEmpty(), "missing outline");
    if (main)
        arrows.append(main);

    // 900 像素宽，依次展开「浏览与显示」「文件操作」。原问题会把整列开关推出视口。
    auto *outline = dialog->findChild<QScrollArea *>("appMenuScroll");
    auto *strip = dialog->findChild<QWidget *>("appMenuQuickStrip");
    const auto rowById = [dialog](const char *id) -> QWidget * {
        for (auto *r : dialog->findChildren<QWidget *>("appMenuRow")) {
            if (r->property("appMenuId") == QLatin1String(id))
                return r;
        }
        return nullptr;
    };
    if (!outline || !strip || !main) {
        check(false, "missing menu controls");
        return;
    }
    if (!main->isChecked())
        main->click();
    for (const char *id : {"group_browse", "group_file"}) {
        auto *row = rowById(id);
        auto *arrow = row ? row->findChild<QAbstractButton *>("outlineChevron") : nullptr;
        check(arrow != nullptr, "missing group chevron");
        if (arrow && !arrow->isChecked())
            arrow->click();
        waitForEvents(35);
        check(outline->widget()->width() == outline->viewport()->width(), "outline overflow");
        check(outline->horizontalScrollBar()->maximum() == 0, "clipped outline controls");
    }
    auto *live = rowById("view_live_play");
    auto *name = live ? live->findChild<QLabel *>("appMenuName") : nullptr;
    check(name && name->isVisible()
          && name->contentsRect().width() >= name->fontMetrics().horizontalAdvance(name->text())
          && name->heightForWidth(name->width()) < 2 * name->fontMetrics().lineSpacing(),
          "unnecessary line break on live photo");
    for (auto *button : outline->widget()->findChildren<QAbstractButton *>()) {
        if (!button->isVisible())
            continue;
        const int x = button->mapTo(outline->viewport(), QPoint()).x();
        check(x >= 0 && x + button->width() <= outline->viewport()->width(), "clipped outline button");
    }
    shot("expanded-narrow");

    // 可排序但不在顶栏候选池内的命令，拖入时须提示，取消后立即恢复。
    auto *exif = rowById("copy_exif");
    check(exif && exif->isVisible(), "missing EXIF command");
    if (exif && exif->isVisible()) {
        const auto denied = [strip]() {
            for (auto *label : strip->window()->findChildren<QLabel *>("appMenuQuickMeta")) {
                if (label->isVisible() && label->text() == SettingsDialog::tr("此项不能放入顶栏"))
                    return true;
            }
            return false;
        };
        outline->ensureWidgetVisible(exif);
        const auto target = strip->mapToGlobal(strip->rect().center());
        mouse(exif, QEvent::MouseButtonPress, exif->mapToGlobal(exif->rect().center()));
        mouse(exif, QEvent::MouseMove, target);
        check(denied(), "unavailable quick slot needs feedback");
        key(exif, Qt::Key_Escape);
        mouse(exif, QEvent::MouseButtonRelease, target);
        check(!denied(), "stale quick slot feedback");
    }

    for (auto *arrow : arrows) {
        if (arrow->isChecked())
            arrow->click();
    }
    waitForEvents(80);
    const auto visibleHeaders = [&]() {
        int count = 0;
        for (const auto *arrow : arrows)
            count += arrow->isVisible();
        return count;
    };
    check(visibleHeaders() == 4, "expected exactly four collapsed top-level rows");
    out << "pages=" << tabs.size() << " collapsed=" << visibleHeaders() << '\n';
    const auto screens = QGuiApplication::screens();
    for (int i = 0; i < screens.size(); ++i) {
        auto *screen = screens.at(i);
        const auto bounds = screen->availableGeometry();
        if (dialog->windowHandle())
            dialog->windowHandle()->setScreen(screen);
        const auto fit = [&](const QSize &size) {
            dialog->resize(size.boundedTo(bounds.size()).expandedTo(dialog->minimumSize()));
            dialog->move(bounds.center() - dialog->rect().center());
            waitForEvents(95);
            verifyRail();
        };
        tabs.at(menu)->click();
        fit(QSize(900, 660));
        check(dialog->screen() == screen, "selected screen");
        check(qAbs(dialog->devicePixelRatioF() - screen->devicePixelRatio()) < .01, "screen scale");
        for (auto *arrow : arrows)
            check(!arrow->isChecked(), "collapsed group reopened");
        const QString prefix = QStringLiteral("screen%1-").arg(i + 1);
        check(visibleHeaders() == 4, "wrong number of compact rows");
        shot(prefix + "collapsed");
        fit(QSize(1220, 896));
        check(visibleHeaders() == 4, "wrong number of expanded-window rows");
        shot(prefix + "wide");
        fit(original);
        for (auto *arrow : arrows)
            check(!arrow->isChecked(), "resize changed collapse state");
        tabs.at(dock)->click();
        waitForEvents(110);
        auto *preview = editor->preview();
        const QStringList before = preview->state().order;
        check(preview->isVisible() && before.size() > 3, "dock not ready");
        if (before.size() < 4)
            continue;
        const QPoint start = preview->mapToGlobal(preview->cellRect(0).center());
        const QPoint dest = preview->mapToGlobal(preview->cellRect(3).center());
        check(dialog->childAt(dialog->mapFromGlobal(start)) == preview, "press not on preview");
        check(dialog->childAt(dialog->mapFromGlobal(dest)) == preview, "target not on preview");
        mouse(preview, QEvent::MouseButtonPress, start);
        mouse(preview, QEvent::MouseMove, dest);
        waitForEvents(35);
        int insertion = preview->insertion();
        check(insertion >= 2, "no insertion marker");
        shot(prefix + "insert");
        key(preview, Qt::Key_Escape);
        mouse(preview, QEvent::MouseButtonRelease, dest);
        check(preview->state().order == before && preview->insertion() < 0, "cancel insertion");
        const QPoint remove = editor->palette()->mapToGlobal(QPoint(25, 24));
        check(editor->palette()->visibleRegion().contains(QPoint(25, 24)), "palette clipped");
        mouse(preview, QEvent::MouseButtonPress, start);
        mouse(preview, QEvent::MouseMove, remove);
        waitForEvents(35);
        check(editor->palette()->removing(), "missing removal feedback");
        shot(prefix + "remove");
        key(preview, Qt::Key_Escape);
        mouse(preview, QEvent::MouseButtonRelease, remove);
        check(preview->state().order == before && !editor->palette()->removing(), "cancel removal");
        out << "screen=" << i + 1 << " name=" << screen->name() << " dpr=" << dialog->devicePixelRatioF()
            << " rail=" << rail->width() << " row=" << tabs.front()->height() << " insert=" << insertion
            << " pos=" << dialog->x() << ',' << dialog->y() << " size=" << dialog->width()
            << 'x' << dialog->height() << '\n';
        out.flush();
    }
    out << "complete\n";
}

} // namespace SettingsNavigationChecks
