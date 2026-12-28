#include "SettingsDialog.h"
#include "SettingsTiming.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QTimer>
#include <QWheelEvent>

#ifdef SOLEVIEW_NAVIGATION_TESTS
#include "SettingsNavigationChecks.h"
#include "SettingsResetChecks.h"
#endif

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
        SettingsTiming::mark((QByteArrayLiteral("visit") + QByteArray::number(i)).constData(),
                  t.nsecsElapsed() / 1000);
        if (!shotDir.isEmpty()) {
            // 自渲染取证（QWidget::grab，不经屏幕合成）：每页一张整窗图。
            grab().save(shotDir + QStringLiteral("/page%1.png").arg(i));
        }
    }
#ifdef SOLEVIEW_NAVIGATION_TESTS
    const QString checkDir = qEnvironmentVariable("SOLEVIEW_NAV_CHECK_DIR");
    if (!checkDir.isEmpty() && QDir(checkDir).exists())
        SettingsNavigationChecks::run(this, m_dockEditor, QDir(checkDir));
    const QString resetDir = qEnvironmentVariable("SOLEVIEW_RESET_CHECK_DIR");
    if (!resetDir.isEmpty() && QDir(resetDir).exists())
        SettingsResetChecks::run(this, QDir(resetDir));
#endif
}

void SettingsDialog::probeSearch(const QString &text)
{
    // 走真实链路：setText → textChanged → ensureAllPagesBuilt + filterNavigation。
    // 首次搜索是「一次性补建其余页 + 建索引」的最坏路径，这里记一段耗时供回归对比。
    if (m_search) {
        QElapsedTimer t;
        t.start();
        m_search->setText(text);
        SettingsTiming::mark("search-first", t.nsecsElapsed() / 1000);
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

        // 找一页在当前高度下确实能滚的长页。
        QScrollArea *page = nullptr;
        int pageIndex = -1;
        for (const auto *name : {"picture", "dock", "keyboard", "cache", "general", "browse"}) {
            const int idx = probePageIndex(QString::fromLatin1(name));
            if (idx < 0)
                continue;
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
                 .arg(pageIndex >= 0 ? m_tabs.at(pageIndex)->text() : QString()));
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
