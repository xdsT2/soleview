#include "DockEditor.h"
#include "DockLabels.h"
#include "DockStyleCard.h"
#include "DockLayout.h"
#include "DockPalette.h"
#include "DockPreviewBar.h"
#include "WidgetTestEvents.h"

#include <QDir>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QToolButton>
#include <QTranslator>

#include <cstdio>

using namespace WidgetTest;

namespace {
int failures = 0;
#define CHECK(cond) \
    do { if (!(cond)) { std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); ++failures; } } while (0)

void checkLongLabels()
{
    DockStyleCard card;
    card.desc = QStringLiteral("A horizontal control strip along the bottom edge of the viewer with a longer track.");
    CHECK(card.hasHeightForWidth());
    CHECK(card.heightForWidth(160) > card.heightForWidth(400));

    class LongZoomLabel final : public QTranslator {
    public:
        bool isEmpty() const override { return false; }
        QString translate(const char *context, const char *source, const char *, int) const override
        {
            if (qstrcmp(context, "SettingsDialog") == 0 && qstrcmp(source, "适合 / 100%") == 0)
                return QStringLiteral("Fit to window / Original size (100%)");
            return {};
        }
    } translator;
    QApplication::installTranslator(&translator);
    DockEditor editor(nullptr);
    editor.setAttribute(Qt::WA_DontShowOnScreen);
    editor.resize(570, 900);
    editor.show();
    waitForEvents(35);
    const auto *preview = editor.preview();
    const QString key = QLatin1String(DockLayout::Key::ZoomValue);
    const int index = preview->state().order.indexOf(key);
    CHECK(index >= 0 && preview->cellRect(index).width()
          > QFontMetrics(UiStyle::font(10)).horizontalAdvance(dockKeyLabel(key)));

    auto *palette = editor.palette();
    QToolButton *tile = nullptr;
    for (auto *b : palette->findChildren<QToolButton *>()) {
        if (b->isVisible() && b->property("dockKey").toString() != DockLayout::Key::Separator) {
            tile = b;
            break;
        }
    }
    CHECK(tile);
    if (tile) {
        const auto order = editor.state().order;
        tile->setText("Show in File Explorer");
        for (int width : {560, 840, 560}) {
            editor.resize(width, 900);
            waitForEvents(35);
            CHECK(tile->width() >= tile->fontMetrics().horizontalAdvance(tile->text())
                                  + tile->iconSize().width() + 30);
            CHECK(palette->rect().contains(tile->geometry()));
            CHECK(editor.state().order == order);
        }
    }
    QApplication::removeTranslator(&translator);
}

void click(QWidget *widget, QPoint global)
{
    mouse(widget, QEvent::MouseButtonPress, global);
    mouse(widget, QEvent::MouseButtonRelease, global);
    QApplication::processEvents();
}

void capture(QWidget *widget, const QString &name)
{
    const QString dir = qEnvironmentVariable("SOLEVIEW_DOCK_EVIDENCE_DIR");
    if (!dir.isEmpty())
        CHECK(widget->grab().save(QDir(dir).filePath(name + ".png")));
}
} // namespace

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir tmp;
    if (!tmp.isValid())
        return 1;
    qputenv("SOLEVIEW_CONFIG_PATH", tmp.filePath("local.ini").toLocal8Bit());
    checkLongLabels();
    DockEditor editor(nullptr);
    editor.setAttribute(Qt::WA_DontShowOnScreen);
    editor.resize(735, editor.sizeHint().height());
    editor.show();
    editor.activateWindow();
    waitForEvents(30);

    auto *preview = editor.preview();
    auto *palette = editor.palette();
    auto *scroll = editor.findChild<QScrollArea *>("dockPreviewScroll");
    auto *remove = editor.findChild<QPushButton *>("dockSelRemove");
    auto *title = editor.findChild<QLabel *>("dockSelText");
    auto *copy = [&]() -> QToolButton * {
        for (auto *button : palette->findChildren<QToolButton *>()) {
            if (button->property("dockKey").toString() == "copy")
                return button;
        }
        return nullptr;
    }();
    if (!scroll || !remove || !title || !copy)
        return 2;
    for (auto *button : palette->findChildren<QToolButton *>()) {
        if (button->isVisible())
            CHECK(palette->rect().contains(button->geometry()));
    }
    int writes = 0;
    editor.apply = [&](const QStringList &) { ++writes; return true; };
    const auto order = [&]() { return editor.state().order; };
    const auto selected = [&]() { return order().value(editor.state().selected); };
    const auto cell = [&](int index) { return preview->mapToGlobal(preview->cellRect(index).center()); };
    const auto gap = [&](int index) {
        const auto r = preview->cellRect(index);
        return preview->mapToGlobal(QPoint(r.left() + 1, r.center().y()));
    };
    const auto dest = [&]() { return palette->mapToGlobal(palette->rect().center()); };
    const auto begin = [&](int index, QPoint target) {
        mouse(preview, QEvent::MouseButtonPress, cell(index));
        mouse(preview, QEvent::MouseMove, target);
    };
    const auto release = [&](QPoint target) {
        mouse(preview, QEvent::MouseButtonRelease, target);
        QApplication::processEvents();
    };

    CHECK(order() == DockLayout::defaultOrder());
    CHECK(editor.state().selected == -1 && !remove->isVisible());
    click(preview, cell(1));
    CHECK(selected() == "overview" && remove->isVisible());
    click(preview, cell(1));
    CHECK(editor.state().selected == -1 && !remove->isVisible());
    click(preview, cell(2));
    CHECK(selected() == "list" && writes == 0);

    // 5px 以下仍为点击。起拖后的取消、失去捕获和空白放下均不改变选择。
    begin(0, cell(0) + QPoint(3, 3));
    CHECK(!editor.findChild<QLabel *>("dockDragGhost"));
    mouse(preview, QEvent::MouseMove, gap(5));
    CHECK(preview->insertion() == 5);
    CHECK(editor.findChild<QLabel *>("dockDragGhost"));
    key(preview, Qt::Key_Escape);
    release(gap(5));
    CHECK(preview->insertion() == -1 && selected() == "list" && writes == 0);
    begin(0, dest());
    CHECK(palette->removing());
    QEvent ungrab(QEvent::UngrabMouse);
    QApplication::sendEvent(preview, &ungrab);
    release(dest());
    CHECK(!palette->removing() && selected() == "list" && writes == 0);
    begin(0, gap(2));
    release(title->mapToGlobal(title->rect().center()));
    CHECK(order() == DockLayout::defaultOrder() && selected() == "list" && writes == 0);

    // 松手帧重新命中。预览插线、选中栏、移除按钮指向同一对象。
    begin(0, gap(4));
    CHECK(preview->insertion() == 4);
    capture(&editor, "drag-insert");
    release(gap(6));
    CHECK(order().at(5) == "open" && editor.state().selected == 5 && writes == 1);
    CHECK(remove->isVisible() && title->text().contains(QStringLiteral("打开")));
    remove->click();
    CHECK(!order().contains("open") && order().first() == "overview" && writes == 2);
    CHECK(selected().isEmpty() && !remove->isVisible());

    // 按钮单击和拖动各只提交一次，可用区是唯一有效的移除落点。
    click(copy, copy->mapToGlobal(copy->rect().center()));
    CHECK(selected() == "copy" && order().indexOf("copy") + 1 == order().indexOf("pager"));
    CHECK(!copy->isVisible() && writes == 3);
    begin(order().indexOf("copy"), dest());
    CHECK(palette->removing() && preview->insertion() == -1);
    capture(&editor, "drag-remove");
    release(dest());
    CHECK(selected().isEmpty() && !order().contains("copy") && copy->isVisible() && writes == 4);
    mouse(copy, QEvent::MouseButtonPress, copy->mapToGlobal(copy->rect().center()));
    mouse(copy, QEvent::MouseMove, gap(0));
    CHECK(preview->insertion() == 0);
    mouse(copy, QEvent::MouseButtonRelease, gap(0));
    CHECK(order().first() == "copy" && selected() == "copy" && writes == 5);
    CHECK(preview->insertion() == -1 && !palette->removing());

    const int lock = order().size() - 1;
    begin(lock, gap(0));
    release(gap(0));
    begin(order().indexOf("pager"), dest());
    CHECK(!palette->removing());
    release(dest());
    CHECK(writes == 5 && order().last() == "lock" && order().contains("pager"));
    begin(0, cell(lock) + QPoint(8, 0));
    CHECK(preview->insertion() == lock);
    release(cell(lock) + QPoint(8, 0));
    CHECK(order().at(lock - 1) == "copy" && selected() == "copy" && writes == 6);

    const QStringList split{ "open", "sep", "list", "copy", "sep", "info", "pager", "lock" };
    editor.load(split);
    editor.setStyleKey(QStringLiteral("capsule"));
    CHECK(preview->styleKey() == "capsule");
    for (const int invalid : { 0, 4, 7 }) {
        begin(1, gap(invalid));
        CHECK(preview->insertion() == -1);
        release(gap(invalid));
        CHECK(order() == split && writes == 6);
    }
    begin(1, gap(6));
    release(gap(6));
    CHECK(editor.state().selected == 5 && selected() == "sep" && writes == 7);
    remove->click();
    CHECK(order().count("sep") == 1 && order().at(3) == "sep" && writes == 8);
    editor.load({ "open", "pager", "lock" });
    click(preview, cell(0));
    CHECK(!remove->isVisible());
    begin(0, dest());
    CHECK(!palette->removing());
    release(dest());
    CHECK(order().size() == 3 && writes == 8);

    // 键盘换位与删除、运行态拒绝回滚、撤销/重做，以及默认恢复。
    editor.load({});
    preview->setFocus();
    key(preview, Qt::Key_Home);
    key(preview, Qt::Key_Space);
    CHECK(selected() == "open");
    key(preview, Qt::Key_Right, Qt::ControlModifier);
    CHECK(selected() == "open" && order().at(1) == "open" && writes == 9);
    key(preview, Qt::Key_Delete);
    CHECK(!order().contains("open") && writes == 10);
    key(preview, Qt::Key_Z, Qt::ControlModifier);
    CHECK(order().at(1) == "open" && writes == 11);
    key(preview, Qt::Key_Y, Qt::ControlModifier);
    CHECK(!order().contains("open") && writes == 12);
    editor.apply = [](const QStringList &) { return false; };
    editor.resetOrder();
    CHECK(!order().contains("open"));
    editor.apply = {};
    editor.resetOrder();
    CHECK(order() == DockLayout::defaultOrder() && selected().isEmpty());

    // 长条在右缘持续滚动。Esc 停止滚动，屏外单元无法越过视口抢到落点。
    editor.resize(500, editor.height() + 40);
    editor.load(DockLayout::paletteOrder() << "pager" << "lock");
    waitForEvents(50);
    auto *bar = scroll->horizontalScrollBar();
    CHECK(bar->maximum() > 0);
    const QPoint right = scroll->viewport()->mapToGlobal(QPoint(scroll->viewport()->width() - 2, 20));
    begin(0, right);
    waitForEvents(125);
    CHECK(bar->value() > 0);
    key(preview, Qt::Key_Escape);
    const int offset = bar->value();
    waitForEvents(80);
    CHECK(bar->value() == offset && preview->insertion() == -1);
    release(right);
    const auto before = order();
    bar->setValue(0);
    begin(0, gap(order().size() - 2));
    CHECK(preview->insertion() == -1);
    release(gap(order().size() - 2));
    CHECK(order() == before);
    return failures ? 1 : 0;
}
