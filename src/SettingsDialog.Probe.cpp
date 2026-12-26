// SettingsDialog 的验收/探针实现（从 SettingsDialog.cpp 原样搬出，纯移动）。
// 这些函数只服务 --smoke / 离屏验收，不属于设置页的正常业务路径；
// 搬出后 SettingsDialog.cpp 只保留页面构建与运行时逻辑。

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

// probeAppMenuWindow（--smoke appmenushot:<out>[:<W>x<H>]）：切到「查看器右键
// 菜单」页，可选改窗口尺寸，再抓整个设置窗（侧栏 + 页头 + 大纲 + 页脚）。
void SettingsDialog::probeAppMenuWindow(const QString &out, int w, int h, const QString &scrollTo,
                                       const QString &steps)
{
    QTimer::singleShot(350, this, [this, out, w, h, scrollTo, steps]() {
        selectPage(m_appMenuPageIndex);
        if (w > 0 && h > 0) {
            resize(w, h);
        }
        QTimer::singleShot(600, this, [this, out, scrollTo, steps]() {
            auto *sc = qobject_cast<QScrollArea *>(m_appMenuOutline);
            // 行控件在「恢复默认菜单」等布局提交后会重建，探针不能缓存旧指针。
            auto rowsNow = [this]() {
                return m_appMenuPage->findChildren<QWidget *>(QStringLiteral("appMenuRow"));
            };
            auto rowById = [&rowsNow](const QString &id) -> QWidget * {
                for (QWidget *row : rowsNow()) {
                    if (row->property("appMenuId").toString() == id)
                        return row;
                }
                return nullptr;
            };
            auto *find = m_appMenuPage->findChild<QLineEdit *>(QStringLiteral("appMenuFind"));
            QStringList states;
            auto snapshot = [&, this](const QString &label) {
                const auto rows = rowsNow();
                const int top = sc->verticalScrollBar()->value();
                const QWidget *focus = QApplication::focusWidget();
                QString focused;
                QString anchor;
                for (QWidget *row : rows) {
                    if (row->isVisible() && anchor.isEmpty() && row->y() + row->height() > top) {
                        anchor = QStringLiteral("%1@%2")
                            .arg(row->property("appMenuId").toString()).arg(row->y() - top);
                    }
                    if (focus && (focus == row || row->isAncestorOf(focus))) {
                        focused = row->property("appMenuId").toString();
                        if (qobject_cast<const PillToggle *>(focus))
                            focused += QStringLiteral(".switch");
                        else if (focus->objectName() == QLatin1String("outlineChevron"))
                            focused += QStringLiteral(".chevron");
                    }
                }
                states << QStringLiteral("%1 size=%2x%3 scroll=%4 anchor=%5 focus=%6 search=%7 query=%8")
                              .arg(label).arg(width()).arg(height()).arg(top).arg(anchor, focused)
                              .arg(find->hasFocus() ? 1 : 0).arg(find->text());
                states << QStringLiteral("  tableWidth=%1 navWidth=%2")
                              .arg(sc->parentWidget()->width()).arg(m_navRail->width());
                QStringList positions;
                bool fits = true;
                int bottom = -1;
                for (auto *button : m_tabs) {
                    if (!button->isVisible())
                        continue;
                    const QRect rect = button->geometry();
                    fits = fits && m_navRail->rect().contains(rect) && rect.top() > bottom;
                    bottom = rect.bottom();
                    positions << QStringLiteral("%1,%2,%3,%4").arg(rect.x()).arg(rect.y())
                                     .arg(rect.width()).arg(rect.height());
                }
                auto *mainDrop = m_appMenuPage->findChild<QAbstractButton *>(QStringLiteral("appMenuMainDrop"));
                QStringList panels;
                const auto sectionRect = [&panels](QWidget *header) {
                    if (header && !header->isHidden()) {
                        panels << QStringLiteral("%1,%2,%3,%4")
                                      .arg(header->x()).arg(header->y())
                                      .arg(header->width()).arg(header->height());
                    }
                };
                sectionRect(mainDrop);
                for (const auto &id : {"group_browse", "group_image", "group_file"})
                    sectionRect(rowById(QString::fromLatin1(id)));
                states << QStringLiteral("  %1.headers=%2").arg(label, panels.join(u'|'));
                auto *quickCard = m_appMenuPage->findChild<QFrame *>(QStringLiteral("appMenuQuickCard"));
                if (quickCard && find && sc) {
                    states << QStringLiteral("  %1.pinned=%2/%3/%4/%5/%6").arg(label)
                                  .arg(find->mapTo(this, QPoint()).y()).arg(find->height())
                                  .arg(quickCard->mapTo(this, QPoint()).y()).arg(quickCard->height())
                                  .arg(sc->mapTo(this, QPoint()).y());
                }
                const auto rowVisible = [&rowById](const QString &id) {
                    auto *row = rowById(id);
                    return row && !row->isHidden();
                };
                states << QStringLiteral("  %1.nav=%2/%3/%4/%5").arg(label)
                              .arg(m_navRail->width()).arg(positions.size()).arg(fits)
                              .arg(positions.join(u'|'));
                states << QStringLiteral("  %1.fold=%2/%3/%4/%5").arg(label)
                              .arg(mainDrop && mainDrop->isChecked()).arg(rowVisible(QStringLiteral("select_image")))
                              .arg(rowVisible(QStringLiteral("parent_sort"))).arg(rowVisible(QStringLiteral("sort_name")));
                if (auto *pv = qobject_cast<AppMenuPreview *>(m_appMenuPreview)) {
                    for (const QString &container : {QStringLiteral("quick"), QStringLiteral("main"),
                                                     QStringLiteral("group_file")}) {
                        states << QStringLiteral("  %1.preview.%2=%3").arg(
                            label, container, pv->probeItems(container).join(u','));
                    }
                }
                for (QWidget *row : rows) {
                    if (!row->isVisible())
                        continue;
                    auto *chev = row->findChild<QAbstractButton *>(QStringLiteral("outlineChevron"));
                    auto *toggle = row->findChild<PillToggle *>();
                    states << QStringLiteral("  %1 y=%2 h=%3 expanded=%4 switch=%5 enabled=%6 %7")
                                  .arg(row->property("appMenuId").toString()).arg(row->y()).arg(row->height())
                                  .arg(chev ? int(chev->isChecked()) : -1)
                                  .arg(toggle ? int(toggle->isChecked()) : -1)
                                  .arg(toggle ? int(toggle->isEnabled()) : -1)
                                  .arg(row->accessibleDescription());
                }
            };
            // drag=来源:目标:before|after|cancel。逗号由 --smoke 用于分隔命令。
            // 所有鼠标事件都送到按下的控件，
            // 让页面自己的拖动逻辑按全局坐标命中目标。释放后行控件可能已重建。
            bool capturedDrag = false;
            auto drag = [&](const QString &step) {
                const QStringList args = step.mid(5).split(u':');
                const QString mode = args.value(2);
                const auto &cfg = Config::instance();
                const int count = int(cfg.appMenuQuickActions().size());
                const int cells = qMin(count + 1, cfg.appMenuQuickMax());
                auto endpoint = [&](const QString &id, QPoint &pos, bool from) -> QWidget * {
                    const int quarter = from ? 2 : (mode == QLatin1String("after") ? 3 : 1);
                    if (id.startsWith(QLatin1String("quick"))) {
                        auto *strip = m_appMenuPage->findChild<QWidget *>(QStringLiteral("appMenuQuickStrip"));
                        bool ok = false;
                        const int index = id.mid(5).toInt(&ok);
                        if (!strip || !ok || index < 0 || index >= (from ? count : cells))
                            return nullptr;
                        pos = QPoint(strip->width() * (4 * index + quarter) / (4 * cells),
                                     strip->height() / 2);
                        return strip;
                    }
                    QWidget *row = id == QLatin1String("main")
                        ? m_appMenuPage->findChild<QWidget *>(QStringLiteral("appMenuMainDrop"))
                        : rowById(id);
                    if (row)
                        pos = QPoint(from ? 12 : row->width() / 2, row->height() * quarter / 4);
                    return row;
                };
                QPoint start, end;
                QPointer<QWidget> src = endpoint(args.value(0), start, true);
                QPointer<QWidget> dst = endpoint(args.value(1), end, false);
                if (args.size() != 3 || !src || !dst || !src->isVisible() || !dst->isVisible()
                    || args.first() == QLatin1String("main")
                    || (mode != QLatin1String("before") && mode != QLatin1String("after")
                        && mode != QLatin1String("cancel"))) {
                    states << step + QStringLiteral(" error=invalid-or-hidden");
                    return;
                }
                auto layoutState = [&cfg]() {
                    return QStringLiteral("order=%1 parents=%2 quick=%3")
                        .arg(cfg.appMenuLayoutOrder(), cfg.appMenuLayoutParent(),
                             cfg.appMenuQuickActions().join(u','));
                };
                const QString before = layoutState();
                auto mouse = [&src](QEvent::Type type, const QPoint &global) {
                    if (!src)
                        return;
                    QMouseEvent event(type, src->mapFromGlobal(global), global,
                                      type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton,
                                      Qt::NoModifier);
                    QApplication::sendEvent(src, &event);
                };
                if (sc && sc->widget()->isAncestorOf(src))
                    sc->ensureWidgetVisible(src, 0, 8);
                const QPoint origin = src->mapToGlobal(start);
                mouse(QEvent::MouseButtonPress, origin);
                mouse(QEvent::MouseMove, origin + QPoint(QApplication::startDragDistance() + 2, 0));
                if (sc && sc->widget()->isAncestorOf(dst))
                    sc->ensureWidgetVisible(dst, 0, 8);
                const QPoint drop = dst->mapToGlobal(end);
                mouse(QEvent::MouseMove, drop);
                const auto ghosts = findChildren<QWidget *>(QStringLiteral("appMenuDragGhost"));
                const bool ghost = std::any_of(ghosts.cbegin(), ghosts.cend(),
                                               [](QWidget *w) { return w->isVisible(); });
                QString feedback = QStringLiteral("%1 ghost=%2").arg(step).arg(int(ghost));
                if (args.at(1) == QLatin1String("main"))
                    feedback += QStringLiteral(" dropActive=%1").arg(int(dst->property("dropActive").toBool()));
                else if (!args.at(1).startsWith(QLatin1String("quick")))
                    feedback += QStringLiteral(" hint=%1").arg(dst->property("menuDropHint").toInt());
                states << feedback;
                if (!capturedDrag)
                    capturedDrag = grab().save(out + QStringLiteral(".drag.png"));
                if (src && mode == QLatin1String("cancel")) {
                    QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                    QApplication::sendEvent(src, &esc);
                }
                mouse(QEvent::MouseButtonRelease, drop);
                QApplication::processEvents();
                const QString after = layoutState();
                states << QStringLiteral("%1 changed=%2 %3").arg(step).arg(int(before != after)).arg(after);
            };
            if (!steps.isEmpty()) {
                for (const QString &step : steps.split(QLatin1Char(';'))) {
                    QApplication::processEvents();
                    if (step.startsWith(QLatin1String("find="))) {
                        find->setFocus(Qt::ShortcutFocusReason);
                        find->setText(step.mid(5));
                    } else if (step == QLatin1String("clear")) {
                        if (auto *clear = find->findChild<QAction *>(QStringLiteral("appMenuClearSearch")))
                            clear->trigger();
                    } else if (step.startsWith(QLatin1String("state="))) {
                        snapshot(step.mid(6));
                    } else if (step.startsWith(QLatin1String("drag="))) {
                        drag(step);
                    } else if (step == QLatin1String("foldmain")) {
                        if (auto *head = m_appMenuPage->findChild<QAbstractButton *>(QStringLiteral("appMenuMainDrop")))
                            head->click();
                    } else if (step == QLatin1String("settle")) {
                        m_liveResize = false;
                        finishResize();
                    } else if (step.startsWith(QLatin1String("size=")) || step.startsWith(QLatin1String("live="))) {
                        m_liveResize = step.startsWith(QLatin1String("live="));
                        const QStringList size = step.mid(5).split(u'x');
                        resize(size.value(0).toInt(), size.value(1).toInt());
                        if (m_liveResize)
                            updateContentColumnWidth(false);
                    } else if (step.startsWith(QLatin1String("page="))) {
                        selectPage(step.mid(5).toInt());
                    } else if (step.startsWith(QLatin1String("theme=")) && m_themeCombo) {
                        m_themeCombo->setCurrentIndex(m_themeCombo->findData(step.mid(6)));
                    } else if (step.startsWith(QLatin1String("scroll="))) {
                        if (QWidget *row = rowById(step.mid(7)))
                            sc->verticalScrollBar()->setValue(row->y() + 3);
                    } else if (step.startsWith(QLatin1String("toggle="))) {
                        const QString id = step.mid(7);
                        const auto boxes = findChildren<QCheckBox *>();
                        for (QCheckBox *cb : boxes) {
                            if (cb->property("appMenuId").toString() == id) {
                                cb->click();
                                break;
                            }
                        }
                    } else if (step.startsWith(QLatin1String("expand="))) {
                        // 展开指定节点（只点三角），用于取证「六个默认关闭项」
                        const QString id = step.mid(7);
                        for (QWidget *w : findChildren<QWidget *>()) {
                            if (w->property("appMenuId").toString() == id && w->objectName() == QLatin1String("appMenuRow")) {
                                const auto chevs = w->findChildren<QAbstractButton *>();
                                for (QAbstractButton *b : chevs) {
                                    // 只点三角，别落到同一行里的胶囊开关上
                                    // （OutlineChevron 无 Q_OBJECT，metaObject 是基类的，
                                    //  只能按 objectName 认）
                                    if (b->objectName() == QLatin1String("outlineChevron")
                                        && b->isVisible()) {
                                        b->click();
                                        break;
                                    }
                                }
                                break;
                            }
                        }
                    } else if (step.startsWith(QLatin1String("focus="))) {
                        const QStringList target = step.mid(6).split(u'.');
                        if (target.first() == QLatin1String("search")) {
                            find->setFocus(Qt::ShortcutFocusReason);
                        } else if (QWidget *row = rowById(target.first())) {
                            QWidget *control = row;
                            if (target.value(1) == QLatin1String("chevron"))
                                control = row->findChild<QAbstractButton *>(QStringLiteral("outlineChevron"));
                            else if (target.value(1) == QLatin1String("switch"))
                                control = row->findChild<PillToggle *>();
                            if (control)
                                control->setFocus(Qt::ShortcutFocusReason);
                        }
                    } else if (step == QLatin1String("expandall")) {
                        // 全量节点核对：把所有折叠的三角点开
                        const auto chevs = findChildren<QAbstractButton *>();
                        for (QAbstractButton *b : chevs) {
                            if (b->objectName() == QLatin1String("outlineChevron")
                                && b->isVisible()
                                && !b->property("expanded").toBool()) {
                                b->click();
                                QApplication::processEvents();
                            }
                        }
                    } else if (step == QLatin1String("save")) {
                        m_btnOk->click();
                        QTimer::singleShot(80, qApp, &QCoreApplication::quit);
                        return;
                    } else if (step == QLatin1String("reset")) {
                        for (QPushButton *b : findChildren<QPushButton *>()) {
                            if (b->objectName() == QLatin1String("btnResetAppMenu")) {
                                b->click();
                                break;
                            }
                        }
                    } else if (step.startsWith(QLatin1String("focusobj="))) {
                        // 按 objectName 直接聚焦（关于页 GitHub 链接的键盘焦点取证）：
                        // 先发一次按键让 InputModeWatcher 切到键盘模式，再设焦点。
                        QKeyEvent wake(QEvent::KeyPress, Qt::Key_F13, Qt::NoModifier);
                        QApplication::sendEvent(this, &wake);
                        if (QWidget *w = findChild<QWidget *>(step.mid(9)))
                            w->setFocus(Qt::ShortcutFocusReason);
                        QApplication::processEvents();
                    } else if (step.startsWith(QLatin1String("preview="))) {
                        // 打开常驻预览的二级浮层（取证：两级菜单与浮动位置）
                        if (auto *pv = qobject_cast<AppMenuPreview *>(m_appMenuPreview)) {
                            pv->setExpanded(step.mid(8));
                            QApplication::processEvents();
                        }
                    } else if (step.startsWith(QLatin1String("locate="))) {
                        // 预览 → 大纲 反向定位：向常驻预览投递真实鼠标按下/松开，
                        // 走 AppMenuPreview::mousePressEvent → localizeOutline。
                        // 叶子行若被执行命令会弹「打开图片」对话框，探针会被卡住，
                        // 因此「大纲滚到该行 + 焦点落在该行」本身就是「不执行命令」的证据。
                        if (auto *pv = qobject_cast<AppMenuPreview *>(m_appMenuPreview)) {
                            const QRect r = pv->probeRowRect(step.mid(7));
                            if (r.isValid()) {
                                const QPoint c = r.center();
                                const QPoint g = pv->mapToGlobal(c);
                                QMouseEvent press(QEvent::MouseButtonPress, c, g, Qt::LeftButton,
                                                  Qt::LeftButton, Qt::NoModifier);
                                QMouseEvent release(QEvent::MouseButtonRelease, c, g,
                                                    Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                                QApplication::sendEvent(pv, &press);
                                QApplication::sendEvent(pv, &release);
                                QApplication::processEvents();
                            }
                        }
                    } else if (step.startsWith(QLatin1String("wait="))) {
                        // 等动画/布局落位（开关滑块过渡 120ms）
                        QElapsedTimer t;
                        t.start();
                        const int ms = step.mid(5).toInt();
                        while (t.elapsed() < ms) {
                            QApplication::processEvents(QEventLoop::AllEvents, 10);
                        }
                    } else if (step.startsWith(QLatin1String("keys="))) {
                        const auto names = step.mid(5).split(QLatin1Char(' '), Qt::SkipEmptyParts);
                        for (const QString &n : names) {
                            int key = 0;
                            if (n == QLatin1String("Down")) key = Qt::Key_Down;
                            else if (n == QLatin1String("Up")) key = Qt::Key_Up;
                            else if (n == QLatin1String("Left")) key = Qt::Key_Left;
                            else if (n == QLatin1String("Right")) key = Qt::Key_Right;
                            else if (n == QLatin1String("Enter")) key = Qt::Key_Return;
                            else if (n == QLatin1String("Escape")) key = Qt::Key_Escape;
                            else if (n == QLatin1String("Space")) key = Qt::Key_Space;
                            if (key && QApplication::focusWidget()) {
                                QKeyEvent ev(QEvent::KeyPress, key, Qt::NoModifier);
                                QApplication::sendEvent(QApplication::focusWidget(), &ev);
                                QApplication::processEvents();
                            }
                        }
                    }
                }
                QApplication::processEvents();
            }
            // 可选：把指定节点滚到可视区（验收「应用」等屏外分组用）
            if (!scrollTo.isEmpty() && sc) {
                if (scrollTo == QLatin1String("max")) {
                    sc->verticalScrollBar()->setValue(sc->verticalScrollBar()->maximum());
                } else if (scrollTo == QLatin1String("full")) {
                    // 长图取证：整张大纲表面（不受视口裁剪），供全量节点核对
                    if (QWidget *surface = sc->widget()) {
                        QApplication::processEvents();
                        const QPixmap pm = surface->grab();
                        QImage img(pm.size(), QImage::Format_ARGB32);
                        img.fill(UiStyle::color(UiStyle::fluent::cardBg()));
                        QPainter pp(&img);
                        pp.drawPixmap(0, 0, pm);
                        pp.end();
                        img.save(out);
                        QTimer::singleShot(60, qApp, &QCoreApplication::quit);
                        return;
                    }
                } else {
                    for (QWidget *w : findChildren<QWidget *>()) {
                        if (w->property("appMenuId").toString() == scrollTo && w->objectName() == QLatin1String("appMenuRow")) {
                            const int y = w->mapTo(sc->widget(), QPoint(0, 0)).y();
                            sc->verticalScrollBar()->setValue(y);
                            break;
                        }
                    }
                }
            }
            snapshot(QStringLiteral("final"));
            QFile report(out + QStringLiteral(".txt"));
            if (report.open(QIODevice::WriteOnly | QIODevice::Text)) {
                report.write(states.join(u'\n').toUtf8());
            }
            QPixmap base = grab();
            // 二级浮层是独立顶层窗口，grab() 拍不到：按屏幕坐标叠回同一张图
            for (QWidget *tl : QApplication::topLevelWidgets()) {
                if (tl->objectName() != QLatin1String("appMenuPreviewPopup") || !tl->isVisible()) {
                    continue;
                }
                const QPoint off = tl->mapToGlobal(QPoint(0, 0)) - mapToGlobal(QPoint(0, 0));
                QPainter pp(&base);
                pp.drawPixmap(off, tl->grab());
            }
            base.save(out);
            QTimer::singleShot(80, qApp, &QCoreApplication::quit);
        });
    });
}

// #110 原型对照取证（--smoke settingsshots:<dir>|<W>x<H>）：
// 13 页 × 深色/浅色各抓一张整个设置窗。QWidget::grab() 是离屏自渲染，不依赖桌面
// 会话，也不会像屏幕截图那样只拍到主窗口。
void SettingsDialog::probeAllPageShots(const QString &outDir, int w, int h)
{
    static const char *const kNames[13] = {
        "01-general", "02-browse", "03-theme", "04-dock", "05-picture",
        "06-render", "07-cache", "08-keyboard", "09-mouse", "10-ctxmenu",
        "11-windows", "12-extensions", "13-about",
    };
    QDir().mkpath(outDir);
    // 取证用：把最终生效的窗口级 QSS 落一份，便于核对令牌替换与规则顺序。
    if (QFile dump(outDir + QStringLiteral("/_stylesheet.qss")); dump.open(QIODevice::WriteOnly)) {
        dump.write(styleSheet().toUtf8());
    }

    const int kPageCount = 13;
    const int kStepGap = 650;   // 切页后等延后构建 + 布局落位
    const int darkStart = 500;
    const int themeSwitchAt = darkStart + kPageCount * kStepGap;
    const int lightStart = themeSwitchAt + 1600;   // 主题下发 + 整套 QSS 重刷

    if (w > 0 && h > 0) {
        QTimer::singleShot(200, this, [this, w, h]() { resize(w, h); });
    }

    auto schedule = [this, outDir, kStepGap, kPageCount](int start, int themeIdx) {
        for (int page = 0; page < kPageCount; ++page) {
            const int t0 = start + page * kStepGap;
            QTimer::singleShot(t0, this, [this, page]() {
                selectPage(page);
                QApplication::processEvents();
            });
            QTimer::singleShot(t0 + 420, this, [this, outDir, page, themeIdx]() {
                QApplication::processEvents();
                const QString file = QStringLiteral("%1/%2-%3.png")
                                         .arg(outDir, QLatin1String(kNames[page]),
                                              themeIdx == 0 ? QStringLiteral("dark")
                                                            : QStringLiteral("light"));
                grab().save(file);
            });
        }
    };

    // 先钉死深色（预置配置可能是浅色 / 跟随系统），再在第二段切浅色。
    // 主题下拉在懒构建的主题页里：必须先把该页建出来再设值，否则上一轮跑完配置
    // 已被写成浅色，这一轮深色段会整段拍成浅色。
    QTimer::singleShot(120, this, [this]() {
        if (m_themePageIndex >= 0)
            ensurePageBuilt(m_themePageIndex);
        if (!m_themeCombo)
            return;
        const int idx = m_themeCombo->findData(QStringLiteral("dark"));
        if (idx >= 0)
            m_themeCombo->setCurrentIndex(idx);
    });
    schedule(darkStart, 0);
    QTimer::singleShot(themeSwitchAt, this, [this]() {
        if (!m_themeCombo)
            return;
        const int idx = m_themeCombo->findData(QStringLiteral("light"));
        if (idx >= 0)
            m_themeCombo->setCurrentIndex(idx);
    });
    schedule(lightStart, 1);
    QTimer::singleShot(lightStart + kPageCount * kStepGap + 900, qApp,
                       &QCoreApplication::quit);
}
// 全部走真实控件：逐档切换界面语言（含缺 .qm 的档位）、打开语言文件夹的新建 /
// 已存在 / 系统拒绝打开 / 建目录失败、下载更多语言的成功 / 失败。
// 外部打开一律走 QUIKVIEW_TEST_OPENURL 注入，不真的拉起浏览器或文件管理器；
// 目录落点由 QUIKVIEW_TEST_LANGDIR 指到 <root>/languages，取证后整目录可删。
void SettingsDialog::probeLanguageLive(const QString &root)
{
    QDir().mkpath(root);
    const QString langDir = root + QStringLiteral("/languages");
    qputenv("SOLEVIEW_TEST_LANGDIR", langDir.toLocal8Bit());
    qputenv("SOLEVIEW_TEST_LANG_EXTRA", "1");
    const QString logPath = root + QStringLiteral("/lang-live-probe.txt");
    QFile::remove(logPath);

    const auto append = [logPath](const QString &line) {
        QFile f(logPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write(line.toUtf8());
    };
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());

    // 缺 .qm 的档位必须在构建下拉时就存在（populateLanguageCombo 已跑过），
    // 探针自己补一条只存在于本次取证的下拉项，用来走真实选中链路验证回退。
    if (m_language && m_language->findData(QStringLiteral("it_IT")) < 0)
        m_language->addItem(QStringLiteral("Italiano"), QStringLiteral("it_IT"));

    // 语言页那一段的标题文字与侧栏导航文字，用来证明「本页 / 主窗口已重译」。
    const auto sectionTitle = [this]() -> QString {
        QWidget *w = m_language;
        while (w && w->objectName() != QLatin1String("pageSection"))
            w = w->parentWidget();
        if (!w)
            return QStringLiteral("-");
        for (QLabel *lab : w->findChildren<QLabel *>(QStringLiteral("sectionTitle")))
            return lab->text();
        return QStringLiteral("-");
    };
    const auto navTexts = [this]() -> QString {
        QStringList out;
        for (QPushButton *b : findChildren<QPushButton *>(QStringLiteral("navItem")))
            out << b->text();
        return out.join(QLatin1Char('|'));
    };

    const auto dump = [this, append, host, sectionTitle, navTexts, langDir](const QString &tag) {
        QSettings &s = Config::instance().settings();
        append(QStringLiteral("[%1] request=%2 effective=%3 hasQm=%4 combo=%5 stored=%6 "
                              "present=%7\n")
                   .arg(tag, LangRuntime::Manager::instance().code(),
                        LangRuntime::Manager::instance().effectiveCode(),
                        LangRuntime::Manager::instance().hasQm() ? QStringLiteral("1")
                                                                : QStringLiteral("0"),
                        m_language ? m_language->currentData().toString() : QStringLiteral("-"),
                        s.value(QStringLiteral("config/language")).toString(),
                        s.contains(QStringLiteral("config/language")) ? QStringLiteral("1")
                                                                     : QStringLiteral("0"))
               + QStringLiteral("    section=%1\n    nav=%2\n    status_lang=%3\n"
                                "    status_folder=%4\n    status_download=%5\n"
                                "    win_title=%6\n    dir=%7 exists=%8\n")
                     .arg(sectionTitle(), navTexts(),
                          m_langStatus ? m_langStatus->text() : QStringLiteral("-"),
                          m_langFolderStatus ? m_langFolderStatus->text() : QStringLiteral("-"),
                          m_langDownloadStatus ? m_langDownloadStatus->text()
                                               : QStringLiteral("-"),
                          host ? host->windowTitle() : QStringLiteral("-"),
                          QDir::toNativeSeparators(langDir),
                          QFileInfo(langDir).isDir() ? QStringLiteral("1")
                                                     : QStringLiteral("0")));
    };
    const auto grabPage = [this, root, append](const QString &name) {
        const bool ok = grab().save(root + QLatin1Char('/') + name);
        append(QStringLiteral("[shot] %1 ok=%2\n").arg(name, ok ? QStringLiteral("1")
                                                                : QStringLiteral("0")));
    };
    const auto grabMain = [host, root, append](const QString &name) {
        if (!host)
            return;
        const bool ok = host->grab().save(root + QLatin1Char('/') + name);
        append(QStringLiteral("[shot] %1 ok=%2\n").arg(name, ok ? QStringLiteral("1")
                                                                : QStringLiteral("0")));
    };
    // 语言组在「通用」页尾部，滚到底才能把 #88/#89 两行与三条状态行一起截进画面。
    const auto scrollBottom = [this]() {
        auto *page = qobject_cast<QScrollArea *>(m_stack->currentWidget());
        if (page && page->verticalScrollBar())
            page->verticalScrollBar()->setValue(page->verticalScrollBar()->maximum());
    };
    const auto pick = [this](const QString &code) {
        const int idx = m_language ? m_language->findData(code) : -1;
        if (idx >= 0)
            m_language->setCurrentIndex(idx);
    };
    const auto clickBtn = [this](const QString &objectName) {
        if (auto *b = findChild<QPushButton *>(objectName)) {
            if (b->isEnabled())
                b->click();
        }
    };

    auto *steps = new QList<std::function<void()>>;
    steps->append([this]() {
        for (QPushButton *b : findChildren<QPushButton *>(QStringLiteral("navItem"))) {
            b->click();
            break;   // 第一页就是「通用」，语言组在这一页
        }
    });
    steps->append([dump, grabPage, grabMain]() {
        dump(QStringLiteral("initial"));
        grabPage(QStringLiteral("00-initial.png"));
        grabMain(QStringLiteral("00-main-initial.png"));
    });
    steps->append([pick]() { pick(QStringLiteral("en_US")); });
    steps->append([dump, grabPage, grabMain]() {
        dump(QStringLiteral("en"));
        grabPage(QStringLiteral("01-en.png"));
        grabMain(QStringLiteral("01-main-en.png"));
    });
    steps->append([pick]() { pick(QStringLiteral("ja_JP")); });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("ja"));
        grabPage(QStringLiteral("02-ja.png"));
    });
    steps->append([pick]() { pick(QStringLiteral("system")); });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("system"));
        grabPage(QStringLiteral("03-system.png"));
    });
    // 缺 .qm 档（it_IT）→ 应回退到上一档并当场说明原因，不留「选了不变」。
    steps->append([pick]() { pick(QStringLiteral("it_IT")); });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("missing-qm"));
        grabPage(QStringLiteral("04-missing-qm.png"));
    });
    steps->append([pick]() { pick(QStringLiteral("zh_CN")); });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("zh"));
        grabPage(QStringLiteral("05-zh.png"));
    });
    // #89 打开语言文件夹：新建 → 已存在 → 系统拒绝打开 → 建目录失败。
    steps->append([scrollBottom]() { scrollBottom(); });
    steps->append([]() { qputenv("SOLEVIEW_TEST_OPENURL", "ok"); });
    steps->append([clickBtn]() { clickBtn(QStringLiteral("langFolderBtn")); });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("folder-new"));
        grabPage(QStringLiteral("06-folder-new.png"));
    });
    steps->append([clickBtn]() { clickBtn(QStringLiteral("langFolderBtn")); });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("folder-exists"));
        grabPage(QStringLiteral("07-folder-exists.png"));
    });
    steps->append([]() { qputenv("SOLEVIEW_TEST_OPENURL", "fail"); });
    steps->append([clickBtn]() { clickBtn(QStringLiteral("langFolderBtn")); });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("folder-open-refused"));
        grabPage(QStringLiteral("08-folder-open-refused.png"));
    });
    steps->append([]() {
        // 不存在的盘符：mkpath 必然失败，验证「创建失败」这一态。
        qputenv("SOLEVIEW_TEST_LANGDIR", "Z:/soleview-probe-no-drive/translations");
    });
    steps->append([clickBtn]() { clickBtn(QStringLiteral("langFolderBtn")); });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("folder-mkdir-failed"));
        grabPage(QStringLiteral("09-folder-mkdir-failed.png"));
    });
    // #88 下载更多语言：成功 / 失败两态。
    steps->append([langDir]() {
        qputenv("SOLEVIEW_TEST_LANGDIR", langDir.toLocal8Bit());
        qputenv("SOLEVIEW_TEST_OPENURL", "ok");
    });
    steps->append([clickBtn]() { clickBtn(QStringLiteral("langDownloadBtn")); });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("download-ok"));
        grabPage(QStringLiteral("10-download-ok.png"));
    });
    steps->append([]() { qputenv("SOLEVIEW_TEST_OPENURL", "fail"); });
    steps->append([clickBtn]() { clickBtn(QStringLiteral("langDownloadBtn")); });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("download-refused"));
        grabPage(QStringLiteral("11-download-refused.png"));
    });
    steps->append([dump, grabMain]() {
        dump(QStringLiteral("final"));
        grabMain(QStringLiteral("12-main-final.png"));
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

// —— 批次21 即时化验收探针（--smoke batch21probe:<mode>[:<arg>]）——
// 全部走真实链路：PillToggle::click → applyLiveCheck → MainWindow::applyLiveSetting
// → writeValues 写盘。dump 的是「控件态 / Config getter / QSettings 原始值 / 页面内
// 状态行 / 主窗口目录列表与实际上屏结果」，用来证明切换那一刻就生效，而不是只看 ini。
void SettingsDialog::probeBatch21(const QString &spec)
{
    QString dir = qEnvironmentVariable("SOLEVIEW_B21_PROBE_DIR");
    if (dir.isEmpty())
        dir = qEnvironmentVariable("QUIKVIEW_B21_PROBE_DIR", QStringLiteral("Temp"));
    QDir().mkpath(dir);
    const QString logPath = dir + QStringLiteral("/batch21-probe.txt");
    const QString mode = spec.section(u':', 0, 0).trimmed();
    const QString arg = spec.section(u':', 1).trimmed();

    auto dump = [this, logPath](const QString &tag) {
        Config &cfg = Config::instance();
        QSettings &s = cfg.settings();
        QString out;
        QTextStream ts(&out);
        ts << "[" << tag << "]\n";
        const struct { const char *key; const char *full; bool getter; } rows[] = {
            { "etc/pageturn_wav",      "config/etc/pageturn_wav",      cfg.pageturnWav() },
            { "etc/no_raw_load",       "config/etc/no_raw_load",       cfg.noRawLoad() },
            { "etc/skip_raw_when_jpg", "config/etc/skip_raw_when_jpg", cfg.skipRawWhenJpg() },
        };
        for (auto &r : rows) {
            bool checked = false;
            for (PillToggle *t : findChildren<PillToggle *>())
                if (t->property("cfgKey").toString() == QLatin1String(r.key)) {
                    checked = t->isChecked();
                    break;
                }
            ts << r.key
               << " checked=" << (checked ? "true" : "false")
               << " getter=" << (r.getter ? "true" : "false")
               << " stored=" << (s.value(QString::fromLatin1(r.full)).toBool() ? "true" : "false")
               << " present=" << (s.contains(QString::fromLatin1(r.full)) ? 1 : 0) << "\n";
        }
        const auto noteOf = [](QLabel *l) {
            return l && l->isVisible() ? l->text() : QStringLiteral("(hidden)");
        };
        ts << "note.view=\"" << noteOf(m_viewLiveNote) << "\"\n";
        ts << "note.appearance=\"" << noteOf(m_browseLiveNote) << "\"\n";
        ts << "note.imageproc=\"" << noteOf(m_imageProcLiveNote) << "\"\n";
        ts << "dialogVisible=" << (isVisible() ? 1 : 0) << "\n";
        if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
            ts << "runtime " << host->batch21RuntimeDump();
        QFile f(logPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write(out.toUtf8());
    };

    const auto navTo = [this](const QString &pageName) {
        for (QPushButton *b : findChildren<QPushButton *>(QStringLiteral("navItem")))
            if (b->text().contains(pageName)) { b->click(); return; }
    };
    const auto clickToggle = [this](const QString &key, bool want) {
        for (PillToggle *t : findChildren<PillToggle *>()) {
            if (t->property("cfgKey").toString() != key)
                continue;
            if (t->isChecked() != want)
                t->click();
            return;
        }
    };
    const auto shot = [this, dir](const QString &name) {
        grab().save(dir + QLatin1Char('/') + name + QStringLiteral(".png"));
    };

    // 失败注入时 applyLiveCheck 会弹模态警告：自动点掉，否则后面的步骤永远不跑。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, [this, dir]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            mb->grab().save(dir + QStringLiteral("/batch21-fail.png"));
            if (auto *ok = mb->button(QMessageBox::Ok))
                ok->click();
        }
    });
    autoOk->start();

    struct Step { int delay; std::function<void()> fn; };
    QList<Step> steps;

    if (mode == QLatin1String("g81")) {
        steps << Step{ 500, [navTo]() { navTo(tr("浏览")); } };
        steps << Step{ 600, [dump]() { dump(QStringLiteral("g81-before")); } };
        steps << Step{ 300, [clickToggle, dump]() {
            clickToggle(QStringLiteral("etc/pageturn_wav"), true);
            dump(QStringLiteral("g81-click-on"));
        } };
        steps << Step{ 700, [dump]() { dump(QStringLiteral("g81-on-settled")); } };
        // 真实翻页（主窗口仍可交互，设置页是非模态）：开态两次 next 应各留一条
        // playret=1；关态再 next 一次应留 called=0，正反对照才算证据。
        steps << Step{ 300, [this]() {
            if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
                host->runSmokeCommand(QStringLiteral("next"));
        } };
        steps << Step{ 500, [this]() {
            if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
                host->runSmokeCommand(QStringLiteral("next"));
        } };
        steps << Step{ 700, [dump]() { dump(QStringLiteral("g81-played")); } };
        steps << Step{ 200, [shot]() { shot(QStringLiteral("g81-on")); } };
        steps << Step{ 500, [clickToggle, dump]() {
            clickToggle(QStringLiteral("etc/pageturn_wav"), false);
            dump(QStringLiteral("g81-click-off"));
        } };
        steps << Step{ 700, [dump]() { dump(QStringLiteral("g81-off-settled")); } };
        steps << Step{ 300, [this]() {
            if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
                host->runSmokeCommand(QStringLiteral("next"));
        } };
        steps << Step{ 900, [dump]() { dump(QStringLiteral("g81-muted")); } };
        steps << Step{ 200, [shot]() { shot(QStringLiteral("g81-off")); } };
    } else if (mode == QLatin1String("g82")) {
        steps << Step{ 500, [navTo]() { navTo(tr("缓存与载入")); } };
        steps << Step{ 600, [dump]() { dump(QStringLiteral("g82-before")); } };
        steps << Step{ 300, [clickToggle, dump]() {
            clickToggle(QStringLiteral("etc/no_raw_load"), true);
            dump(QStringLiteral("g82-click-on"));
        } };
        steps << Step{ 600, [shot]() { shot(QStringLiteral("g82-on")); } };
        steps << Step{ 300, [this, arg, dump]() {
            if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget())) {
                host->openFile(arg);
                dump(QStringLiteral("g82-open-raw-blocked-requested"));
            }
        } };
        steps << Step{ 2000, [dump]() { dump(QStringLiteral("g82-open-raw-blocked")); } };
        steps << Step{ 300, [clickToggle, dump]() {
            clickToggle(QStringLiteral("etc/no_raw_load"), false);
            dump(QStringLiteral("g82-click-off"));
        } };
        steps << Step{ 600, [this, arg, dump]() {
            if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
                host->openFile(arg);
            dump(QStringLiteral("g82-open-raw-allowed-requested"));
        } };
        steps << Step{ 2500, [dump]() { dump(QStringLiteral("g82-open-raw-allowed")); } };
        steps << Step{ 300, [shot]() { shot(QStringLiteral("g82-off")); } };
    } else if (mode == QLatin1String("g83")) {
        steps << Step{ 500, [navTo]() { navTo(tr("缓存与载入")); } };
        steps << Step{ 600, [dump]() { dump(QStringLiteral("g83-before")); } };
        steps << Step{ 300, [clickToggle, dump]() {
            clickToggle(QStringLiteral("etc/skip_raw_when_jpg"), false);
            dump(QStringLiteral("g83-click-off-immediate"));
        } };
        steps << Step{ 1600, [dump]() { dump(QStringLiteral("g83-off-settled")); } };
        steps << Step{ 200, [shot]() { shot(QStringLiteral("g83-off")); } };
        steps << Step{ 500, [clickToggle, dump]() {
            clickToggle(QStringLiteral("etc/skip_raw_when_jpg"), true);
            dump(QStringLiteral("g83-click-on-immediate"));
        } };
        steps << Step{ 1600, [dump]() { dump(QStringLiteral("g83-on-settled")); } };
        steps << Step{ 200, [shot]() { shot(QStringLiteral("g83-on")); } };
    } else if (mode == QLatin1String("close")) {
        steps << Step{ 500, [navTo]() { navTo(tr("浏览")); } };
        steps << Step{ 500, [clickToggle]() {
            clickToggle(QStringLiteral("etc/pageturn_wav"), true);
        } };
        steps << Step{ 400, [navTo]() { navTo(tr("缓存与载入")); } };
        steps << Step{ 500, [clickToggle, dump]() {
            clickToggle(QStringLiteral("etc/no_raw_load"), true);
            clickToggle(QStringLiteral("etc/skip_raw_when_jpg"), false);
            dump(QStringLiteral("close-before"));
        } };
        steps << Step{ 700, [this, arg, dump]() {
            if (arg == QLatin1String("cancel")) {
                for (QPushButton *b : findChildren<QPushButton *>())
                    if (b->text() == tr("取消")) { b->click(); break; }
            } else if (arg == QLatin1String("esc")) {
                QKeyEvent ev(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                QApplication::sendEvent(this, &ev);
            } else if (arg == QLatin1String("x")) {
                close();
            } else if (m_btnOk) {
                m_btnOk->click();
            }
            dump(QStringLiteral("close-after-") + arg);
        } };
    }

    if (steps.isEmpty()) {
        autoOk->stop();
        return;
    }
    // reject / accept 会关窗；探针要在关窗之后继续 dump，所以不能随 close 销毁。
    setAttribute(Qt::WA_DeleteOnClose, false);

    auto queue = std::make_shared<QList<Step>>(steps);
    auto cursor = std::make_shared<int>(0);
    auto runner = std::make_shared<std::function<void()>>();
    *runner = [this, queue, cursor, runner, autoOk]() {
        if (*cursor >= queue->size()) {
            autoOk->stop();
            return;
        }
        const Step step = queue->at(*cursor);
        ++*cursor;
        QTimer::singleShot(step.delay, this, [step, runner]() {
            step.fn();
            (*runner)();
        });
    };
    (*runner)();
}

// —— 验收探针（--smoke switchprobe，见 MainWindow::runSmokeCommand）——
// 开关统一规格（2026-11-22，Qlementine Switch 视觉母版）验收：
//   A. 逐页记录每个 PillToggle 的几何（逻辑 / sizeHint / dpr / 物理像素）；
//   B. 一般页：点轨道中心、按空格各只切换一次；
//   C. 浏览页：点整行文字（标题 QLabel）只切换一次（不重复触发）；
//   D. 右键菜单页：父开关关 → 子项禁用，恢复后子项可用；
//   E. 一般页 / 右键菜单页各出一张键盘焦点环截图。
void SettingsDialog::probeSwitchAcceptance(const QString &outDir, int w, int h)
{
    QDir().mkpath(outDir);
    if (w > 0 && h > 0)
        resize(w, h);

    auto settle = [](int ms) {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms)
            QApplication::processEvents(QEventLoop::AllEvents, 10);
    };
    settle(300);

    QFile f(outDir + QStringLiteral("/switch-probe.txt"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream ts(&f);

    const auto pageToggles = [this](int page) -> QList<PillToggle *> {
        selectPage(page);
        QWidget *wgt = m_stack ? m_stack->currentWidget() : nullptr;
        return wgt ? wgt->findChildren<PillToggle *>() : QList<PillToggle *>();
    };
    const auto idOf = [](PillToggle *t) -> QString {
        const QString cfg = t->property("cfgKey").toString();
        return cfg.isEmpty() ? t->property("appMenuId").toString() : cfg;
    };
    // 落地截图前把指针下的控件与祖先链依次喂 Leave，避免残留行悬停底纹
    // 混进验收图（探针自己合成的鼠标事件不会自己散场）。
    const auto clearHover = []() {
        QWidget *w = QApplication::widgetAt(QCursor::pos());
        while (w) {
            QEvent ev(QEvent::Leave);
            QApplication::sendEvent(w, &ev);
            w = w->parentWidget();
        }
    };

    ts << "# window=" << width() << "x" << height()
       << " dpr=" << QString::number(devicePixelRatioF(), 'f', 2) << "\n";

    // —— A. 逐页几何 ——
    int total = 0;
    int badGeometry = 0;
    for (int p = 0; p < 9; ++p) {
        const auto toggles = pageToggles(p);
        settle(250);
        for (PillToggle *t : toggles) {
            const QSize sz = t->size();
            const QSize hint = t->sizeHint();
            const qreal dpr = t->devicePixelRatioF();
            ++total;
            if (sz != QSize(48, 30) || hint != QSize(48, 30))
                ++badGeometry;
            ts << "page=" << p << " id=\"" << idOf(t) << "\""
               << " size=" << sz.width() << "x" << sz.height()
               << " hint=" << hint.width() << "x" << hint.height()
               << " dpr=" << QString::number(dpr, 'f', 2)
               << " phys=" << qRound(sz.width() * dpr) << "x" << qRound(sz.height() * dpr)
               << " track=" << PillToggle::trackWidth() << "x" << PillToggle::trackHeight()
               << " checked=" << (t->isChecked() ? 1 : 0)
               << " enabled=" << (t->isEnabled() ? 1 : 0)
               << " visible=" << (t->isVisible() ? 1 : 0) << "\n";
        }
    }
    ts << "metrics: total=" << total << " offSpec=" << badGeometry << "\n";

    // 整窗截图（一般页 / 右键菜单页），用同一主题下的真实渲染。
    for (int p : {0, 6}) {
        pageToggles(p);
        settle(300);
        const QString name = outDir + QStringLiteral("/switch-page%1.png").arg(p);
        clearHover();
        grab().save(name);
    }

    // —— B. 一般页：点开关一次 / 空格一次 ——
    {
        PillToggle *t0 = nullptr;
        for (PillToggle *t : pageToggles(0)) {
            if (t->isVisible() && t->isEnabled()) {
                t0 = t;
                break;
            }
        }
        settle(250);
        if (t0) {
            int toggles = 0;
            const auto conn = connect(t0, &QCheckBox::toggled, this, [&toggles](bool) { ++toggles; });
            const QPoint center = t0->rect().center();
            const QPointF gp = t0->mapToGlobal(center);
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(center), gp,
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent release(QEvent::MouseButtonRelease, QPointF(center), gp,
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(t0, &press);
            QApplication::sendEvent(t0, &release);
            QApplication::processEvents();
            ts << "check: click-switch id=\"" << idOf(t0) << "\" toggled=" << toggles
               << " checked=" << (t0->isChecked() ? 1 : 0) << "\n";
            toggles = 0;
            t0->setFocus(Qt::ShortcutFocusReason);
            QKeyEvent kp(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
            QKeyEvent kr(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
            QApplication::sendEvent(t0, &kp);
            QApplication::sendEvent(t0, &kr);
            QApplication::processEvents();
            ts << "check: key-space id=\"" << idOf(t0) << "\" toggled=" << toggles
               << " checked=" << (t0->isChecked() ? 1 : 0) << "\n";
            disconnect(conn);
        }
    }

    // —— C. 整行点击（带命中过滤器的行：标题 QLabel 光标为手型）——
    {
        PillToggle *rowToggle = nullptr;
        QLabel *rowLabel = nullptr;
        int rowPage = -1;
        for (int p = 1; p < 9 && !rowToggle; ++p) {
            for (PillToggle *t : pageToggles(p)) {
                // 开关被 addWidget 重挂到行内的控件容器，行本身是它的祖父：
                // 依次看「控件容器」和「行」，取第一个带手型标题标签的。
                QWidget *holders[2] = { t->parentWidget(),
                                        t->parentWidget() ? t->parentWidget()->parentWidget()
                                                          : nullptr };
                for (QWidget *row : holders) {
                    if (!row)
                        continue;
                    for (QLabel *l : row->findChildren<QLabel *>()) {
                        if (l->isVisible() && !l->text().isEmpty()
                            && l->cursor().shape() == Qt::PointingHandCursor) {
                            rowToggle = t;
                            rowLabel = l;
                            rowPage = p;
                            break;
                        }
                    }
                    if (rowToggle)
                        break;
                }
                if (rowToggle)
                    break;
            }
        }
        settle(250);
        if (rowToggle && rowLabel) {
            int toggles = 0;
            const auto conn = connect(rowToggle, &QCheckBox::toggled, this,
                                      [&toggles](bool) { ++toggles; });
            const QPoint center = rowLabel->rect().center();
            const QPointF gp = rowLabel->mapToGlobal(center);
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(center), gp,
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QMouseEvent release(QEvent::MouseButtonRelease, QPointF(center), gp,
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(rowLabel, &press);
            QApplication::sendEvent(rowLabel, &release);
            QApplication::processEvents();
            ts << "check: click-row page=" << rowPage << " id=\"" << idOf(rowToggle)
               << "\" label=\"" << rowLabel->text() << "\" toggled=" << toggles
               << " checked=" << (rowToggle->isChecked() ? 1 : 0) << "\n";
            disconnect(conn);
        } else {
            ts << "check: click-row SKIPPED (no row with hit filter)\n";
        }
    }

    // —— D. 右键菜单页：父关子灰 ——
    {
        const auto found = [this](const QString &id) -> PillToggle * {
            QWidget *wgt = m_stack ? m_stack->currentWidget() : nullptr;
            if (!wgt)
                return nullptr;
            for (PillToggle *t : wgt->findChildren<PillToggle *>()) {
                if (t->property("appMenuId").toString() == id)
                    return t;
            }
            return nullptr;
        };
        QHash<QString, QString> childToParent;
        for (PillToggle *t : pageToggles(6)) {
            const QString id = t->property("appMenuId").toString();
            const QString parent = AppMenu::parentOf(id);
            if (!id.isEmpty() && !parent.isEmpty())
                childToParent.insert(id, parent);
        }
        settle(250);
        QString parentId;
        QString childId;
        for (auto it = childToParent.cbegin(); it != childToParent.cend(); ++it) {
            if (found(it.value()) && found(it.key())) {
                parentId = it.value();
                childId = it.key();
                break;
            }
        }
        if (!parentId.isEmpty()) {
            PillToggle *parent = found(parentId);
            const bool parentInitial = parent->isChecked();
            if (!parentInitial)
                parent->click();
            settle(350);
            const bool childOnEnabled = found(childId)->isEnabled();
            found(parentId)->click();   // 父关
            settle(350);
            const bool childOffEnabled = found(childId)->isEnabled();
            clearHover();
            grab().save(outDir + QStringLiteral("/switch-appmenu-disabled.png"));
            found(parentId)->click();   // 复原
            settle(350);
            const bool childRestoredEnabled = found(childId)->isEnabled();
            ts << "check: parent-child parent=\"" << parentId << "\" child=\"" << childId
               << "\" parentInitial=" << (parentInitial ? 1 : 0)
               << " childEnabled-parentOn=" << (childOnEnabled ? 1 : 0)
               << " childEnabled-parentOff=" << (childOffEnabled ? 1 : 0)
               << " childEnabled-restored=" << (childRestoredEnabled ? 1 : 0) << "\n";
        } else {
            ts << "check: parent-child SKIPPED\n";
        }
    }

    // —— E. 键盘焦点环截图（先让输入来源切到键盘，再落焦点）——
    const auto focusShot = [this, &ts, &settle, &outDir, &pageToggles, &idOf, &clearHover](int page) {
        PillToggle *target = nullptr;
        for (PillToggle *t : pageToggles(page)) {
            if (t->isVisible() && t->isEnabled()) {
                target = t;
                break;
            }
        }
        settle(250);
        if (!target)
            return;
        QKeyEvent wake(QEvent::KeyPress, Qt::Key_F13, Qt::NoModifier);
        QApplication::sendEvent(this, &wake);
        target->setFocus(Qt::ShortcutFocusReason);
        QApplication::processEvents();
        QKeyEvent refresh(QEvent::KeyPress, Qt::Key_F13, Qt::NoModifier);
        QApplication::sendEvent(this, &refresh);
        QApplication::processEvents();
        settle(200);
        ts << "check: focus page=" << page << " id=\"" << idOf(target)
           << "\" hasFocus=" << (target->hasFocus() ? 1 : 0)
           << " kbFocus=" << (target->property("kbFocus").toBool() ? 1 : 0) << "\n";
        clearHover();
        grab().save(outDir + QStringLiteral("/switch-focus-page%1.png").arg(page));
    };
    focusShot(0);
    focusShot(6);

    ts.flush();
    f.close();
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}


// ---------------------------------------------------------------------------
// probeResizeZoom：拖动改尺寸的成本 + 双击最大化/还原验收（2026-12-14 撕裂治理）。
// 1) 置 m_liveResize（等价 WM_ENTERSIZEMOVE）后连续变宽，逐档计时：只走廉价外壳重排；
// 2) 停手走一次 finishResize，计时（档位 / 大纲列宽 / 滚动锚点都在这一次）；
// 3) 走真实 toggleMaximized()（双击顶栏 / 底栏同一条路径），记录几何与最大化态并截图。
// 输出：<outDir>/resize-probe.txt + maximized.png + restored.png
// ---------------------------------------------------------------------------
void SettingsDialog::probeResizeZoom(const QString &outDir)
{
    QDir().mkpath(outDir);
    const auto settle = [](int ms) {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms)
            QApplication::processEvents(QEventLoop::AllEvents, 10);
    };
    QFile f(outDir + QStringLiteral("/resize-probe.txt"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream ts(&f);

    resize(1068, 784);
    settle(250);
    ts << "# base=" << width() << "x" << height()
       << " dpr=" << QString::number(devicePixelRatioF(), 'f', 2) << "\n";

    // —— A. 拖动中的逐档成本 ——
    m_liveResize = true;
    qint64 totalMs = 0;
    qint64 worstMs = 0;
    int steps = 0;
    const QList<int> widths{1040, 1010, 980, 950, 930, 920, 910, 900, 950, 1000, 1030, 1068};
    for (int w : widths) {
        QElapsedTimer t;
        t.start();
        resize(w, 784);
        // 让 16ms 合并定时器与布局跑完，这一段就是用户拖动时每一档的实际开销
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        const qint64 ms = t.elapsed();
        totalMs += ms;
        worstMs = qMax(worstMs, ms);
        ++steps;
        ts << "drag w=" << w << " cost=" << ms << "ms\n";
    }
    m_liveResize = false;

    // —— B. 停手补全一次 ——
    QElapsedTimer settleTimer;
    settleTimer.start();
    finishResize();
    QApplication::processEvents(QEventLoop::AllEvents, 20);
    ts << "settle cost=" << settleTimer.elapsed() << "ms\n";
    ts << "drag: steps=" << steps << " avg=" << (steps ? totalMs / steps : 0)
       << "ms worst=" << worstMs << "ms\n";

    // —— C. 最大化 / 还原（双击顶栏、底栏空白同一条路径）——
    const QRect before = geometry();
    toggleMaximized();
    settle(400);
    ts << "maximized=" << (isMaximized() ? 1 : 0)
       << " geo=" << geometry().x() << "," << geometry().y() << " "
       << geometry().width() << "x" << geometry().height() << "\n";
    grab().save(outDir + QStringLiteral("/maximized.png"));

    toggleMaximized();
    settle(400);
    ts << "restored=" << (isMaximized() ? 0 : 1)
       << " geo=" << geometry().x() << "," << geometry().y() << " "
       << geometry().width() << "x" << geometry().height()
       << " expect=" << before.width() << "x" << before.height() << "\n";
    grab().save(outDir + QStringLiteral("/restored.png"));

    ts.flush();
    f.close();
    QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}
