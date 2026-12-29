// MainWindow 的 --smoke 命令分发实现（从 MainWindow.cpp 原样搬出）。
// 只服务离线验收/自动化，不属于正常看图路径；共享菜单辅助函数通过
// MainWindow::smoke* 薄包装调用。

#include "MainWindow.h"

#include "ArchiveKinds.h"
#include "CommandCatalog.h"
#include "CompareWindow.h"
#include "DecodeLimits.h"
#include "DecodeService.h"
#include "DirWatchPolicy.h"
#include "DockLayout.h"
#include "DialogShell.h"
#include "FlipProbe.h"
#include "ChromeLayoutMath.h"
#include "ImagePerf.h"
#include "LanguageRuntime.h"
#include "NetworkIo.h"
#include "PerfProbe.h"
#include "PhotoFolderPanel.h"
#include "RenameDialog.h"
#include "ThemeProbe.h"
#include "UiFont.h"
#include "UncDirectoryWatcher.h"

#include <QFutureWatcher>
#include <QtConcurrent/QtConcurrentRun>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QColor>
#include <QColorSpace>
#include <QContextMenuEvent>
#include <QCursor>
#include <QDateTime>
#include <QDesktopServices>
#include <QThread>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QEventLoop>
#include <QEasingCurve>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QCoreApplication>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QImage>
#include <QImageReader>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPointer>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QPixmap>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QPrintDialog>
#include <QPrinter>
#include "PrintLayout.h"
#include "PrintRender.h"
#include "PrintPreviewDialog.h"
#include "ExifParser.h"
#include <QProcess>
#include <QStandardPaths>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QStackedWidget>
#include <QSet>
#include <QScreen>
#include <QScopedValueRollback>
#include <QWindow>
#include <QStyleHints>
#include <cmath>
#include <QResizeEvent>
#include <QShowEvent>
#include <QTextStream>
#include <QFontInfo>
#include <QGlyphRun>
#include <QTextLayout>
#include <QTimer>
#include <QToolTip>
#include <QTransform>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "BatchConvertDialog.h"
#include "Chrome.h"
#include "HdrPanel.h"
#include "HudShell.h"
#include "CtxMenu.h"
#include "MenuHintProbe.h"
#include "StyledMenu.h"
#include "ViewerPopup.h"
#include "MenuIcons.h"
#include "AppIcon.h"

#include <functional>
#include "Config.h"
#include "MemoryBudgetLedger.h"
#include "PerfBudget.h"
#include "DirectoryLoader.h"
#include "PathNormalize.h"
#include "FrameNavigator.h"
#include "GammaDialog.h"
#include "HeifLoader.h"
#include "ImageCache.h"
#include "ImageCanvas.h"
#include "AsyncTrash.h"
#include "PyramidEngine.h"
#include "RegionProvider.h"
#include "TileBuilder.h"
#include "TileRowPump.h"
#include "TileStore.h"
#include "TileStoreSource.h"
#include "WholeImageGuard.h"
#include "MenuCatalog.h"
#include "PsdLoader.h"
#include "SvgLoader.h"
#include "ExtraImageLoader.h"
#include "LayerPanel.h"
#include "ImageEffects.h"
#include "MetadataPanel.h"
#include "DisplayFrame.h"
#include "RawImageLoader.h"
#include "RotateLossless.h"
#include "SaveMetadata.h"
#include "SettingsDialog.h"
#include "Theme.h"
#include "ThumbnailBrowser.h"
#include "OverviewPanel.h"
#include "OpenPicker.h"
#include "ArchiveStore.h"   // 压缩包（ZIP/CBZ）虚拟目录：打开/标题/包内解码
#include "ZipArchive.h"
#include "Wallpaper.h"
// 360° 全景（派单 2026-11-20）：识别在主程序、渲染在独立组件进程。
#include "PanoChip.h"
#include "PanoExtension.h"
#include "PanoMetadata.h"
#include "LivePhotoChip.h"
#include "LivePlayback.h"
#include "LivePhotoExtension.h"
#include "LivePhotoMetadata.h"
#include "HdrExrDecode.h"

// 版本号由 CMakeLists 的 project(VERSION ...) 注入（见 SOLEVIEW_VERSION），
// 这里只做兜底，避免脱离 CMake 直接编译时报未定义。
#ifndef SOLEVIEW_VERSION
#ifdef QUIKVIEW_VERSION
#define SOLEVIEW_VERSION QUIKVIEW_VERSION
#else
#define SOLEVIEW_VERSION "0.0.0"
#endif
#endif

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX   // Qt 的 os_defines.h 已经定义过，避免重定义告警
#endif
#include <windows.h>
#include <imm.h>
#include <shlobj.h>
#include <psapi.h>   // GetProcessMemoryInfo：archreport 的内存峰值取证
namespace {
inline qint64 processRssBytes()
{
    PROCESS_MEMORY_COUNTERS pmc{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<qint64>(pmc.WorkingSetSize);
    }
    return -1;
}
inline qint64 processCpuTime100ns()
{
    FILETIME created{}, exited{}, kernel{}, user{};
    if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
        const auto ft = [](const FILETIME &f) {
            return (static_cast<qint64>(f.dwHighDateTime) << 32)
                   | static_cast<qint64>(f.dwLowDateTime);
        };
        return ft(kernel) + ft(user);
    }
    return -1;
}
}
#else
namespace {
inline qint64 processRssBytes() { return -1; }
inline qint64 processCpuTime100ns() { return -1; }
}
#endif

namespace {
// 深度查找子菜单（右键菜单 2026-11-14 起为三层收纳结构，探针按动作指针或
// 文案定位子菜单必须递归）；匹配函数命中即返回该 QMenu，找不到返回 nullptr。
static QMenu *findSubmenuDeep(const QList<QAction *> &acts,
                              const std::function<bool(QMenu *)> &match)
{
    for (QAction *a : acts) {
        if (!a->menu()) {
            continue;
        }
        QMenu *sub = a->menu();
        if (match(sub)) {
            return sub;
        }
        if (QMenu *deep = findSubmenuDeep(sub->actions(), match)) {
            return deep;
        }
    }
    return nullptr;
}

QList<QAction *> appMenuBodyActions(QMenu *m)
{
    QList<QAction *> out;
    for (QAction *a : m->actions()) {
        if (!CtxMenu::isQuickSpacer(a)) {
            out.append(a);
        }
    }
    return out;
}
} // namespace

// 使用隔离的实况组件和临时素材，核对真实控件点击、缩放几何、自动收回与换图。
void MainWindow::smokeInlineLive(bool uninterrupted)
{
    QFile file(QStringLiteral("Temp/live-assert.txt"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream out(&file);
    auto wait = [](auto ready, int timeout = 5000) {
        QElapsedTimer t;
        t.start();
        while (!ready() && t.elapsed() < timeout) {
            QApplication::processEvents(QEventLoop::AllEvents, 15);
            QThread::msleep(5);
        }
        return ready();
    };
    auto click = [](QWidget *widget, const QPoint &p) {
        const auto g = widget->mapToGlobal(p);
        QMouseEvent down(QEvent::MouseButtonPress, p, g, Qt::LeftButton, Qt::LeftButton, {});
        QMouseEvent up(QEvent::MouseButtonRelease, p, g, Qt::LeftButton, Qt::NoButton, {});
        QApplication::sendEvent(widget, &down);
        QApplication::sendEvent(widget, &up);
    };
    const auto status = LivePhotoExt::Manager::instance().status();
    if (!m_liveChip->isVisible() || status.state != LivePhotoExt::State::Installed
        || !status.compatible)
        return;
    const QRect initial = m_canvas->imageViewportRect();
    const auto style = m_control->style();
    const auto pano = m_pano;
    m_pano.autoEntry = true; // 同图两入口，三种底栏和胶片栏均不能遮挡。
    for (auto kind : {Chrome::ControlBar::Style::Floating, Chrome::ControlBar::Style::Capsule,
                      Chrome::ControlBar::Style::Edge}) {
        m_control->setStyle(kind);
        for (bool film : {false, true}) {
            m_browser->setExpanded(film);
            setDockVisible(false, false);
            applyChromeLayout();
            const QRect button = m_liveChip->geometry(), sphere = m_panoChip->geometry();
            setDockVisible(true, false);
            if (!m_panoChip->isVisible() || sphere != m_panoChip->geometry()
                || button != m_liveChip->geometry() || button.intersects(sphere)
                || button.intersects(m_control->geometry()) || sphere.intersects(m_control->geometry())
                || (film && (button.intersects(m_browser->geometry()) || sphere.intersects(m_browser->geometry()))))
                return;
        }
    }
    m_browser->setExpanded(false);
    m_pano = pano;
    m_control->setStyle(style);
    applyChromeLayout();
    out << "dock clear" << Qt::endl;
    int frames = 0;
    QString failure;
    QObject guard;
    connect(m_livePlayback, &LivePlayback::frameReady, &guard, [&] { ++frames; });
    connect(m_livePlayback, &LivePlayback::finished, &guard, [&](const QString &error) {
        failure = error;
        out << "end " << error << Qt::endl;
    });
    QElapsedTimer elapsed;
    elapsed.start();
    click(m_liveChip, m_liveChip->rect().center());
    if (!wait([&] { return frames >= 2 || !m_livePlayback->active(); }) || frames < 2
        || !m_liveBar->isVisible() || m_liveChip->isVisible()
        || m_liveBar->geometry().intersects(m_control->geometry()))
        return;
    if (uninterrupted) {
        const QSize video = m_livePlayback->frame().size();
        out << "photo=" << initial.width() << "x" << initial.height()
            << " frame=" << video.width() << "x" << video.height()
            << " ready_ms=" << elapsed.elapsed() << Qt::endl;
        if (wait([&] { return !m_livePlayback->active(); }, 15000) && failure.isEmpty()
            && m_liveChip->isVisible() && !m_liveBar->isVisible()
            && m_canvas->imageViewportRect() == initial && frames > 2)
            out << "auto-return frames=" << frames << " total_ms=" << elapsed.elapsed() << " PASS" << Qt::endl;
        return;
    }
    click(m_liveBar, m_liveBar->playButtonRect().center());
    if (m_livePlayback->playing())
        return;
    const int before = frames;
    click(m_liveBar, m_liveBar->sliderRect().center());
    if (!wait([&] { return frames > before; }) || m_livePlayback->playing())
        return;
    out << "paused at " << m_livePlayback->index() << "/" << m_livePlayback->count() << Qt::endl;
    grab().save(QStringLiteral("Temp/live-paused.png"));
    const int middle = m_livePlayback->index();
    auto seekPaused = [&](int target) {
        m_livePlayback->seek(target);
        return wait([&] { return m_livePlayback->index() == target; })
               && m_livePlayback->active() && !m_livePlayback->playing();
    };
    if (!seekPaused(m_livePlayback->count() - 1) || !seekPaused(0))
        return;
    m_livePlayback->step(1);
    m_livePlayback->step(1);
    if (!wait([&] { return m_livePlayback->index() == 2; }) || !seekPaused(middle))
        return;
    click(m_liveBar, m_liveBar->playButtonRect().center());
    if (!wait([&] { return !m_livePlayback->active(); }) || !failure.isEmpty()
        || !m_liveChip->isVisible() || m_liveBar->isVisible()
        || m_canvas->imageViewportRect() != initial || frames <= before + 1)
        return;
    out << "auto-return frames=" << frames << Qt::endl;
    click(m_liveChip, m_liveChip->rect().center());
    if (!wait([&] { return m_liveBar->isVisible(); }))
        return;
    QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(this, &esc);
    if (m_livePlayback->active() || !m_liveChip->isVisible() || m_liveBar->isVisible())
        return;
    click(m_liveChip, m_liveChip->rect().center());
    if (!wait([&] { return m_liveBar->isVisible(); }) || m_dir->count() < 2)
        return;
    jumpFromSlider((m_dir->index() + 1) % m_dir->count());
    if (wait([&] { return m_currentPath == m_displayedPath; })
        && !m_livePlayback->active() && !m_liveChip->isVisible() && !m_liveBar->isVisible())
        out << "PASS" << Qt::endl;
}

// 冒烟自动化：单命令驱动（--smoke next10 等）。命令在首图就绪后由 main() 调度。
void MainWindow::runSmokeCommand(const QString &cmd)
{
    const QString c = cmd.trimmed();
    if (c == QLatin1String("next"))            onNext();
    else if (c == QLatin1String("prev"))       onPrev();
    else if (c == QLatin1String("next10"))     onNext10();
    else if (c == QLatin1String("prev10"))     onPrev10();
    else if (c == QLatin1String("first"))      onFirst();
    else if (c == QLatin1String("last"))       onLast();
    else if (c == QLatin1String("nextfolder")) onNextFolder();
    else if (c == QLatin1String("prevfolder")) onPrevFolder();
    // dockpos[:out] —— 报「更多」按钮的全局中心与 DPR，桌面点击取证用。
    else if (c.startsWith(QLatin1String("dockpos"))) {
        const QString prefix = QStringLiteral("dockpos:");
        const QString out = c.startsWith(prefix) ? c.mid(prefix.size()).trimmed()
                                                 : QStringLiteral("Temp/dock-pos.txt");
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            const QRect r = m_control ? m_control->moreButtonRect() : QRect();
            const QPoint g = (m_control && !r.isNull())
                                 ? m_control->mapToGlobal(r.center()) : QPoint(-1, -1);
            QTextStream ts(&f);
            ts << "win=" << frameGeometry().x() << "," << frameGeometry().y() << ","
               << width() << "x" << height()
               << " moreGlobal=" << g.x() << "," << g.y()
               << " dpr=" << devicePixelRatioF()
               << " screen=" << QGuiApplication::primaryScreen()->geometry().width() << "x"
               << QGuiApplication::primaryScreen()->geometry().height() << "\n";
        }
    }
    // qactivate —— 把窗口提到前台（焦点/Esc 回收只有活动窗口才成立）。
    else if (c == QLatin1String("qactivate")) {
        raise();
        activateWindow();
    }
    // winsize:WxH —— 底栏收纳验收：改窗口客户区尺寸，触发真实 resizeEvent 重排。
    else if (c.startsWith(QLatin1String("winsize:"))) {
        const QStringList a = c.mid(8).split(QLatin1Char('x'));
        if (a.size() == 2 && a.at(0).toInt() > 0 && a.at(1).toInt() > 0) {
            resize(a.at(0).toInt(), a.at(1).toInt());
            applyChromeLayout();
        }
    }
    // dockdump[:out] —— 档位/可用宽/实际宽/隐藏动作/更多按钮/播放栏一次落盘（追加行）。
    else if (c.startsWith(QLatin1String("dockdump"))) {
        const QString out = c.startsWith(QLatin1String("dockdump:"))
                                ? c.mid(9).trimmed() : QStringLiteral("Temp/dock-tiers.txt");
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "label=" << qEnvironmentVariable("QUIKVIEW_PROBE_LABEL")
               << " win=" << width() << "x" << height()
               << " borderless=" << (m_pictureBorderless.has_value() ? 1 : 0)
               << " " << (m_control ? m_control->layoutDump() : QStringLiteral("control=0"))
               << " playbar=" << (m_playBar && m_playBar->isVisible() ? 1 : 0)
               << " moremenu=" << (m_dockMoreMenu && m_dockMoreMenu->isVisible() ? 1 : 0);
            if (auto *menu = qobject_cast<StyledMenu *>(m_dockMoreMenu.data())) {
                for (const auto *action : menu->actions()) {
                    if (!action->isSeparator())
                        ts << " |" << menu->displayLabel(action) << " " << menu->displayShortcut(action);
                }
            }
            ts << "\n";
        }
    }
    // dockmore —— 从「更多」按钮真实弹菜单（菜单可达性与截图取证）。
    else if (c == QLatin1String("dockmore")) {
        const QRect r = m_control ? m_control->moreButtonRect() : QRect();
        if (m_control && !r.isNull()) {
            showDockMoreMenu(m_control->mapToGlobal(r.center()));
        }
    }
    // dockenter —— 在「更多」上按回车，验证键盘入口能重新弹出菜单。
    else if (c == QLatin1String("dockenter")) {
        if (m_control) {
            QKeyEvent down(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(m_control, &down);
            QKeyEvent up(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(m_control, &up);
        }
    }
    // dockmoreesc —— 弹菜单后 80ms 对活动弹层发 Esc，随后由 dockfocus 取证焦点回收。
    else if (c == QLatin1String("dockmoreesc")) {
        const QRect r = m_control ? m_control->moreButtonRect() : QRect();
        if (m_control && !r.isNull()) {
            showDockMoreMenu(m_control->mapToGlobal(r.center()));
            QTimer::singleShot(80, this, []() {
                if (QWidget *popup = QApplication::activePopupWidget()) {
                    QKeyEvent ev(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                    QApplication::sendEvent(popup, &ev);
                }
            });
        }
    }
    // dockfocus[:out] —— 键盘焦点是否回到「更多」（Esc 关菜单后的唯一正确落点）。
    else if (c.startsWith(QLatin1String("dockfocus"))) {
        const bool direct = c.startsWith(QLatin1String("dockfocusnow"));
        if (direct && m_control) {
            m_control->focusMore();
        }
        const QString prefix = direct ? QStringLiteral("dockfocusnow:")
                                      : QStringLiteral("dockfocus:");
        const QString out = c.startsWith(prefix) ? c.mid(prefix.size()).trimmed()
                                                 : QStringLiteral("Temp/dock-focus.txt");
        QFile f(out.isEmpty() ? QStringLiteral("Temp/dock-focus.txt") : out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "moreFocus=" << (m_control && m_control->moreFocusHeld() ? 1 : 0)
               << " direct=" << (direct ? 1 : 0)
               << " menuOpen=" << (m_dockMoreMenu && m_dockMoreMenu->isVisible() ? 1 : 0)
               << " tier=" << (m_control ? m_control->tierLevel() : -1)
               << " fw=" << (window()->focusWidget()
                                    ? window()->focusWidget()->metaObject()->className()
                                    : "none")
               << " " << (m_control ? m_control->layoutDump() : QString()) << "\n";
        }
    }
    // burst:<next|prev>:<次数>:<间隔ms> —— 进程内快速连发，模拟按住方向键翻页。
    // 用冒号分隔：--smoke 本身用逗号拆命令，逗号会把一条 burst 拆成多条。
    // 走真实 onNext/onPrev 路径（含 loadAsync 的 input 打点），不绕过任何调度逻辑；
    // 现有 --smoke 每条命令固定 1.3s 间隔，测不出「连按/快速反向」的真实节奏。
    else if (c.startsWith(QLatin1String("burst:"))) {
        const QStringList a = c.mid(6).split(QLatin1Char(':'));
        const QString dir = a.value(0);
        const int n = a.value(1).toInt();
        const int gap = a.value(2).toInt();
        if ((dir == QLatin1String("next") || dir == QLatin1String("prev"))
            && n > 0 && gap > 0) {
            m_flipMode = dir;
            auto *timer = new QTimer(this);
            auto *count = new int(0);
            connect(timer, &QTimer::timeout, this, [this, timer, count, dir, n]() {
                if (*count >= n) {
                    timer->stop();
                    timer->deleteLater();
                    delete count;
                    m_flipMode = QStringLiteral("load");
                    return;
                }
                ++(*count);
                if (dir == QLatin1String("prev")) onPrev();
                else onNext();
            });
            timer->start(gap);
        }
    }
    // jseq:<页码1>:<页码2>:…:<间隔ms> —— 进程内连续显式跳转，模拟滑杆落点/首尾/
    // 快速反向。最后一段是间隔；每步走 jumpTo（cancelPending + loadAsync），
    // 与真实跳转同一条路径，用来验证「新目标不必等旧任务解完」。
    else if (c.startsWith(QLatin1String("jseq:"))) {
        const QStringList a = c.mid(5).split(QLatin1Char(':'));
        if (a.size() >= 2 && m_dir && m_dir->isValid()) {
            const int gap = a.last().toInt();
            const QStringList pages = a.mid(0, a.size() - 1);
            if (gap > 0 && !pages.isEmpty()) {
                m_flipMode = QStringLiteral("jump");
                auto *idx = new int(0);
                auto *timer = new QTimer(this);
                connect(timer, &QTimer::timeout, this, [this, timer, idx, pages, gap]() {
                    if (*idx >= pages.size()) {
                        timer->stop();
                        timer->deleteLater();
                        delete idx;
                        m_flipMode = QStringLiteral("load");
                        return;
                    }
                    const int p = pages.at((*idx)++).toInt();
                    if (p >= 1 && p <= m_dir->count()) {
                        m_dir->setIndex(p - 1);
                        jumpTo(m_dir->current());
                    }
                });
                timer->start(gap);
            }
        }
    }
    else if (c == QLatin1String("fit"))        setZoomMode(1);
    else if (c == QLatin1String("fitwidth"))   setZoomMode(2);
    else if (c == QLatin1String("actual"))     setZoomMode(0);
    // Issue #56 取证探针（不参与产品行为）：
    // zoomset:<z>       —— 精确落到指定倍率（如 4.0 = 400%）
    // svgprobe[:out]   —— 落盘 intrinsic / 逻辑尺寸 / 栅格尺寸 / 重栅格次数
    // svgwheelburst:n  —— 同一事件循环里连续 n 档缩放，验证防抖只重解码一次
    else if (c.startsWith(QLatin1String("zoomset:"))) {
        if (m_canvas) {
            m_canvas->setZoom(c.mid(8).trimmed().toDouble());
        }
    }
    // K3 §12.2 视口取证（只读钩子 + 模拟手动平移，仅 --smoke 路径，不进产品行为）。
    else if (c.startsWith(QLatin1String("viewstate:"))) {
        const QString out = c.mid(10).trimmed();
        if (!out.isEmpty() && m_canvas) {
            QFile f(out);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                ts << m_canvas->viewStateDump();
            }
        }
    }
    else if (c.startsWith(QLatin1String("panby:"))) {
        // 用冒号分隔：--smoke 本身按逗号拆命令，逗号会把一条 panby 拆成两条。
        const QStringList a = c.mid(6).split(QLatin1Char(':'));
        if (a.size() == 2 && m_canvas) {
            m_canvas->smokePanBy(a.at(0).toInt(), a.at(1).toInt());
        }
    }
    else if (c.startsWith(QLatin1String("svgwheelburst:"))
             || c.startsWith(QLatin1String("svgprobe"))) {
        if (c.startsWith(QLatin1String("svgwheelburst:")) && m_canvas) {
            const int n = qBound(1, c.mid(14).trimmed().toInt(), 32);
            for (int i = 0; i < n; ++i) {
                // 8.0 起跳：越过视口栅格的等效倍率，确保能触发重栅格化。
                m_canvas->setZoom(8.0 + 0.5 * i);
            }
            QTimer::singleShot(600, this, [this]() { runSmokeCommand(QStringLiteral("svgprobe")); });
        } else {
            const QString out = c.startsWith(QLatin1String("svgprobe:"))
                                ? c.mid(9).trimmed() : QStringLiteral("Temp/svg-probe.txt");
            QFile f(out);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                const QSize intrinsic = SvgLoader::isSvgPath(m_currentPath)
                                        ? SvgLoader::intrinsicSizeHint(m_currentImage) : QSize();
                ts << "path=" << m_currentPath << "\n";
                ts << "intrinsic=" << intrinsic.width() << "x" << intrinsic.height() << "\n";
                ts << "logical=" << (m_canvas ? m_canvas->logicalSourceSize().width() : 0)
                   << "x" << (m_canvas ? m_canvas->logicalSourceSize().height() : 0) << "\n";
                ts << "raster=" << (m_canvas ? m_canvas->sourceRasterSize().width() : 0)
                   << "x" << (m_canvas ? m_canvas->sourceRasterSize().height() : 0) << "\n";
                ts << "zoom=" << QString::number(m_canvas ? m_canvas->zoom() : 0.0, 'f', 3) << "\n";
                ts << "reraster=" << (m_canvas ? m_canvas->vectorRasterCount() : 0) << "\n";
                ts << "pending=" << (m_canvas && m_canvas->vectorRasterPending() ? 1 : 0) << "\n";
            }
        }
    }
    // zoomtoggle —— 触发底岛缩放胶囊的点击循环（验收 42%→100%→适合 状态机）
    else if (c == QLatin1String("zoomtoggle")) onZoomCapsuleToggle();
    // focusdock —— 测试: 给底岛键盘焦点（Tab 已是信息面板快捷键, 真实用户到不了
    // 这里；Enter/Space 激活路径本身仍要可测）。岛隐藏时 setFocus 不生效，先显岛。
    else if (c == QLatin1String("focusdock")) {
        if (m_control) {
            setDockVisible(true, false);
            m_control->setFocus(Qt::TabFocusReason);
        }
    }
    else if (c == QLatin1String("zoomin"))     onZoomIn();
    else if (c == QLatin1String("zoomout"))    onZoomOut();
    // zoomassert[:out] —— 自动化冒烟断言：右键菜单「缩放工具」入口及子项默认可见，
    // 通过菜单里的真实 QAction 触发放大/缩小，等待动画后断言画布 zoom 增大/减小。
    else if (c.startsWith(QLatin1String("zoomassert"))) {
        const QString out = c.startsWith(QLatin1String("zoomassert:"))
                                ? c.mid(11).trimmed() : QStringLiteral("Temp/zoom-assert.txt");
        QStringList lines;
        bool pass = true;
        auto expect = [&](bool ok, const char *what) {
            lines << QStringLiteral("%1: %2").arg(ok ? QStringLiteral("OK") : QStringLiteral("FAIL"),
                                                 QLatin1String(what));
            if (!ok) {
                pass = false;
            }
        };
        if (m_canvas && m_currentImage.isNull() == false) {
            QMenu *menu = buildContextMenu();
            QMenu *zoomMenu = nullptr;
            QAction *ctxZoomIn = nullptr;
            QAction *ctxZoomOut = nullptr;
            bool zoomEntryVisible = false;
            std::function<void(QMenu *)> walk = [&](QMenu *m) {
                for (QAction *a : m->actions()) {
                    const QString id = a->property(CtxMenu::kIdProp).toString();
                    if (id == QLatin1String("parent_zoom")) {
                        zoomEntryVisible = a->isVisible() && !a->isSeparator();
                        zoomMenu = a->menu();
                    } else if (id == QLatin1String("zoom_in")) {
                        ctxZoomIn = a;
                    } else if (id == QLatin1String("zoom_out")) {
                        ctxZoomOut = a;
                    }
                    if (a->menu()) {
                        walk(a->menu());
                    }
                }
            };
            walk(menu);
            expect(zoomEntryVisible, "context menu parent_zoom visible");
            expect(zoomMenu != nullptr && zoomMenu->actions().size() >= 6,
                   "Zoom Tools submenu exists with >=6 actions");
            expect(ctxZoomIn != nullptr && ctxZoomIn->isVisible(), "context menu zoom_in visible");
            expect(ctxZoomOut != nullptr && ctxZoomOut->isVisible(), "context menu zoom_out visible");

            auto pump = [](int ms) {
                QElapsedTimer t;
                t.start();
                while (t.elapsed() < ms) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
                    QThread::msleep(5);
                }
            };
            const qreal z0 = m_canvas->zoom();
            if (ctxZoomIn) {
                ctxZoomIn->trigger();
            }
            pump(500);
            const qreal z1 = m_canvas->zoom();
            if (ctxZoomOut) {
                ctxZoomOut->trigger();
            }
            pump(500);
            const qreal z2 = m_canvas->zoom();
            expect(z1 > z0 * 1.001, "zoom_in action increases canvas zoom");
            expect(z2 < z1 * 0.999, "zoom_out action decreases canvas zoom");
            // 同路径的快帧、高清和窗口缩放都要保留宽度模式与阅读位置。
            if (qApp->platformName() == QLatin1String("offscreen")) {
                const auto fullWidth = [&] {
                    return m_canvas->isFitToWidth()
                           && qAbs(m_canvas->imageViewportRect().width()
                                   - m_canvas->viewport()->width()) <= 1;
                };
                actFitWidth->trigger();
                QImage preview(240, 420, QImage::Format_RGB32);
                preview.fill(Qt::darkBlue);
                onFullReady(m_currentPath, preview, true);
                expect(fullWidth(), "fit-width on preview");
                m_canvas->centerImageAt(QPointF(0.5, 0.6));
                const auto center = m_canvas->viewCenterNormalized();
                QImage full(960, 1680, QImage::Format_RGB32);
                full.fill(Qt::blue);
                onFullReady(m_currentPath, full, false);
                expect(fullWidth(), "fit-width on full-resolution upgrade");
                expect(qAbs(m_canvas->viewCenterNormalized().y() - center.y()) < 0.005,
                       "upgrade keeps reading position");
                const auto top = m_canvas->mapToScene(QPoint(0, 0)).y();
                resize(width() - 160, height() - 60);
                expect(fullWidth(), "fit-width after resize");
                expect(qAbs(m_canvas->mapToScene(QPoint(0, 0)).y() - top) <= 2,
                       "resize keeps reading position");
            }
            lines << QStringLiteral("zoom0=%1 zoom1=%2 zoom2=%3")
                         .arg(QString::number(z0, 'f', 6),
                              QString::number(z1, 'f', 6),
                              QString::number(z2, 'f', 6));
            delete menu;
        } else {
            expect(false, "canvas/image ready for zoom assert");
        }
        lines << (pass ? QStringLiteral("RESULT: PASS") : QStringLiteral("RESULT: FAIL"));
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
            f.write(lines.join(QLatin1Char('\n')).toUtf8() + '\n');
        }
    }
    else if (c == QLatin1String("rotateleft")) onRotateLeft();
    else if (c == QLatin1String("rotateright")) onRotateRight();
    // savelossless —— 走底栏「无损保存」按钮同一条写回链路（手动模式取证）。
    else if (c == QLatin1String("savelossless")) trySaveLossless();
    // savemode:<0|1|2> —— 运行态切换旋转保存方式（设置页下拉同键）。
    else if (c.startsWith(QLatin1String("savemode:"))) {
        const int mode = c.mid(9).toInt();
        Config::instance().setRotateSaveMode(mode);
        updateSavePendingUi();
    }
    // savedump[:out] —— #6 取证：模式 / 待保存 / 方向基线 / 合成方向 / 探针原因 /
    // 最近提示 / 底栏布局一次落盘。
    else if (c.startsWith(QLatin1String("savedump"))) {
        const QString out = c.startsWith(QLatin1String("savedump:"))
                                ? c.mid(9).trimmed() : QStringLiteral("Temp/save-dump.txt");
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            const RotateLossless::Probe probe = RotateLossless::probe(m_currentPath);
            QTextStream ts(&f);
            ts << "label=" << qEnvironmentVariable("QUIKVIEW_PROBE_LABEL")
               << " mode=" << Config::instance().rotateSaveMode()
               << " pending=" << (m_rotateSavePending ? 1 : 0)
               << " fileOrient=" << m_fileOrientation
               << " composed=" << m_composedOrientation
               << " netRot=" << m_netRotation
               << " flipH=" << (m_flipH ? 1 : 0)
               << " flipV=" << (m_flipV ? 1 : 0)
               << " probe=" << probe.reason
               << " toast=" << (m_toast ? m_toast->lastMessage() : QString())
               << " " << (m_control ? m_control->layoutDump() : QStringLiteral("control=0"))
               << "\n";
        }
    }
    else if (c == QLatin1String("slideshow"))  actSlideshow->trigger();
    // lockon / lockoff —— 锁定窗口大小开关（与视图菜单勾选项走同一条槽：
    // 落盘 + 落/解约束 + toast，不绕过配置）
    else if (c == QLatin1String("lockon"))     onToggleWindowSizeLock(true);
    else if (c == QLatin1String("lockoff"))    onToggleWindowSizeLock(false);
    // lockreport[:out] —— 锁定取证：配置真值 / 是否挂着固定尺寸 / 实际窗口尺寸一次写盘。
    // 拖拽/最大化试验后读 locked=1 fixed=1 且 w/h 未变即证约束生效。
    else if (c.startsWith(QLatin1String("lockreport"))) {
        QString out = QStringLiteral("Temp/lock-report.txt");
        if (c.startsWith(QLatin1String("lockreport:"))) {
            out = c.mid(11).trimmed();
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "lock=" << (Config::instance().lockWindowSize() ? 1 : 0)
               << " locked=" << (m_windowSizeLocked ? 1 : 0)
               << " fixed=" << ((minimumSize() == maximumSize()) ? 1 : 0)
               << " w=" << width() << " h=" << height()
               << " min=" << minimumWidth() << 'x' << minimumHeight()
               << " max=" << maximumWidth() << 'x' << maximumHeight()
               << " hint=" << m_lockSizeHint.width() << 'x' << m_lockSizeHint.height()
               << " fullscreen=" << (isFullScreen() ? 1 : 0)
               << " maximized=" << (isMaximized() ? 1 : 0)
               << " fit=" << (Config::instance().fitWindowToImage() ? 1 : 0)
               << "\n";
        }
    }
    // —— 360° 全景（派单 2026-11-20）验收命令 ——
    // panoinfo:<path> —— 同步跑一次识别，把结论落盘，识别矩阵逐行取证用。
    else if (c.startsWith(QLatin1String("panoinfo:"))) {
        const QString p = c.mid(9).trimmed();
        const Pano::Info info = Pano::probeFile(p);
        QString out = QStringLiteral("Temp/pano-probe.txt");
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "path=" << p << "\n"
               << "kind=" << Pano::kindName(info.kind) << "\n"
               << "auto=" << (info.autoEntry ? 1 : 0) << " manual="
               << (info.manualEntry ? 1 : 0) << "\n"
               << "heading=" << info.heading << " pitch=" << info.pitch
               << " fov=" << info.fov << "\n"
               << "detail=" << info.detail << "\n---\n";
        }
    }
    // panoopen —— 走入口真实链路（未装会定位「设置 → 扩展」，已装拉起组件进程）
    else if (c == QLatin1String("panoopen")) {
        onOpenPano();
    }
    // panochip[:out] —— 当前图入口的真实可见性与几何，落盘供布局核对
    else if (c.startsWith(QLatin1String("panochip"))) {
        QString out = QStringLiteral("Temp/pano-chip.txt");
        if (c.startsWith(QLatin1String("panochip:")))
            out = c.mid(9).trimmed();
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "path=" << m_panoPath << " displayed=" << m_displayedPath << "\n"
               << "kind=" << Pano::kindName(m_pano.kind)
               << " auto=" << (m_pano.autoEntry ? 1 : 0)
               << " manual=" << (m_pano.manualEntry ? 1 : 0) << "\n"
               << "chip_visible=" << (m_panoChip && m_panoChip->isVisible() ? 1 : 0)
               << " geo=" << (m_panoChip ? QStringLiteral("%1,%2 %3x%4")
                                                 .arg(m_panoChip->x()).arg(m_panoChip->y())
                                                 .arg(m_panoChip->width()).arg(m_panoChip->height())
                                               : QStringLiteral("-"))
               << " focusp=" << (m_panoChip ? static_cast<int>(m_panoChip->focusPolicy()) : -1)
               << " canvasfocus=" << (m_canvas && m_canvas->hasFocus() ? 1 : 0) << "\n";
        }
    }
    // extstatus[:out] —— 组件状态快照（安装前后对照、回执证据）
    else if (c.startsWith(QLatin1String("extstatus"))) {
        QString out = QStringLiteral("Temp/ext-status.txt");
        if (c.startsWith(QLatin1String("extstatus:")))
            out = c.mid(10).trimmed();
        const PanoExt::Status st = PanoExt::Manager::instance().status();
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "state="
               << (st.state == PanoExt::State::Installed    ? "installed"
                   : st.state == PanoExt::State::Installing ? "installing"
                   : st.state == PanoExt::State::Failed     ? "failed"
                                                            : "not-installed")
               << " version=" << st.version << " compatible=" << (st.compatible ? 1 : 0)
               << " percent=" << st.percent << "\n"
               << "path=" << st.path << "\n"
               << "source=" << PanoExt::Manager::instance().sourceUrl() << "\n"
               << "error=" << st.error << "\n";
        }
    }
    else if (c == QLatin1String("extinstall")) {
        PanoExt::Manager::instance().startInstall();
    }
    else if (c == QLatin1String("extcancel")) {
        PanoExt::Manager::instance().cancelInstall();
    }
    else if (c == QLatin1String("extuninstall")) {
        QString error;
        const bool ok = PanoExt::Manager::instance().uninstall(&error);
        m_lastLoadError = ok ? QStringLiteral("uninstalled") : error;
    }
    // —— 实况照片（B1 / Issue #12）验收命令 ——
    // liveinfo:<path> —— 同步跑一次探测，结论追加落盘，识别矩阵逐行取证用。
    else if (c.startsWith(QLatin1String("liveinfo:"))) {
        const QString p = c.mid(9).trimmed();
        const LivePhoto::Info info = LivePhoto::probeFile(p);
        QFile f(QStringLiteral("Temp/live-probe.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "path=" << p << "\n"
               << "live=" << (info.live ? 1 : 0) << " kind=" << LivePhoto::kindName(info.kind)
               << " source=" << LivePhoto::sourceName(info.source) << "\n"
               << "flavor=" << info.flavor << " offset=" << info.videoOffset
               << " size=" << info.videoSize << "\n"
               << "detail=" << info.detail << "\n---\n";
        }
    }
    // livechip[:out] —— 实况入口的真实可见性、几何与焦点策略，布局核对用。
    else if (c.startsWith(QLatin1String("livechip"))) {
        QString out = QStringLiteral("Temp/live-chip.txt");
        if (c.startsWith(QLatin1String("livechip:")))
            out = c.mid(9).trimmed();
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "path=" << m_livePath << " displayed=" << m_displayedPath << "\n"
               << "live=" << (m_live.valid() ? 1 : 0) << " flavor=" << m_live.flavor << "\n"
               << "chip_visible=" << (m_liveChip && m_liveChip->isVisible() ? 1 : 0)
               << " geo=" << (m_liveChip ? QStringLiteral("%1,%2 %3x%4")
                                               .arg(m_liveChip->x()).arg(m_liveChip->y())
                                               .arg(m_liveChip->width()).arg(m_liveChip->height())
                                             : QStringLiteral("-"))
               << " focusp=" << (m_liveChip ? static_cast<int>(m_liveChip->focusPolicy()) : -1)
               << " pano_visible=" << (m_panoChip && m_panoChip->isVisible() ? 1 : 0)
               << " pano_geo=" << (m_panoChip ? QStringLiteral("%1,%2 %3x%4")
                                                    .arg(m_panoChip->x()).arg(m_panoChip->y())
                                                    .arg(m_panoChip->width()).arg(m_panoChip->height())
                                                  : QStringLiteral("-"))
               << "\n";
        }
    }
    // liveextstatus[:out] —— 实况组件状态快照（安装前后对照、回执证据）。
    else if (c.startsWith(QLatin1String("liveextstatus"))) {
        QString out = QStringLiteral("Temp/live-ext-status.txt");
        if (c.startsWith(QLatin1String("liveextstatus:")))
            out = c.mid(15).trimmed();
        const LivePhotoExt::Status st = LivePhotoExt::Manager::instance().status();
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "state="
               << (st.state == LivePhotoExt::State::Installed    ? "installed"
                   : st.state == LivePhotoExt::State::Installing ? "installing"
                   : st.state == LivePhotoExt::State::Failed     ? "failed"
                                                                 : "not-installed")
               << " version=" << st.version << " compatible=" << (st.compatible ? 1 : 0)
               << " percent=" << st.percent << "\n"
               << "path=" << st.path << "\n"
               << "source=" << LivePhotoExt::Manager::instance().sourceUrl() << "\n"
               << "error=" << st.error << "\n";
        }
    }
    else if (c == QLatin1String("liveextinstall")) {
        LivePhotoExt::Manager::instance().startInstall();
    }
    else if (c == QLatin1String("liveextcancel")) {
        LivePhotoExt::Manager::instance().cancelInstall();
    }
    else if (c == QLatin1String("liveextuninstall")) {
        QString error;
        const bool ok = LivePhotoExt::Manager::instance().uninstall(&error);
        m_lastLoadError = ok ? QStringLiteral("uninstalled") : error;
    }
    // liveopen —— 走入口真实链路（未装会定位「设置 → 扩展」，已装原位播放）
    else if (c == QLatin1String("liveopen")) {
        onOpenLive();
    }
    else if ((c == QLatin1String("liveassert") || c == QLatin1String("livecycle"))
             && qApp->platformName() == QLatin1String("offscreen")) {
        smokeInlineLive(c == QLatin1String("livecycle"));
    }
    else if (c == QLatin1String("historyassert") && qApp->platformName() == QLatin1String("offscreen")) {
        QFile file(QStringLiteral("Temp/history-assert.txt"));
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text) || m_dir->count() < 8)
            return;
        QTextStream out(&file);
        const auto paths = m_dir->files();
        const int start = m_dir->index();
        m_control->pagePreviewRequested((start + 1) % paths.size() + 1);
        if (!m_history.jumps().isEmpty())
            return;
        for (int i = 1; i <= 7; ++i)
            m_control->pageRequested((start + i) % paths.size() + 1);
        const auto target = paths.at((start + 6) % paths.size());
        if (m_history.jumps().size() != 6 || m_history.jumps().first() != target
            || m_history.jumps().contains(paths.at(start)))
            return;
        out << "six origins, no previews" << Qt::endl;
        setDockVisible(true, false);
        const QPoint p = m_control->sliderRect().center();
        QMouseEvent right(QEvent::MouseButtonPress, p, m_control->mapToGlobal(p),
                          Qt::RightButton, Qt::RightButton, {});
        QApplication::sendEvent(m_control, &right);
        auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
        if (!menu || menu->actions().size() != 6)
            return;
        menu->actions().first()->trigger();
        menu->close();
        if (m_currentPath != target || m_history.jumps().first() != paths.at((start + 7) % paths.size()))
            return;
        out << "back and forward" << Qt::endl;
        const auto opened = Config::instance().recentFiles();
        BrowseHistory memory;
        memory.enter(QStringLiteral("folder"), false);
        for (const auto &path : paths)
            memory.visit(path);
        memory.visit(paths.first());
        const auto recent = memory.recent(opened);
        if (recent.first() != paths.first() || recent.count(paths.first()) != 1 || recent.size() > 10)
            return;
        memory.jump(paths[0], paths[1]);
        memory.enter(QStringLiteral("temporary"), true);
        memory.visit(QStringLiteral("transient"));
        if (memory.jumps().isEmpty() && memory.recent(opened) == recent)
            out << "PASS" << Qt::endl;
    }
    // liveexport:<dest> —— 当前图直接无损导出到 dest（不开保存框），结果落盘。
    else if (c.startsWith(QLatin1String("liveexport:"))) {
        const QString dest = c.mid(11).trimmed();
        const QString src = !m_displayedPath.isEmpty() ? m_displayedPath : m_currentPath;
        LivePhoto::Info info = (m_live.valid() && m_livePath == src) ? m_live
                                                                    : LivePhoto::probeFile(src);
        QString error;
        const bool ok = LivePhoto::extractVideoToFile(info, dest, &error);
        QFile f(QStringLiteral("Temp/live-export.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "src=" << src << "\n" << "dest=" << dest << "\n"
               << "ok=" << (ok ? 1 : 0) << " error=" << error << "\n---\n";
        }
    }
    // extpage —— 直接定位「设置 → 扩展」组件行（截图与深连取证用）
    else if (c == QLatin1String("extpage")) {
        onSettings();
        if (auto *dlg = qobject_cast<SettingsDialog *>(m_settingsDlg.data()))
            dlg->focusExtensionsPage();
        // 行内几何落到 Temp/ext-row.txt：组件行的文字列是否被挤成窄条，
        // 光看截图容易误判，这里直接量。
        QTimer::singleShot(300, this, [this]() {
            if (!m_settingsDlg)
                return;
            QFile f(QStringLiteral("Temp/ext-row.txt"));
            if (!f.open(QIODevice::WriteOnly | QIODevice::Text))
                return;
            QTextStream ts(&f);
            const auto labels = m_settingsDlg->findChildren<QLabel *>(QStringLiteral("rowLabel"));
            for (QLabel *l : labels) {
                if (!l->text().contains(QStringLiteral("360")))
                    continue;
                auto *row = l->parentWidget();
                ts << "row=" << row->width() << "x" << row->height() << " label="
                   << l->width() << "x" << l->height() << " text=" << l->text() << "\n";
                for (QWidget *w : row->findChildren<QWidget *>()) {
                    if (!w->objectName().isEmpty())
                        ts << "  child " << w->objectName() << " " << w->width() << "x"
                           << w->height() << "\n";
                }
            }
        });
    }
    // resize:WxH —— 模拟用户拖窗口改变尺寸（验收「调窗口不打回适合窗口」）
    else if (c.startsWith(QLatin1String("resize:"))) {
        const QStringList wh = c.mid(7).split(QLatin1Char('x'));
        if (wh.size() == 2) {
            const int rw = wh[0].toInt();
            const int rh = wh[1].toInt();
            if (rw > 200 && rh > 200) {
                resize(rw, rh);
            }
        }
    }
    else if (c.startsWith(QLatin1String("sort:"))) {
        bool ok = false;
        const int mode = c.mid(5).toInt(&ok);
        if (ok) {
            switch (mode) {
            case 0: actSortName->trigger(); break;
            case 1: actSortTime->trigger(); break;
            case 2: actSortSize->trigger(); break;
            case 3: actSortType->trigger(); break;
            default: break;
            }
        }
    }
    else if (c == QLatin1String("sortdesc"))   actSortDesc->toggle();
    // groupon / groupoff / showraw / showjpg —— RAW+JPG 分组显示开关（验收探针，
    // 与右键菜单勾选项走同一条槽，不绕过配置落盘与列表重建）。
    else if (c == QLatin1String("groupon"))    onToggleGroupRawJpg(true);
    else if (c == QLatin1String("groupoff"))   onToggleGroupRawJpg(false);
    else if (c == QLatin1String("showraw"))    onToggleGroupShowRaw(true);
    else if (c == QLatin1String("showjpg"))    onToggleGroupShowRaw(false);
    else if (c == QLatin1String("browser")) {
        toggleBrowserPanel();
    }
    // overview / ovselect:N / ovopen / ovesc —— 图片总览验收探针。
    else if (c == QLatin1String("overview")) {
        toggleOverview();
    }
    else if (c.startsWith(QLatin1String("ovselect:")) && m_overview) {
        const int index = c.mid(9).toInt();
        if (index >= 0 && index < (m_dir ? m_dir->count() : 0)) {
            m_overview->setCurrent(index);
            if (m_control) m_control->setPage(pageForIndex(index), m_dir->count());
        }
    }
    else if (c == QLatin1String("ovzoomin") && m_overview && m_overview->isVisible()) {
        // 验收探针：走与底栏/快捷键相同的 onZoomIn 分流路径，放大缩略图一档。
        onZoomIn();
    }
    else if (c == QLatin1String("ovzoomout") && m_overview && m_overview->isVisible()) {
        onZoomOut();
    }
    // ovwheel:up|down[:ctrl] —— 总览滚轮验收探针：构造真实 QWheelEvent 送进网格。
    // 带 ctrl 走 Ctrl+滚轮改档分支；不带 ctrl 用于对照「仍只滚网格、不改档」。
    else if (c.startsWith(QLatin1String("ovwheel:")) && m_overview && m_overview->isVisible()) {
        const QStringList a = c.mid(8).split(QLatin1Char(':'));
        const int dy = (a.value(0) == QLatin1String("up")) ? 120 : -120;
        const bool ctrl = (a.value(1) == QLatin1String("ctrl"));
        const QPointF local(m_overview->width() / 2.0, m_overview->height() / 2.0);
        QWheelEvent ev(local, m_overview->mapToGlobal(local.toPoint()), QPoint(0, 0),
                       QPoint(0, dy), Qt::NoButton,
                       ctrl ? Qt::ControlModifier : Qt::NoModifier,
                       Qt::NoScrollPhase, false);
        QApplication::sendEvent(m_overview, &ev);
    }
    else if (c == QLatin1String("ovopen") && m_overview && m_overview->isVisible()) {
        const int index = m_overview->currentIndex();
        if (index >= 0) {
            closeOverview();
            onActivateImage(index);
        }
    }
    else if (c == QLatin1String("ovesc")) {
        closeOverview();
    }
    else if (c == QLatin1String("minimapstate")) {
        QFile f(QStringLiteral("Temp/minimap-state.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            const QRect mr = m_canvas ? m_canvas->minimapRect() : QRect();
            const QRectF hl = m_canvas ? m_canvas->minimapHighlightRect() : QRectF();
            ts << "visible=" << (m_canvas && m_canvas->minimapVisible() ? 1 : 0)
               << " zoom=" << (m_canvas ? m_canvas->zoom() : 0.0)
               << " rect=" << mr.x() << "," << mr.y() << "," << mr.width() << "," << mr.height()
               << " hl=" << hl.x() << "," << hl.y() << "," << hl.width() << "," << hl.height()
               << "\n";
        }
    }
    else if (c.startsWith(QLatin1String("minimapjump:"))) {
        const QStringList parts = c.mid(12).split(QLatin1Char(':'));
        if (parts.size() == 2 && m_canvas) {
            m_canvas->navigateMinimapNormalized(parts[0].toDouble(), parts[1].toDouble());
        }
    }
    else if (c.startsWith(QLatin1String("renamedlg:"))) {
        const QString arg = c.mid(10);
        const int sep = arg.lastIndexOf(QLatin1Char(':'));
        if (sep > 0) {
            const QString out = arg.left(sep);
            const QString mode = arg.mid(sep + 1);
            QStringList files;
            if (m_dir) {
                for (const QString &p : m_dir->files()) {
                    if (!ArchiveStore::isEntryPath(p)) {
                        files.append(p);
                    }
                }
            }
            auto *dlg = new RenameDialog(m_currentPath, files, this);
            dlg->setAttribute(Qt::WA_DeleteOnClose);
            dlg->probeSetPattern(
                mode == QLatin1String("conflict") ? QStringLiteral("same_name")
                                                  : QStringLiteral("{name}_{index:03}"),
                true);
            dlg->show();
            QTimer::singleShot(180, dlg, [dlg, out]() {
                dlg->grab().save(out);
            });
        }
    }
    else if (c.startsWith(QLatin1String("photofolders:"))) {
        const QString out = c.mid(13).trimmed();
        onTogglePhotoFolderPanel();
        if (m_photoFolderPanel) {
            QTimer::singleShot(180, m_photoFolderPanel, [this, out]() {
                if (m_photoFolderPanel && !out.isEmpty()) {
                    m_photoFolderPanel->grab().save(out);
                }
            });
        }
    }
    else if (c == QLatin1String("ovend") && m_overview && m_overview->isVisible()) {
        // 验收探针：选中最后一张并滚到底，核对末排与文件名可见性。
        if (m_dir && m_dir->count() > 0) {
            const int last = m_dir->count() - 1;
            m_overview->setCurrent(last);
            if (m_control) {
                m_control->setPage(pageForIndex(last), m_dir->count());
            }
        }
        m_overview->scrollToEnd();
    }
    else if (c == QLatin1String("oventer") && m_overview && m_overview->isVisible()) {
        // 验收探针：走 OverviewPanel 的真实 Enter 分支（不是直接调 ovopen）。
        QKeyEvent event(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
        QApplication::sendEvent(m_overview, &event);
    }
    else if (c == QLatin1String("ovesckey") && m_overview && m_overview->isVisible()) {
        // 验收探针：走 OverviewPanel 的真实 Esc 分支。
        QKeyEvent event(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(m_overview, &event);
    }
    else if (c.startsWith(QLatin1String("ovdblclick:")) && m_overview
             && m_overview->isVisible()) {
        // 验收探针：发真实双击事件，走 OverviewPanel::mouseDoubleClickEvent。
        m_overview->probeDoubleClick(c.mid(11).toInt());
    }
    // —— 图片总览网格返工验收探针（2026-11-21 派单 §1–§3）——
    // ovmetrics —— 当前网格几何、滚动位置、选中格与页码落盘（宽/普通/窄窗对照用）
    else if (c == QLatin1String("ovmetrics")) {
        if (m_overview) {
            QFile f(QStringLiteral("Temp/overview-metrics.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                QTextStream ts(&f);
                const QPoint origin = mapToGlobal(QPoint(0, 0));
                const QRect slider = m_control
                    ? QRect(m_control->mapToGlobal(m_control->sliderRect().topLeft()),
                            m_control->sliderRect().size())
                    : QRect();
                ts << "window=" << width() << "x" << height()
                   << " at=" << origin.x() << "," << origin.y()
                   << " slider=" << slider.x() << "," << slider.y() << " "
                   << slider.width() << "x" << slider.height()
                   << " mode=" << (m_overview->isVisible() ? "overview" : "canvas")
                   << " " << m_overview->probeMetrics()
                   << " page=" << (m_control ? m_control->page() : -1) << "/"
                   << (m_dir ? m_dir->count() : -1) << "\n";
            }
        }
    }
    // ovfollow:N —— 直接让网格选中第 N 张并滚到可见（拖进度条的目标态）
    else if (c.startsWith(QLatin1String("ovfollow:")) && m_overview
             && m_overview->isVisible()) {
        m_overview->probeFollow(c.mid(9).toInt());
    }
    // —— 分组验收探针（2026-11-22 派单）——
    // ovgroup:none|date|size —— 与点菜单同一入口（点当前项即反转，故连发两次 = 反转一次）
    else if (c.startsWith(QLatin1String("ovgroup:")) && m_overview
             && m_overview->isVisible()) {
        const QString arg = c.mid(8).trimmed();
        if (arg == QLatin1String("none")) {
            m_overview->selectGroupMode(OverviewPanel::GroupMode::None);
        } else if (arg == QLatin1String("date")) {
            m_overview->selectGroupMode(OverviewPanel::GroupMode::Date);
        } else if (arg == QLatin1String("size")) {
            m_overview->selectGroupMode(OverviewPanel::GroupMode::Size);
        }
    }
    // ovgroupreset —— 退出分组回到目录顺序（等价切到「不分组」）
    else if (c == QLatin1String("ovgroupreset") && m_overview && m_overview->isVisible()) {
        m_overview->setGroupMode(OverviewPanel::GroupMode::None, false);
    }
    // ovgroupmenu —— 打开底栏「分组方式」单选菜单（配合 --screenshot-ui 抓勾与方向）
    else if (c == QLatin1String("ovgroupmenu")) {
        showOverviewGroupMenu();
    }
    // ovpos —— 当前显示顺序摘要落盘（位置 ↔ 文件名、组标题、方向）
    else if (c == QLatin1String("ovpos") && m_overview) {
        QFile f(QStringLiteral("Temp/overview-order.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << m_overview->probeMetrics() << "\n";
            if (m_dir) {
                const QStringList files = m_dir->files();
                for (int pos = 0; pos < m_overview->positionCount(); ++pos) {
                    const int idx = m_overview->fileAtPosition(pos);
                    if (idx < 0 || idx >= files.size()) continue;
                    ts << "pos=" << pos + 1 << " file=" << idx + 1 << " "
                       << QFileInfo(files.at(idx)).fileName()
                       << (idx == m_overview->currentIndex() ? "  <selected>" : "") << "\n";
                }
            }
        }
    }
    // ovkey:Left|Right|Up|Down|Home|End —— 走 OverviewPanel 真实 keyPressEvent，
    // 核对键盘导航与当前可见顺序一致。
    else if (c.startsWith(QLatin1String("ovkey:")) && m_overview && m_overview->isVisible()) {
        const QString key = c.mid(6).trimmed();
        Qt::Key code = Qt::Key_unknown;
        if (key == QLatin1String("Left")) code = Qt::Key_Left;
        else if (key == QLatin1String("Right")) code = Qt::Key_Right;
        else if (key == QLatin1String("Up")) code = Qt::Key_Up;
        else if (key == QLatin1String("Down")) code = Qt::Key_Down;
        else if (key == QLatin1String("Home")) code = Qt::Key_Home;
        else if (key == QLatin1String("End")) code = Qt::Key_End;
        if (code != Qt::Key_unknown) {
            QKeyEvent event(QEvent::KeyPress, code, Qt::NoModifier);
            QApplication::sendEvent(m_overview, &event);
        }
    }
    // ovdragpress:N / ovdragto:N / ovdragrelease —— 对底栏滑杆合成真实鼠标序列，
    // 走 ControlBar::applyPageFromX → pagePreviewRequested → 网格跟随的完整链路。
    else if (c.startsWith(QLatin1String("ovdragpress:")) && m_control && m_dir
             && m_overview && m_overview->isVisible()) {
        const int page = qBound(1, c.mid(12).toInt(), qMax(1, m_dir->count()));
        const QRect r = m_control->sliderRect();
        const qreal left = r.left() + 7.0;
        const qreal right = r.right() - 7.0;
        const int count = qMax(1, m_dir->count());
        const qreal ratio = count > 1 ? qreal(page - 1) / (count - 1) : 0.0;
        const QPoint pos(qRound(left + ratio * (right - left)), r.center().y());
        QMouseEvent press(QEvent::MouseButtonPress, pos, m_control->mapToGlobal(pos),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(m_control, &press);
    }
    else if (c.startsWith(QLatin1String("ovdragto:")) && m_control && m_dir
             && m_overview && m_overview->isVisible()) {
        const int page = qBound(1, c.mid(9).toInt(), qMax(1, m_dir->count()));
        const QRect r = m_control->sliderRect();
        const qreal left = r.left() + 7.0;
        const qreal right = r.right() - 7.0;
        const int count = qMax(1, m_dir->count());
        const qreal ratio = count > 1 ? qreal(page - 1) / (count - 1) : 0.0;
        const QPoint pos(qRound(left + ratio * (right - left)), r.center().y());
        QMouseEvent move(QEvent::MouseMove, pos, m_control->mapToGlobal(pos),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(m_control, &move);
    }
    else if (c == QLatin1String("ovdragrelease") && m_control && m_overview
             && m_overview->isVisible()) {
        const QRect r = m_control->sliderRect();
        const QPoint pos(r.center());
        QMouseEvent release(QEvent::MouseButtonRelease, pos, m_control->mapToGlobal(pos),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(m_control, &release);
    }
    else if (c == QLatin1String("filmright")) {
        QKeyEvent event(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
        QApplication::sendEvent(m_canvas, &event);
    }
    else if (c == QLatin1String("filmclick") && m_browser->isExpanded()) {
        const QPointF local(25, m_browser->height() / 2);
        const QPointF global(m_browser->mapToGlobal(local.toPoint()));
        QMouseEvent press(QEvent::MouseButtonPress, local, global,
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent release(QEvent::MouseButtonRelease, local, global,
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(m_browser, &press);
        QApplication::sendEvent(m_browser, &release);
    }
    else if (c.startsWith(QLatin1String("filmwheel:")) && m_browser->isExpanded()) {
        const QPointF local = m_browser->rect().center();
        const int delta = c.mid(10).toInt();
        QWheelEvent event(local, m_browser->mapToGlobal(local.toPoint()), QPoint(),
                          QPoint(0, delta), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(m_browser, &event);
    }
    else if (c == QLatin1String("locktop")) { if (!m_topLocked) toggleTopLock(); }
    else if (c == QLatin1String("lockdock")) { if (!m_dockLocked) toggleDockLock(); }
    else if (c == QLatin1String("unlocktop")) { if (m_topLocked) toggleTopLock(); }
    else if (c == QLatin1String("unlockdock")) { if (m_dockLocked) toggleDockLock(); }
    // dockstyle:floating|capsule|edge —— 底栏样式探针：切换后立即按新外壳重排铬件，
    // 供三档样式 × 深浅主题的截图验收使用（不写配置；未知值回落悬浮）。
    else if (c.startsWith(QLatin1String("dockstyle:"))) {
        const QString v = c.mid(10);
        if (m_control) {
            m_control->setStyle(Chrome::ControlBar::styleFromString(v));
            applyChromeLayout();
            layoutPlayBar();
        }
    }
    // topshow/tophide/dockshow/dockhide —— 联动验收探针：直接驱动显隐状态机（不走热区
    // 150ms 滞回），相位赋值与 updateTopProximity/updateDockProximity 同一套；已在目标态
    // 时不重写相位，避免动画未启动、finished 回调不复位而把相位卡在 Hiding/Showing。
    else if (c == QLatin1String("topshow")) {
        m_topHideTimer->stop();
        if (m_topPhase != ChromePhase::Visible && m_topPhase != ChromePhase::Showing) {
            setTopChromeVisible(true);
            m_topPhase = ChromePhase::Showing;
        }
    }
    else if (c == QLatin1String("tophide")) {
        m_topHideTimer->stop();
        if (m_topPhase != ChromePhase::Hidden) {
            setTopChromeVisible(false);
            m_topPhase = ChromePhase::Hiding;
        }
    }
    else if (c == QLatin1String("dockshow")) {
        m_dockHideTimer->stop();
        if (m_dockPhase != ChromePhase::Visible && m_dockPhase != ChromePhase::Showing) {
            setDockVisible(true);
            m_dockPhase = ChromePhase::Showing;
        }
    }
    else if (c == QLatin1String("dockhide")) {
        m_dockHideTimer->stop();
        if (m_dockPhase != ChromePhase::Hidden) {
            setDockVisible(false);
            m_dockPhase = ChromePhase::Hiding;
        }
    }
    // chromeflip:top|dock:<次数>:<间隔ms> —— 进程内快速反复显隐，验证浮层位移从中途
    // 位置反向续动、最终收敛到锚点（与 burst: 同一定时器套路）。
    else if (c.startsWith(QLatin1String("chromeflip:"))) {
        const QStringList a = c.mid(11).split(QLatin1Char(':'));
        const QString which = a.value(0);
        const int n = a.value(1).toInt();
        const int gap = a.value(2).toInt();
        if ((which == QLatin1String("top") || which == QLatin1String("dock"))
            && n > 0 && gap > 0) {
            auto *flipTimer = new QTimer(this);
            auto *count = new int(0);
            auto *show = new bool(true);
            connect(flipTimer, &QTimer::timeout, this, [this, flipTimer, count, show, which, n]() {
                if (*count >= n) {
                    flipTimer->stop();
                    flipTimer->deleteLater();
                    delete count;
                    delete show;
                    return;
                }
                ++(*count);
                if (which == QLatin1String("top")) {
                    m_topHideTimer->stop();
                    setTopChromeVisible(*show);
                    m_topPhase = *show ? ChromePhase::Showing : ChromePhase::Hiding;
                } else {
                    m_dockHideTimer->stop();
                    setDockVisible(*show);
                    m_dockPhase = *show ? ChromePhase::Showing : ChromePhase::Hiding;
                }
                *show = !*show;
            });
            flipTimer->start(gap);
        }
    }
    else if (c == QLatin1String("pin")) { toggleAlwaysOnTop(); }
    else if (c == QLatin1String("menuhints") || c == QLatin1String("menuhintshots")) {
        const QString out = qEnvironmentVariable("SOLEVIEW_PROBE_OUT");
        if (!out.isEmpty()) {
            QFile file(out);
            if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream report(&file);
                report.setEncoding(QStringConverter::Utf8);
                const QString shots = c == QLatin1String("menuhintshots") ? out : QString();
                MenuHintProbe::record(buildContextMenu(), "context", report, shots);
                MenuHintProbe::record(buildHamburgerMenu(), "hamburger", report, shots);
            }
        }
        QTimer::singleShot(0, qApp, &QCoreApplication::quit);
    }
    else if (c == QLatin1String("hamburger")) {
        QMenu *menu = buildHamburgerMenu();
        ViewerPopup::markTopBarMenu(menu);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(m_topBar ? m_topBar->menuAnchorGlobal()
                             : mapToGlobal(QPoint(width() - 120, 20)));
    }
    // 验收探针：导出三横（汉堡）菜单结构到 Temp/hamburger-report.txt，
    // 逐项给出 visible= 与目录 id，供断言汉堡菜单最终可见条目集合。
    else if (c == QLatin1String("hamburgerreport")) {
        QMenu *menu = buildHamburgerMenu();
        if (QFile f(QStringLiteral("Temp/hamburger-report.txt"));
            f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts.setEncoding(QStringConverter::Utf8);
            menu->ensurePolished();
            menu->adjustSize();
            int seq = 0;
            const std::function<void(QMenu *, int, const QString &)> dump =
                [&](QMenu *m, int depth, const QString &path) {
                    const QList<QAction *> acts = m->actions();
                    for (int i = 0; i < acts.size(); ++i) {
                        QAction *a = acts.at(i);
                        const QString here = path + QString::number(i);
                        const QString indent(depth * 2, QChar(' '));
                        if (a->isSeparator()) {
                            ts << here << '\t' << indent << "<sep>\n";
                            continue;
                        }
                        ++seq;
                        const QString label = a->text().section(QLatin1Char('\t'), 0, 0);
                        const QString id = a->property("appmenu.id").toString();
                        ts << here << '\t' << indent << label
                           << "\tvisible=" << (a->isVisible() ? 1 : 0)
                           << "\tid=" << id
                           << "\tchecked=" << (a->isCheckable() && a->isChecked() ? 1 : 0)
                           << '\n';
                        if (a->menu()) {
                            dump(a->menu(), depth + 1, here + QLatin1Char('.'));
                        }
                    }
                };
            dump(menu, 0, QString());
            ts << "commands=" << seq << '\n';
        }
        menu->deleteLater();
    }
    // printprobe:<menu|key> —— 打印入口端到端探针：menu 从汉堡菜单根级行触发，
    // key 注入真实 Ctrl+P 按键；随后抓当前模态 QPrintDialog 落证据并主动关闭，
    // 证明两条入口都能弹原生打印对话框且不卡死。报告里的 hamburgerPrintDepth
    // 是 print 在汉堡菜单里的层级（0=根级，>0=被折进子菜单）。
    else if (c.startsWith(QLatin1String("printprobe:"))) {
        const QString mode = c.mid(11);
        // 证据落绝对路径，不依赖进程 CWD；冒烟用独立配置路径天然指向用例目录。
        const QString cfgPath = qEnvironmentVariable("SOLEVIEW_CONFIG_PATH");
        const QString outDir = cfgPath.isEmpty()
                               ? QDir::current().absoluteFilePath(QStringLiteral("Temp"))
                               : QFileInfo(cfgPath).absolutePath()
                                     + QStringLiteral("/Temp");
        QDir().mkpath(outDir);
        QMenu *root = buildHamburgerMenu();
        const std::function<int(QMenu *, int)> findPrint =
            [&findPrint](QMenu *m, int depth) -> int {
            for (QAction *a : m->actions()) {
                if (a->property("appmenu.id").toString() == QLatin1String("print")) {
                    return depth;
                }
                if (QMenu *sub = a->menu()) {
                    const int nested = findPrint(sub, depth + 1);
                    if (nested >= 0) {
                        return nested;
                    }
                }
            }
            return -1;
        };
        const int depth = findPrint(root, 0);
        QAction *printAction = nullptr;
        for (QAction *a : root->actions()) {
            if (a->property("appmenu.id").toString() == QLatin1String("print")) {
                printAction = a;
                break;
            }
        }
        // 检测定时器必须先挂：onPrint 的 QPrintDialog::exec() 会阻塞当前调用栈，
        // 若等触发返回后再挂，定时器要排到对话框关闭之后，截图前根本来不及跑。
        const bool willSend = mode == QLatin1String("key")
                              || (mode == QLatin1String("menu") && printAction);
        QTimer::singleShot(1000, this, [this, mode, depth, willSend, outDir]() {
            QWidget *top = QApplication::activeModalWidget();
            if (!top) {
                for (QWidget *w : QApplication::topLevelWidgets()) {
                    if (w->isVisible() && qobject_cast<QPrintDialog *>(w)) {
                        top = w;
                        break;
                    }
                }
            }
            QPrintDialog *dlg = qobject_cast<QPrintDialog *>(top);
            QDir().mkpath(outDir);
            const QString png = outDir + QStringLiteral("/print-dialog-") + mode
                                + QStringLiteral(".png");
            if (dlg) {
                dlg->grab().save(png);
            }
            if (QFile f(outDir + QStringLiteral("/print-probe.txt"));
                f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                ts.setEncoding(QStringConverter::Utf8);
                ts << "mode=" << mode
                   << " sent=" << (willSend ? 1 : 0)
                   << " hamburgerPrintDepth=" << depth
                   << " dialog=" << (dlg ? 1 : 0)
                   << " class=" << (top ? QString::fromLatin1(top->metaObject()->className())
                                        : QStringLiteral("none"))
                   << " png=" << png << '\n';
            }
            if (dlg) {
                dlg->reject();
            }
        });

        if (mode == QLatin1String("key")) {
            QKeyEvent ev(QEvent::KeyPress, Qt::Key_P, Qt::ControlModifier);
            QCoreApplication::sendEvent(this, &ev);
        } else if (mode == QLatin1String("menu") && printAction) {
            printAction->trigger();
        }
        root->deleteLater();
    }
    // previewkeyprobe —— 注入真实 Ctrl+Shift+P，证明独立快捷键能弹出预览窗。
    else if (c == QLatin1String("previewkeyprobe")) {
        const QString cfgPath = qEnvironmentVariable("SOLEVIEW_CONFIG_PATH");
        const QString outDir = cfgPath.isEmpty()
                               ? QDir::current().absoluteFilePath(QStringLiteral("Temp"))
                               : QFileInfo(cfgPath).absolutePath() + QStringLiteral("/Temp");
        QDir().mkpath(outDir);
        QTimer::singleShot(900, this, [outDir]() {
            QWidget *top = QApplication::activeModalWidget();
            if (!top) {
                for (QWidget *w : QApplication::topLevelWidgets()) {
                    if (w->isVisible() && QString::fromLatin1(w->metaObject()->className())
                                              == QLatin1String("PrintPreviewDialog")) {
                        top = w;
                        break;
                    }
                }
            }
            const QString cls = top ? QString::fromLatin1(top->metaObject()->className())
                                    : QStringLiteral("none");
            const bool ok = cls == QLatin1String("PrintPreviewDialog");
            QFile f(outDir + QStringLiteral("/print-preview-key-probe.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                ts.setEncoding(QStringConverter::Utf8);
                ts << "dialog=" << (ok ? 1 : 0) << " class=" << cls << '\n';
            }
            if (top && ok) {
                QMetaObject::invokeMethod(top, "reject");
            }
        });
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_P,
                     Qt::ControlModifier | Qt::ShiftModifier);
        QCoreApplication::sendEvent(this, &ev);
    }
    // previewprobe:<方向idx>;<模式idx>;<左>;<上>;<右>;<下>（mm）
    // 分隔符用 ';'：--smoke 本身按 ',' 拆命令。
    // 打开真实预览窗，注入控件变更并落布局摘要，证明方向/模式/页边距即时生效。
    else if (c.startsWith(QLatin1String("previewprobe:"))) {
        const QStringList p = c.mid(13).split(QLatin1Char(';'));
        if (m_currentImage.isNull() || p.size() < 6) {
            return;
        }
        const ExifParser::Dpi dpi = ExifParser::dpi(m_currentPath);
        auto *dlg = new PrintPreviewDialog(m_currentImage, dpi.x, dpi.y, this);
        const QString cfgPath = qEnvironmentVariable("SOLEVIEW_CONFIG_PATH");
        const QString outDir = cfgPath.isEmpty()
                               ? QDir::current().absoluteFilePath(QStringLiteral("Temp"))
                               : QFileInfo(cfgPath).absolutePath() + QStringLiteral("/Temp");
        QDir().mkpath(outDir);
        QTimer::singleShot(900, dlg, [dlg, p, outDir]() {
            if (auto *cb = dlg->findChild<QComboBox *>(QStringLiteral("previewOrientation"))) {
                cb->setCurrentIndex(p[0].toInt());
            }
            if (auto *cb = dlg->findChild<QComboBox *>(QStringLiteral("previewMode"))) {
                cb->setCurrentIndex(p[1].toInt());
            }
            const struct { const char *name; int idx; } spins[] = {
                { "previewLeft", 2 }, { "previewTop", 3 },
                { "previewRight", 4 }, { "previewBottom", 5 }
            };
            for (const auto &s : spins) {
                if (auto *sb = dlg->findChild<QDoubleSpinBox *>(QLatin1String(s.name))) {
                    sb->setValue(p[s.idx].toDouble());
                }
            }
            QFile f(outDir + QStringLiteral("/print-preview-probe.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                ts.setEncoding(QStringConverter::Utf8);
                ts << dlg->stateReport() << '\n';
            }
            // 留窗 2.5s，便于 --screenshot-ui 抓到切换后的真实状态。
            QTimer::singleShot(2500, dlg, &QDialog::accept);
        });
        dlg->show();
    }
    else if (c.startsWith(QLatin1String("tophover:"))) {
        if (m_topBar) m_topBar->probeHover(c.mid(9).toInt());
    }
    else if (c.startsWith(QLatin1String("toppress:"))) {
        if (m_topBar) m_topBar->probePress(c.mid(9).toInt());
    }
    else if (c == QLatin1String("topclosehover")) {
        if (m_topBar) m_topBar->probeHover(8);
    }
    else if (c.startsWith(QLatin1String("ctrlhover:"))) {
        if (m_control) m_control->probeHover(c.mid(10).toInt());
    }
    else if (c.startsWith(QLatin1String("ctrlpress:"))) {
        if (m_control) m_control->probePress(c.mid(10).toInt());
    }
    // topfocus / ctrlfocus —— 键盘聚焦铬件并右移一格，验证焦点态与「聚焦不淡出」。
    else if (c == QLatin1String("topfocus") || c == QLatin1String("ctrlfocus")) {
        if (c == QLatin1String("topfocus")) {
            setTopChromeVisible(true, false);
            m_topPhase = ChromePhase::Visible;
            m_topHideTimer->stop();
            if (m_topBar) {
                m_topBar->setFocus(Qt::TabFocusReason);
                QKeyEvent ev(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
                QApplication::sendEvent(m_topBar, &ev);
            }
        } else {
            setDockVisible(true, false);
            m_dockPhase = ChromePhase::Visible;
            m_dockHideTimer->stop();
            if (m_control) {
                m_control->setFocus(Qt::TabFocusReason);
                QKeyEvent ev(QEvent::KeyPress, Qt::Key_Right, Qt::NoModifier);
                QApplication::sendEvent(m_control, &ev);
            }
        }
    }
    // panstart/panend —— 用真实鼠标事件驱动画布左键拖动，验证底岛「拖动图片时弱化」。
    else if (c == QLatin1String("panstart") || c == QLatin1String("panend")) {
        if (!m_canvas) {
            return;
        }
        QWidget *vp = m_canvas->viewport();
        const QPoint p = vp->rect().center();
        if (c == QLatin1String("panstart")) {
            QMouseEvent press(QEvent::MouseButtonPress, QPointF(p),
                              QPointF(vp->mapToGlobal(p)), Qt::LeftButton,
                              Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(vp, &press);
            const QPoint p2 = p + QPoint(10, 10);
            QMouseEvent move(QEvent::MouseMove, QPointF(p2),
                             QPointF(vp->mapToGlobal(p2)), Qt::NoButton,
                             Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(vp, &move);
        } else {
            QMouseEvent release(QEvent::MouseButtonRelease, QPointF(p),
                                QPointF(vp->mapToGlobal(p)), Qt::LeftButton,
                                Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(vp, &release);
        }
    }
    // panpress:x:y:btn / panmove:x:y / panrelease:x:y:btn —— 合成真实鼠标序列驱动
    // 画布拖动（btn 1=左键 2=中键；坐标为 viewport 内坐标），仅 --smoke 取证用。
    else if (c.startsWith(QLatin1String("panpress:"))) {
        if (!m_canvas) return;
        const QStringList a = c.mid(9).split(QLatin1Char(':'));
        const QPoint p(a.value(0).toInt(), a.value(1).toInt());
        m_panProbeButton = a.value(2).toInt() == 2 ? Qt::MiddleButton : Qt::LeftButton;
        QWidget *vp = m_canvas->viewport();
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(p),
                          QPointF(vp->mapToGlobal(p)), m_panProbeButton,
                          m_panProbeButton, Qt::NoModifier);
        QApplication::sendEvent(vp, &press);
    }
    else if (c.startsWith(QLatin1String("panmove:"))) {
        if (!m_canvas) return;
        const QStringList a = c.mid(8).split(QLatin1Char(':'));
        const QPoint p(a.value(0).toInt(), a.value(1).toInt());
        QWidget *vp = m_canvas->viewport();
        QMouseEvent move(QEvent::MouseMove, QPointF(p),
                         QPointF(vp->mapToGlobal(p)), Qt::NoButton,
                         m_panProbeButton, Qt::NoModifier);
        QApplication::sendEvent(vp, &move);
    }
    else if (c.startsWith(QLatin1String("panrelease:"))) {
        if (!m_canvas) return;
        const QStringList a = c.mid(11).split(QLatin1Char(':'));
        const QPoint p(a.value(0).toInt(), a.value(1).toInt());
        QWidget *vp = m_canvas->viewport();
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(p),
                            QPointF(vp->mapToGlobal(p)), m_panProbeButton,
                            Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(vp, &release);
    }
    // cropenter / cropstate —— 探针：进入裁剪模式 / 落盘当前模式与选区（仅 --smoke 取证）。
    else if (c == QLatin1String("cropenter")) {
        onCrop();
    }
    else if (c == QLatin1String("cropstate")) {
        QFile f(QStringLiteral("Temp/crop.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            const QRect r = m_canvas ? m_canvas->selectionRect() : QRect();
            ts << "cropmode=" << (m_cropMode ? 1 : 0)
               << " selection=" << r.x() << "," << r.y() << "," << r.width() << "," << r.height()
               << "\n";
        }
    }
    // swapimg:<path>:<animated> —— 探针：经 replacePixmapInPlace 换一张不同尺寸图，
    // 实测回退保视图分支（animated=0 非动画 / animated=1 尺寸不一致），仅 --smoke 取证。
    else if (c.startsWith(QLatin1String("swapimg:"))) {
        if (!m_canvas) return;
        const QStringList a = c.mid(8).split(QLatin1Char(':'));
        const QImage img(a.value(0));
        if (!img.isNull()) {
            m_canvas->replacePixmapInPlace(QPixmap::fromImage(img), a.value(1).toInt() == 1);
        }
    }
    else if (c == QLatin1String("ctrldragstart") || c.startsWith(QLatin1String("ctrldragto:"))
             || c == QLatin1String("ctrldragend")) {
        // 用真实 QMouseEvent 驱动底岛滑杆：按下 / 拖动 / 松手走同一条业务路径。
        if (!m_control) {
            return;
        }
        setDockVisible(true, false);
        m_dockPhase = ChromePhase::Visible;
        const QRect track = m_control->sliderRect();
        const int total = qMax(2, m_dir ? m_dir->count() : 2);
        const int target = c.startsWith(QLatin1String("ctrldragto:"))
                               ? qBound(1, c.mid(11).toInt(), total)
                               : m_control->page();
        const qreal ratio = (target - 1) / qreal(total - 1);
        const int x = track.left() + 7 + qRound(ratio * qMax(1, track.width() - 14));
        const QPoint pos(x, track.center().y());
        if (c == QLatin1String("ctrldragstart")) {
            QMouseEvent ev(QEvent::MouseButtonPress, QPointF(pos),
                           QPointF(m_control->mapToGlobal(pos)), Qt::LeftButton,
                           Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(m_control, &ev);
        } else if (c == QLatin1String("ctrldragend")) {
            QMouseEvent ev(QEvent::MouseButtonRelease, QPointF(pos),
                           QPointF(m_control->mapToGlobal(pos)), Qt::LeftButton,
                           Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(m_control, &ev);
        } else {
            QMouseEvent ev(QEvent::MouseMove, QPointF(pos),
                           QPointF(m_control->mapToGlobal(pos)), Qt::NoButton,
                           Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(m_control, &ev);
        }
    }
    else if (c == QLatin1String("layers")) { togglePsdLayers(); }
    else if (c.startsWith(QLatin1String("settheme:"))) {
        // 设置页入口：确保对话框开着，再走下拉真实信号路径（与鼠标选择同链路）。
        const QString mode = c.mid(9);
        if (!m_settingsDlg || !m_settingsDlg->isVisible())
            onSettings();
        if (auto *dlg = qobject_cast<SettingsDialog *>(m_settingsDlg.data()))
            dlg->probeTheme(mode);
    }
    else if (c.startsWith(QLatin1String("theme:"))) {
        const QString mode = c.mid(6);
        ThemeProbe::begin("menu-select", mode.toUtf8().constData());
        Config::instance().settings().setValue(QStringLiteral("config/theme"), mode);
        Theme::applySetting(*qApp, mode, themeScopeForLiveChange());
        refreshThemeSurfaces();
        if (m_topBar) m_topBar->update();
        if (m_control) m_control->update();
        if (m_statusOverlay) m_statusOverlay->update();
        update();
    }
    // 图像效果 / 几何（第一批功能验收用）
    else if (c == QLatin1String("negative")) { onNegative(); }
    else if (c.startsWith(QLatin1String("gamma:"))) {
        m_gamma = qBound(0.10, c.mid(6).toDouble(), 3.00);
        applyAdjustments(m_canvas ? m_canvas->viewCenterNormalized() : QPointF(0.5, 0.5));
    }
    else if (c == QLatin1String("rotatenone")) { resetGeometry(); }
    else if (c == QLatin1String("stretchon") || c == QLatin1String("stretchoff")) {
        onStretchSmall(c == QLatin1String("stretchon"));
    }
    else if (c.startsWith(QLatin1String("interp:"))) { setInterpolationMode(c.mid(7)); }
    // cshot:<png> —— 只抓画布（插值/背景类验收要看像素，不能只看 ini）
    else if (c.startsWith(QLatin1String("cshot:"))) {
        if (m_canvas)
            m_canvas->grab().save(c.mid(6).trimmed());
    }
    // wshot:<png> —— 抓主窗口本体（顶/底栏与浮层都在），联动验收按可见/收起两态各取证一张。
    else if (c.startsWith(QLatin1String("wshot:"))) {
        grab().save(c.mid(6).trimmed());
    }
    // wdump —— 临时取证：列出直接子控件类名/几何/可见性，定位残留浮层归属。
    else if (c == QLatin1String("wdump")) {
        QFile f(QStringLiteral("Temp/zoom-report.txt"));
        if (f.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            const auto tops = QApplication::topLevelWidgets();
            for (QWidget *t : tops) {
                ts << "  top=" << t->metaObject()->className()
                   << " geo=" << t->x() << ',' << t->y() << ',' << t->width() << ',' << t->height()
                   << " vis=" << (t->isVisible() ? 1 : 0)
                   << " win=" << static_cast<int>(t->windowType()) << '\n';
            }
            const auto kids = findChildren<QWidget *>();
            for (QWidget *kid : kids) {
                ts << "  child=" << kid->metaObject()->className()
                   << " name=" << kid->objectName()
                   << " geo=" << kid->x() << ',' << kid->y() << ',' << kid->width() << ',' << kid->height()
                   << " vis=" << (kid->isVisible() ? 1 : 0) << '\n';
            }
        }
    }
    // zoomto:<pct> —— 缩放到指定百分比（插值档差异在 25%~50% 最明显）
    else if (c.startsWith(QLatin1String("zoomto:"))) {
        if (m_canvas && c.mid(7).toDouble() > 0)
            m_canvas->setZoom(c.mid(7).toDouble() / 100.0);
    }
    // centeron:<nx>:<ny> — 把图内归一化坐标移到视口中心（S3a 巨图 1:1 取证用）
    else if (c.startsWith(QLatin1String("centeron:"))) {
        const QStringList parts = c.mid(9).split(QLatin1Char(':'));
        if (m_canvas && parts.size() == 2) {
            bool okX = false;
            bool okY = false;
            const qreal nx = parts.at(0).toDouble(&okX);
            const qreal ny = parts.at(1).toDouble(&okY);
            if (okX && okY)
                m_canvas->centerImageAt(QPointF(nx, ny));
        }
    }
    // —— 批次05 图像处理页五项验收探针 ——
    // iprobe:<k=v+k=v> —— 打开设置页并切到对应页，按配置键真实切档（下拉走
    // currentIndexChanged、开关走 PillToggle::click），逐项 dump 控件/getter/ini/运行态。
    else if (c.startsWith(QLatin1String("iprobe:"))) {
        if (!m_settingsDlg || !m_settingsDlg->isVisible())
            onSettings();
        // 语法：iprobe:<k=v+…>[@cancel|esc|close|save] —— 一条命令跑「切档 → 截图 → 关窗」
        QString spec = c.mid(7);
        QString close;
        const int at = spec.indexOf(u'@');
        if (at >= 0) {
            close = spec.mid(at + 1).trimmed();
            spec = spec.left(at);
        }
        if (auto *dlg = qobject_cast<SettingsDialog *>(m_settingsDlg.data()))
            dlg->probeImgProcLive(spec, close);
    }
    // ipclose:<cancel|esc|close|save> —— 走「取消」钮 / Esc / 标题栏 ✕ / 保存设置
    // 四条真实关闭路径（回滚与保留都用同一条 reject / accept 链路）。
    else if (c.startsWith(QLatin1String("ipclose:"))) {
        if (auto *dlg = qobject_cast<SettingsDialog *>(m_settingsDlg.data()))
            dlg->probeImgProcLive(QString(), c.mid(8).trimmed());
    }
    // ipstep:<k=v+…> —— 设置页已开时追加一次切档（不关窗），用于「先切档再翻页」的时序验收
    else if (c.startsWith(QLatin1String("ipstep:"))) {
        if (auto *dlg = qobject_cast<SettingsDialog *>(m_settingsDlg.data()))
            dlg->probeImgProcApply(c.mid(7));
    }
    // perfbudget:<step>+<step>… —— #96 四档性能预算与缓存大小联动取证：
    // 实例化设置页，按 step 真实驱动下拉 / 数值框，逐行落盘到 SOLEVIEW_PROBE_OUT。
    else if (c.startsWith(QLatin1String("perfbudget:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probePerfBudget(c.mid(11).trimmed());
    }
    // ipdump[:<out>] —— 运行态 + ini 一次落盘（翻页前后各打一次，比较 lastfx）
    else if (c.startsWith(QLatin1String("ipdump"))) {
        const QString out = c.startsWith(QLatin1String("ipdump:"))
                                ? c.mid(7).trimmed() : QStringLiteral("Temp/ip-live-dump.txt");
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            const QSettings &s = Config::instance().settings();
            QString probeLabel = qEnvironmentVariable("SOLEVIEW_PROBE_LABEL");
            if (probeLabel.isEmpty())
                probeLabel = qEnvironmentVariable("QUIKVIEW_PROBE_LABEL");
            ts << "label=" << probeLabel
               << " runtime " << imageProcLiveStateDump()
               << " ini preview_mode="
               << s.value(QStringLiteral("config/imageproc/preview_mode")).toString()
               << " interpolate="
               << s.value(QStringLiteral("config/imageproc/interpolate")).toString()
               << " pageturn_fx="
               << s.value(QStringLiteral("config/imageproc/pageturn_fx")).toString()
               << " gif_transparent="
               << s.value(QStringLiteral("config/imageproc/gif_transparent")).toString()
               << " canvas_bg="
               << s.value(QStringLiteral("config/imageproc/canvas_bg")).toString()
               << "\n";
        }
    }
    // 双页维度：l2r/r2l = 直接设定方向（不 toggle，冒烟要确定性）；
    // off = 关双页（缩放保留）；toggle / toggle:r2l = 走菜单勾选项同一条 QAction::triggered，
    // 等价于按 7 / 6（验证「点已勾项=取消」的语义）。
    else if (c == QLatin1String("spread:l2r")) { setSpreadMode(3); }
    else if (c == QLatin1String("spread:r2l")) { setSpreadMode(4); }
    else if (c == QLatin1String("spread:off")) { setSpreadMode(0); }
    else if (c == QLatin1String("spread:toggle")) { actTwoL2R->trigger(); }
    else if (c == QLatin1String("spread:toggle:r2l")) { actTwoR2L->trigger(); }
    else if (c == QLatin1String("zoomlock")) { toggleZoomLock(); }
    else if (c.startsWith(QLatin1String("page:"))) {
        const int n = c.mid(5).toInt();
        if (m_dir->isValid() && n >= 1 && n <= m_dir->count()) {
            m_dir->setIndex(n - 1);
            const QString p = m_dir->current();
            if (!p.isEmpty()) loadAsync(p);
        }
    }
    // 循环开关（用于验收「首尾边界」两种模式）。applyRuntimeSettings() 会从配置回读，
    // 所以这里必须写配置，否则下一次加载就被覆盖。
    else if (c == QLatin1String("loopon") || c == QLatin1String("loopoff")) {
        const QString edge = (c == QLatin1String("loopon")) ? QStringLiteral("first")
                                                            : QStringLiteral("stop");
        Config::instance().settings().setValue(QStringLiteral("config/edge_action"), edge);
        m_dir->setEdgeAction(edge);
    }
    else if (c == QLatin1String("fullscreen")) toggleFullscreen();
    else if (c == QLatin1String("maximize")) { onToggleMaximize(); }
    else if (c == QLatin1String("pictureborderless")) { togglePictureBorderless(); }
    // wheel:slider|bar:up|down[:ctrl] —— 合成一次滚轮事件，验证「滑杆上滚翻页 / 其余位置缩放 / Ctrl 保留缩放」。
    // 外部注入滚轮要过 DPI 与消息循环，结果不可复现；这里直接把事件送到胶囊，判定只依赖胶囊自身逻辑。
    else if (c.startsWith(QLatin1String("wheel:"))) {
        const QStringList a = c.mid(6).split(QLatin1Char(':'));
        const bool onSlider = (a.value(0) == QLatin1String("slider"));
        const int dy = (a.value(1) == QLatin1String("up")) ? 120 : -120;
        const bool ctrl = (a.value(2) == QLatin1String("ctrl"));
        // 胶囊几何固定 440x72：第一排滑杆在该点，第二排取一个非滑杆位置
        const QPointF local(onSlider ? 193.0 : 150.0, onSlider ? 19.0 : 50.0);
        QWheelEvent ev(local, m_control->mapToGlobal(local.toPoint()), QPoint(0, 0),
                       QPoint(0, dy), Qt::NoButton,
                       ctrl ? Qt::ControlModifier : Qt::NoModifier,
                       Qt::NoScrollPhase, false);
        QApplication::sendEvent(m_control, &ev);
    }
    // hover:x:y —— 灌入合成光标（窗口内坐标）驱动热区；hover:off 交回真实鼠标。
    // 外部真挪鼠标的时序 + 窗口定位都会漂，测滞回不可信，这里直接喂点。
    else if (c.startsWith(QLatin1String("hover:"))) {
        const QString v = c.mid(6);
        if (v == QLatin1String("off")) {
            m_probeCursorActive = false;
        } else {
            const QStringList a = v.split(QLatin1Char(':'));
            if (a.size() == 2) {
                m_probeCursor = QPoint(a.at(0).toInt(), a.at(1).toInt());
                m_probeCursorActive = true;
            }
        }
        updateChromeProximity();
    }
    // cursor:<x>:<y> —— 移动**真实**系统光标到屏幕坐标（区别于 hover: 的合成
    // 探针光标）。菜单弹层的悬停底跟随真实光标，验收截图用它把光标移出
    // 弹出区，避免「默认菜单带着悬停底」的假象。
    else if (c.startsWith(QLatin1String("cursor:"))) {
        const QStringList a = c.mid(7).split(QLatin1Char(':'));
        if (a.size() == 2) {
            QCursor::setPos(a.at(0).toInt(), a.at(1).toInt());
        }
    }
    // openpath:<绝对路径> —— 直接走 openFile（大文件夹首图响应竞态验收用）。
    // 冒烟命令间隔 1.3s，足以让上一张的后台索引在飞；连开两张验证旧索引
    // 不覆盖当前画面，索引完成后页码/胶片栏仍指向最后打开的那张。
    else if (c.startsWith(QLatin1String("openpath:"))) {
        openFile(c.mid(9));
    }
    // gifbg:<0-4>[:#RRGGBB] —— GIF 铺底即时重绘探针（翻页批次 2）：走与
    // 设置页相同的「写盘 + applyLiveSetting」链路，验证当前 GIF 不重载即重铺。
    else if (c.startsWith(QLatin1String("gifbg:"))) {
        const QStringList parts = c.mid(6).split(QLatin1Char(':'));
        const int mode = qBound(0, parts.value(0).toInt(), 4);
        Config::instance().settings().setValue(
            QStringLiteral("config/imageproc/gif_transparent"), mode);
        if (parts.size() > 1 && !parts.at(1).isEmpty()) {
            Config::instance().settings().setValue(
                QStringLiteral("config/imageproc/gif_custom_color"), parts.at(1));
            applyLiveSetting(QStringLiteral("imageproc/gif_custom_color"),
                             parts.at(1), nullptr);
        }
        Config::instance().settings().sync();
        applyLiveSetting(QStringLiteral("imageproc/gif_transparent"), mode, nullptr);
    }
    // monitoricc:<0|1> —— 显示器 ICC 开关即时对照探针（SDR 验证版）：
    // 与设置页同一写盘 + applyLiveSetting 链路。
    else if (c.startsWith(QLatin1String("monitoricc:"))) {
        const bool on = c.mid(11) == QLatin1String("1");
        Config::instance().settings().setValue(
            QStringLiteral("config/imageproc/monitor_icc"), on);
        Config::instance().settings().sync();
        applyLiveSetting(QStringLiteral("imageproc/monitor_icc"), on, nullptr);
    }
    // —— 二级界面（截图冒烟用，非模态打开以便截到窗口本身）——
    else if (c == QLatin1String("settings")) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
    }
    // settingsresize:<outDir> —— 拖动改尺寸成本 + 双击最大化/还原验收探针
    // （2026-12-14 撕裂治理）：逐档计时拖边重排、停手补全，再走 toggleMaximized。
    else if (c.startsWith(QLatin1String("settingsresize:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeResizeZoom(c.mid(15).trimmed());
    }
    // settingsctx:<leaf> —— 上下文菜单页开关联动探针：打开设置、切到上下文
    // 菜单页、点击 ctxmenu.<leaf> 开关（与真实点击同一条 writeValues 写盘
    // 链路）。资源管理器右键验收用它驱动设置页开关。
    // #25 K5 验收：按生产拨动链路把 tile_store 设为 0/1，验证即时写盘 + 下次打开生效。
    else if (c.startsWith(QLatin1String("tilestoretoggle:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeTileStoreToggle(c.mid(16).trimmed() != QLatin1String("0"));
    }
    // #25 K5 验收：点击设置页「清除」，2.2s 后把占用文案写入探针文件。
    else if (c.startsWith(QLatin1String("tilestoreclear:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeTileStoreClear(c.mid(15));
    }
    else if (c.startsWith(QLatin1String("settingsctx:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeCtxToggle(c.mid(12));
    }
    // setio:<steps> —— 设置导出/导入验收探针（需求池 H1-3）：把原生文件对话框
    // 换成探针给的路径，其余链路与「导出设置 / 导入设置」两个按钮完全相同。
    else if (c.startsWith(QLatin1String("setio:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeSettingsIO(c.mid(6));
    }
    // etcprobe:<spec> —— 批次22 即时化验收：驱动 #84/#85/#86 开关真实点击，
    // dump 切换前后控件态/Config getter/QSettings 原始值到 Temp/etc-live-probe.txt。
    else if (c.startsWith(QLatin1String("etcprobe:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeEtcLive(c.mid(9));
    }
    // folderprobe:<root> —— 批次18「图片文件夹 1」行（#72/#73/#74）即时化验收：
    // 走真实输入框 / 「浏览…」回填 / 「打开」按钮链路，逐态把「输入框 / 配置原始值 /
    // 行内状态行 / 真实复制落点」dump 到 <root>/folder1-live-probe.txt 并抓截图。
    // root 传独立临时目录，样本图与落点都在里面，不碰用户图片目录。
    else if (c.startsWith(QLatin1String("folderprobe:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeFolderLive(c.mid(12).trimmed());
    }
    // langprobe:<root> —— 批次23 语言页三项（#87/#88/#89）即时化验收：逐档切换
    // 界面语言（含缺 .qm 回退）、打开语言文件夹三态、下载更多语言两态；外部打开
    // 走 QUIKVIEW_TEST_OPENURL 注入，不真拉起浏览器 / 文件管理器。
    else if (c.startsWith(QLatin1String("langprobe:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeLanguageLive(c.mid(10).trimmed());
    }
    // folderrestore:<root> —— 新进程按同一隔离 ini 重新打开设置页，dump 输入框回填值
    // 与配置原始值，证明「关闭重开 / 进程重启读回一致」。
    else if (c.startsWith(QLatin1String("folderrestore:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeFolderRestore(c.mid(14).trimmed());
    }
    // batch21probe:<mode>[:<arg>] —— 批次21 即时化验收（#81/#82/#83）：
    // 打开设置页走真实点击链路，切换后 dump 控件态/getter/落盘值/页面状态行/
    // 主窗口目录列表与上屏结果；截图落在 QUIKVIEW_B21_PROBE_DIR。
    else if (c.startsWith(QLatin1String("batch21probe:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeBatch21(c.mid(13));
    }
    // setcfglive:<cfgKey>=on|off —— 旋转后自动保存开关真实点击探针
    else if (c.startsWith(QLatin1String("setcfglive:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeCfgLive(c.mid(11));
    }
    // cfgclick:<页名>|<key>=<值>+… —— 九页逐项即时化取证（2026-11-22）：
    // 先按页签建页，再按绑定表定位开关/下拉走真实链路，逐项 dump 到
    // Temp/cfgclick-probe.txt（控件态 / ini 原始值 / present / 运行态 / 是否达目标态）。
    else if (c.startsWith(QLatin1String("cfgclick:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeCfgClick(c.mid(9));
    }
    // kblive:<action>+<step>…[|<输出路径>] —— 批次13 键盘页即时化验收（幻灯片启用 / 热键）：
    // 设置页保持打开，按真实控件链路点「启用」、录入热键、保存 / 关闭，
    // 每步 dump 到 Temp/key-live-probe.txt（第 2 段可指定绝对路径）。
    else if (c.startsWith(QLatin1String("kblive:"))) {
        const QStringList parts = c.mid(7).split(QLatin1Char('|'));
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeKeyLive(parts.value(0).trimmed(), parts.value(1).trimmed());
    }
    // keypress:<键>[|<输出路径>] —— 批次13 真实按键取证：向本窗口投递原生
    // WM_KEYDOWN/WM_KEYUP（与物理键盘同一条系统消息路径，Qt 快捷表按真实键位
    // 分发），随后把「放映运行态 / 键位表」落盘。
    else if (c.startsWith(QLatin1String("keypress:"))) {
        const QStringList parts = c.mid(9).split(QLatin1Char('|'));
        const QString seqText = parts.value(0).trimmed();
        const QString out = parts.value(1).trimmed().isEmpty()
                                ? QStringLiteral("Temp/keypress-probe.txt")
                                : parts.value(1).trimmed();
        const QKeySequence seq(seqText);
        if (!seq.isEmpty()) {
            const int code = seq[0].toCombined();
            const Qt::KeyboardModifiers mods =
                Qt::KeyboardModifiers(code & Qt::KeyboardModifierMask);
            const int baseKey = code & ~Qt::KeyboardModifierMask;
            // Qt 键码 → Windows 虚拟键：字母/数字用大写字符码，其余按同名常量。
            quint32 vk = 0;
            if (baseKey >= Qt::Key_A && baseKey <= Qt::Key_Z)
                vk = quint32('A' + (baseKey - Qt::Key_A));
            else if (baseKey >= Qt::Key_0 && baseKey <= Qt::Key_9)
                vk = quint32('0' + (baseKey - Qt::Key_0));
            else if (baseKey == Qt::Key_F1) vk = VK_F1 + 0;
            else if (baseKey == Qt::Key_F2) vk = VK_F1 + 1;
            else if (baseKey == Qt::Key_F3) vk = VK_F1 + 2;
            else if (baseKey == Qt::Key_F4) vk = VK_F1 + 3;
            else if (baseKey == Qt::Key_F5) vk = VK_F1 + 4;
            else if (baseKey == Qt::Key_F6) vk = VK_F1 + 5;
            else if (baseKey == Qt::Key_F7) vk = VK_F1 + 6;
            else if (baseKey == Qt::Key_F8) vk = VK_F1 + 7;
            else if (baseKey == Qt::Key_F9) vk = VK_F1 + 8;
            else if (baseKey == Qt::Key_F10) vk = VK_F1 + 9;
            else if (baseKey == Qt::Key_Space) vk = VK_SPACE;
            if (vk) {
                QWidget *target = QApplication::focusWidget();
                if (!target)
                    target = this;
                HWND hw = reinterpret_cast<HWND>(target->window()->winId());
                // 修饰键先按下再抬起，与真实组合键顺序一致。
                QList<quint32> modVks;
                if (mods & Qt::ControlModifier) modVks << VK_CONTROL;
                if (mods & Qt::ShiftModifier)   modVks << VK_SHIFT;
                if (mods & Qt::AltModifier)     modVks << VK_MENU;
                for (quint32 mvk : modVks)
                    PostMessageW(hw, WM_KEYDOWN, WPARAM(mvk), 0);
                PostMessageW(hw, WM_KEYDOWN, WPARAM(vk), LPARAM(1));
                PostMessageW(hw, WM_KEYUP, WPARAM(vk), LPARAM(0xC0000001));
                for (quint32 mvk : modVks)
                    PostMessageW(hw, WM_KEYUP, WPARAM(mvk), LPARAM(0xC0000001));
                QTimer::singleShot(400, this, [this, out, seqText, vk]() {
                    QFile f(out);
                    if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                        QTextStream ts(&f);
                        ts << "key=" << seqText << " vk=" << int(vk)
                           << " slide=" << (m_slideshow ? 1 : 0)
                           << " slide_timer=" << (m_slideshowTimer && m_slideshowTimer->isActive() ? 1 : 0)
                           << " kept=" << shortcutsReport() << "\n";
                    }
                });
            }
        }
    }
    // switchprobe:<cfgKey>=on|off —— 启动恢复开关（2026-11-21 单）真实点击探针：
    // 与 setcfglive 同链路，但 getter/键由这里给，dump 到 Temp/restore-live-probe.txt。
    else if (c.startsWith(QLatin1String("switchprobe:"))) {
        const QString spec = c.mid(12);
        const int eq = spec.indexOf(u'=');
        const QString key = eq < 0 ? spec.trimmed() : spec.left(eq).trimmed();
        const bool want = eq >= 0 && spec.mid(eq + 1).trimmed() == QLatin1String("on");
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeOneSwitch(key, want,
                            []() { return Config::instance().restoreLastFileOnStart(); },
                            QStringLiteral("Temp/restore-live-probe.txt"));
    }
    // appmenu:<id>[,<id>…] / appmenureset —— 应用内右键菜单可见性开关探针
    // （右键菜单派单 2026-11-14）：驱动「父关子灰 / 组关整树灰 / 父开全量 /
    // 恢复默认」等设置页状态，供截图与回归验证。
    else if (c.startsWith(QLatin1String("appmenu:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeAppMenuToggle(c.mid(8));
    }
    // 批次03 浏览页四项（缩放记忆 / 文件名浮层 / 动画帧号 / 悬浮提示）即时化验收：
    // viewprobe:<spec> 只切换；viewcancel / vievesc / viewclose:<spec> 切换后分别
    // 走「取消」按钮 / Esc / 标题栏 ✕ 三条真实关闭链路验回滚；viewsave:<spec>
    // 切换后点「保存设置」验保留。
    else if (c.startsWith(QLatin1String("viewprobe:"))
             || c.startsWith(QLatin1String("viewcancel:"))
             || c.startsWith(QLatin1String("vievesc:"))
             || c.startsWith(QLatin1String("viewclose:"))
             || c.startsWith(QLatin1String("viewsave:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        QString spec;
        int mode = 0;
        if (c.startsWith(QLatin1String("viewcancel:"))) { mode = 1; spec = c.mid(11); }
        else if (c.startsWith(QLatin1String("vievesc:"))) { mode = 2; spec = c.mid(8); }
        else if (c.startsWith(QLatin1String("viewclose:"))) { mode = 3; spec = c.mid(10); }
        else if (c.startsWith(QLatin1String("viewsave:"))) { mode = 4; spec = c.mid(9); }
        else { spec = c.mid(10); }
        dlg->probeViewLive(spec.trimmed(), mode, mode == 4);
    }
    // 批次04 图像处理四项（强锐化 / 缓存下一张 / 缓存大小 / 大图顶部对齐）：
    // iprobe:<spec> 只切换；ipcancel / ipesc / ipclose:<spec> 切换后分别走
    // 「取消」/ Esc / 标题栏 ✕ 三条真实关闭链路验回滚；ipsave:<spec> 验保存保留。
    else if (c.startsWith(QLatin1String("iprobe:"))
             || c.startsWith(QLatin1String("ipcancel:"))
             || c.startsWith(QLatin1String("ipesc:"))
             || c.startsWith(QLatin1String("ipclose:"))
             || c.startsWith(QLatin1String("ipsave:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        QString spec;
        int mode = 0;
        if (c.startsWith(QLatin1String("ipcancel:"))) { mode = 1; spec = c.mid(9); }
        else if (c.startsWith(QLatin1String("ipesc:"))) { mode = 2; spec = c.mid(6); }
        else if (c.startsWith(QLatin1String("ipclose:"))) { mode = 3; spec = c.mid(8); }
        else if (c.startsWith(QLatin1String("ipsave:"))) { mode = 4; spec = c.mid(7); }
        else { spec = c.mid(7); }
        dlg->probeImageProcLive(spec.trimmed(), mode, mode == 4);
    }
    else if (c == QLatin1String("appmenureset")) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeAppMenuReset();
    }
    // ctxsettings:<out> —— 打开设置并切到上下文菜单页，把**整页内容**渲染落盘
    //（长图不受视口裁剪），验收完整开关列表 / 父关子灰显 / 恢复默认入口。
    else if (c.startsWith(QLatin1String("ctxsettings:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeAppMenuPageGrab(c.mid(12));
    }
    // #110 原型对照取证（settingsshots:<dir>|<W>x<H>）：13 页 × 深/浅各抓一张
    // 整个设置窗 PNG（离屏 grab），跑完自动退出。
    else if (c.startsWith(QLatin1String("settingsshots:"))) {
        const QStringList parts = c.mid(14).split(QLatin1Char('|'));
        const QString dir = parts.value(0);
        int w = 0;
        int h = 0;
        if (parts.size() > 1) {
            const int x = parts.at(1).indexOf(QLatin1Char('x'));
            if (x > 0) {
                w = parts.at(1).left(x).toInt();
                h = parts.at(1).mid(x + 1).toInt();
            }
        }
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        pushAppMenuRunState(dlg);
        dlg->show();
        dlg->probeAllPageShots(dir, w, h);
    }
    // appmenushot:<out>[:<W>x<H>] —— 大纲视图整窗截图（2026-11-16 开关层级
    // 修订验收）：切到「查看器右键菜单」页，可指定窗口尺寸后抓整个设置窗。
    else if (c.startsWith(QLatin1String("appmenushot:"))) {
        const QStringList parts = c.mid(12).split(QLatin1Char('|'));
        const QString arg = parts.value(0);
        int w = 0;
        int h = 0;
        QString scrollTo;
        if (parts.size() > 1) {
            const int x = parts.at(1).indexOf(QLatin1Char('x'));
            if (x > 0) {
                w = parts.at(1).left(x).toInt();
                h = parts.at(1).mid(x + 1).toInt();
            }
        }
        if (parts.size() > 2) {
            scrollTo = parts.at(2);
        }
        const QString steps = parts.size() > 3 ? parts.at(3) : QString();
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        pushAppMenuRunState(dlg);
        dlg->show();
        dlg->probeAppMenuWindow(arg, w, h, scrollTo, steps);
    }
    // settingssearch:<text> —— 打开设置并在搜索框输入文字（验证首次搜索补建全部页）。
    else if (c.startsWith(QLatin1String("settingssearch:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        pushAppMenuRunState(dlg);
        dlg->show();
        const QString text = c.mid(15);
        QTimer::singleShot(400, dlg, [dlg, text]() { dlg->probeSearch(text); });
    }
    // settingspages —— 打开设置并逐页切一遍（延后构建的每页首开耗时取证）。
    else if (c == QLatin1String("settingspages")) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        pushAppMenuRunState(dlg);
        dlg->show();
        QTimer::singleShot(400, dlg, [dlg]() { dlg->probeVisitAllPages(); });
    }
    // settingswheel:<dir> —— 设置正文留白滚轮验收（派单 2026-11-22）：宽窗 / 窄窗
    // 分别在卡片列、左留白、右留白注入真实滚轮刻度，dump 滚动位置、边界与截图。
    else if (c.startsWith(QLatin1String("settingswheel:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->probeWheelMargins(c.mid(14));
    }
    // ctxsub:<out>:<id> —— 按目录 id 抓取对应子菜单渲染图（grab，不经屏幕）；
    // 如 ctxsub:Temp\sort-sub.png:parent_sort。子菜单不存在（父关）时不落盘。
    else if (c.startsWith(QLatin1String("ctxsub:"))) {
        const QString arg = c.mid(7);
        const int sc = arg.indexOf(QLatin1Char(':'));
        if (sc > 0) {
            const QString out = arg.left(sc);
            const QString id = arg.mid(sc + 1);
            QMenu *menu = buildContextMenu();
            QMenu *sub = findSubmenuDeep(menu->actions(), [id](QMenu *m) {
                return m->menuAction()->property("appmenu.id").toString() == id;
            });
            if (sub) {
                sub->grab().save(out);
            }
        }
    }
    // ctxmenufocus:<path> —— 弹出菜单并把键盘焦点行设到 path（如 6、8.2 或
    // q3 = 快捷区第 3 个按钮），截图验收 2px 蓝色焦点内框（正文/快捷区）。
    else if (c.startsWith(QLatin1String("ctxmenufocus:"))) {
        const QString path = c.mid(13);
        auto *menu = qobject_cast<CtxMenu *>(buildContextMenu());
        if (path.startsWith(QLatin1Char('q'))) {
            menu->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
            QTimer::singleShot(200, menu, [menu, n = path.mid(1).toInt()]() {
                menu->setQuickFocus(n);
                menu->update();
            });
        } else {
            QMenu *cur = menu;
        const QStringList idxs = path.split(u'.');
        bool ok = true;
        for (int i = 0; ok && i + 1 < idxs.size(); ++i) {
            const int k = idxs.at(i).toInt();
            const QList<QAction *> body = appMenuBodyActions(cur);
            if (k < 0 || k >= body.size() || !body.at(k)->menu()) {
                ok = false;
                break;
            }
            cur = body.at(k)->menu();
        }
        const int last = ok ? idxs.last().toInt() : -1;
        const QList<QAction *> body = appMenuBodyActions(cur);
        if (ok && last >= 0 && last < body.size()) {
            cur->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
            cur->setActiveAction(body.at(last));
        }
        }
    }
    // topmenu:<browse|slideshow|bookmark|edit|copyto|more> —— 顶栏下拉与「更多」
    // 菜单取证：这 6 个入口此前是裸 QMenu（只有 QSS，没有图标列/快捷键列），
    // 第 3 批统一到 CtxMenu 自绘层后逐项核对图标、快捷键、勾选与禁用态。
    else if (c.startsWith(QLatin1String("topmenu:"))) {
        const QString id = c.mid(8);
        QMenu *menu = nullptr;
        if (id == QLatin1String("browse"))
            menu = buildBrowseMenu();
        else if (id == QLatin1String("slideshow"))
            menu = buildSlideshowMenu();
        else if (id == QLatin1String("bookmark"))
            menu = buildBookmarkMenu();
        else if (id == QLatin1String("edit"))
            menu = buildEditMenu();
        else if (id == QLatin1String("copyto"))
            menu = buildCopytoMenu();
        else if (id == QLatin1String("more"))
            menu = buildSystemMenu();
        if (menu) {
            ViewerPopup::markTopBarMenu(menu);
            menu->setAttribute(Qt::WA_DeleteOnClose);
            menu->popup(m_topBar ? m_topBar->menuAnchorGlobal()
                                 : mapToGlobal(QPoint(width() - 200, 20)));
        }
    }
    // topmenugrab:<id>:<out.png> —— 把顶栏下拉**本体**渲染成 png。
    // offscreen 平台下 QMenu::popup 不进 activePopupWidget，--screenshot-ui 抓不到弹层，
    // 因此用 WA_DontShowOnScreen + QWidget::grab 取渲染结果（像素与实机同源，均为 QSS 渲染）。
    else if (c.startsWith(QLatin1String("topmenugrab:"))) {
        const QString rest = c.mid(12);
        const int sep = rest.indexOf(QLatin1Char(':'));
        const QString id = sep > 0 ? rest.left(sep) : rest;
        const QString out = sep > 0 ? rest.mid(sep + 1) : QStringLiteral("Temp/topmenu-grab.png");
        QMenu *menu = id == QLatin1String("browse") ? buildBrowseMenu()
                    : id == QLatin1String("slideshow") ? buildSlideshowMenu()
                    : id == QLatin1String("bookmark") ? buildBookmarkMenu()
                    : id == QLatin1String("edit") ? buildEditMenu()
                    : id == QLatin1String("copyto") ? buildCopytoMenu()
                    : id == QLatin1String("more") ? buildSystemMenu() : nullptr;
        if (menu) {
            menu->setAttribute(Qt::WA_DontShowOnScreen);
            menu->ensurePolished();
            menu->adjustSize();
            if (menu->actions().value(0) && !menu->actions().at(0)->isSeparator()) {
                menu->setActiveAction(menu->actions().at(0));
            }
            const QPixmap px = menu->grab();
            QDir().mkpath(QFileInfo(out).absolutePath());
            px.save(out);
            menu->deleteLater();
        }
    }
    // toprclick —— 走真实标题栏右键链路（TopBar 发出 systemMenuRequested）。
    else if (c == QLatin1String("toprclick")) {
        if (m_topBar) {
            m_topBar->probeSystemMenu();
        }
    }
    // topmenudump:<id> —— 打印顶栏下拉的行几何/标签宽度/可用宽度（列宽诊断）。
    else if (c.startsWith(QLatin1String("topmenudump:"))) {
        const QString id = c.mid(12);
        QMenu *menu = id == QLatin1String("browse") ? buildBrowseMenu()
                    : id == QLatin1String("edit") ? buildEditMenu()
                    : id == QLatin1String("more") ? buildSystemMenu() : nullptr;
        if (menu) {
            menu->popup(mapToGlobal(QPoint(40, 40)));
            const QFont fL = UiStyle::font(13);
            const QFontMetrics fmL(fL);
            QStringList lines;
            lines << QStringLiteral("menu=%1x%2 hint=%3x%4 fontpx=%5 pt=%6")
                         .arg(menu->width()).arg(menu->height())
                         .arg(menu->sizeHint().width()).arg(menu->sizeHint().height())
                         .arg(fL.pixelSize()).arg(fL.pointSizeF());
            for (QAction *a : menu->actions()) {
                const QRect row = menu->actionGeometry(a);
                if (a->isSeparator())
                    continue;
                const QString label = a->text().section(QLatin1Char('\t'), 0, 0);
                const int adv = fmL.horizontalAdvance(label);
                lines << QStringLiteral("row=%1,%2,%3,%4 adv=%5 text=%6")
                             .arg(row.x()).arg(row.y()).arg(row.width()).arg(row.height())
                             .arg(adv).arg(label);
            }
            QDir().mkpath(QStringLiteral("Temp"));
            QFile f(QStringLiteral("Temp/topmenu-dump.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream(&f) << lines.join(QLatin1Char('\n')) << QLatin1Char('\n');
            }
            menu->close();
            menu->deleteLater();
        }
    }
    // ctxhoverdel —— 弹出菜单并把光标移到「删除」行上，截图验收危险行
    // （图标危险色 + 低饱和危险悬停底、文字保持中性）。
    else if (c == QLatin1String("ctxhoverdel")) {
        QMenu *menu = buildContextMenu();
        menu->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
        for (QAction *a : menu->actions()) {
            if (a->property(CtxMenu::kDangerProp).toBool()) {
                QCursor::setPos(menu->mapToGlobal(menu->actionGeometry(a).center()));
                break;
            }
        }
    }
    // quickcfg:<id/id/... | empty | default> —— 回归前置：直接改顶部快捷区配置。
    //   用 '/' 分隔 id：逗号是 --smoke 的命令分隔符，这里不能再抢。
    //   id/id/... = 自定义顺序（内部仍归一化：去重 / 过滤非法 / 截断 5 项）
    //   empty     = 显式清空（整行与分隔线消失）
    //   default   = 删键，回到出厂五项
    // 下一次 buildContextMenu() 即生效（配置每次弹菜单现读，不缓存）。
    else if (c.startsWith(QLatin1String("quickcfg:"))) {
        const QString arg = c.mid(9);
        if (arg == QLatin1String("default")) {
            Config::instance().settings().remove(
                QStringLiteral("config/appmenu/quick_actions"));
            Config::instance().settings().sync();
        } else if (arg == QLatin1String("empty")) {
            Config::instance().setAppMenuQuickActions({});
        } else {
            Config::instance().setAppMenuQuickActions(
                arg.split(QLatin1Char('/'), Qt::SkipEmptyParts));
        }
    }
    // ctxquickhover:<n> —— 弹出菜单并把**真实光标**移到快捷区第 n 个按钮上，
    // 截图验收普通悬停（12）与删除悬停（15，Tooltip 同帧可见）。
    else if (c.startsWith(QLatin1String("ctxquickhover:"))) {
        auto *menu = qobject_cast<CtxMenu *>(buildContextMenu());
        menu->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
        QTimer::singleShot(200, menu, [menu, n = c.mid(14).toInt()]() {
            if (n >= 0 && n < menu->quickActions().size()) {
                menu->setQuickHover(n);
                QCursor::setPos(menu->mapToGlobal(menu->quickButtonRect(n).center()));
            }
        });
    }
    // ctxquickleave —— 验收 leaveEvent 清理：对当前已弹出的快捷菜单先强制悬停
    // 第 2 格，再发送 QEvent::Leave，截图应看不到悬停底与 Tooltip。
    else if (c == QLatin1String("ctxquickleave")) {
        if (auto *menu = qobject_cast<CtxMenu *>(QApplication::activePopupWidget())) {
            menu->setQuickHover(2);
            // 真实场景鼠标已移出菜单；探针也把光标挪到菜单左侧再发 Leave，
            // 否则 paint 的“光标兜底悬停”会把高亮重新算回来。
            const QRect g = menu->geometry();
            QCursor::setPos(QPoint(g.left() - 40, g.center().y()));
            QEvent leave(QEvent::Leave);
            QApplication::sendEvent(menu, &leave);
        }
    }
    // ctxquickdel —— 快捷区删除悬停（按 id 定位，不再依赖“删除在最后”的旧顺序）。
    else if (c == QLatin1String("ctxquickdel")) {
        auto *menu = qobject_cast<CtxMenu *>(buildContextMenu());
        menu->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
        QTimer::singleShot(200, menu, [menu]() {
            const QList<QAction *> qas = menu->quickActions();
            for (int i = 0; i < qas.size(); ++i) {
                if (qas.at(i)->property(CtxMenu::kIdProp).toString()
                    == QLatin1String("delete_file")) {
                    menu->setQuickHover(i);
                    QCursor::setPos(menu->mapToGlobal(menu->quickButtonRect(i).center()));
                    break;
                }
            }
        });
    }
    // ctxquickpress:<n> —— 弹出菜单并对快捷区第 n 个按钮注入真实鼠标按下
    // （不释放），截图验收按下态（14，深 #171819 / 浅 #DCDDE1）。
    else if (c.startsWith(QLatin1String("ctxquickpress:"))) {
        auto *menu = qobject_cast<CtxMenu *>(buildContextMenu());
        menu->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
        QTimer::singleShot(200, menu, [menu, n = c.mid(14).toInt()]() {
            if (n >= 0 && n < menu->quickActions().size()) {
                const QPoint local = menu->quickButtonRect(n).center();
                QApplication::sendEvent(menu, new QMouseEvent(
                    QEvent::MouseButtonPress, local, menu->mapToGlobal(local),
                    Qt::LeftButton, Qt::LeftButton, Qt::NoModifier));
            }
        });
    }
    // ctxquickclick:<n> —— 与鼠标释放同一条触发路径触发快捷区第 n 个按钮
    // （QAction::trigger + 关闭菜单），验收「从顶部触发同一命令」。
    else if (c.startsWith(QLatin1String("ctxquickclick:"))) {
        auto *menu = qobject_cast<CtxMenu *>(buildContextMenu());
        menu->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
        QTimer::singleShot(200, menu, [menu, n = c.mid(14).toInt()]() {
            menu->triggerQuick(n);
        });
    }
    // ctxmenuenter:<path> —— 弹出菜单、焦点落到 path 后注入回车走 QMenu 原生激活。
    // path 三种写法：id:<id>（#70 按 id 寻址，快捷区/正文均可命中）、q<N>（旧快捷区
    // 下标，保留兼容）、纯数字（旧正文下标，保留兼容）。
    else if (c.startsWith(QLatin1String("ctxmenuenter:"))) {
        const QString path = c.mid(13);
        auto *menu = qobject_cast<CtxMenu *>(buildContextMenu());
        menu->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
        QTimer::singleShot(200, menu, [menu, path]() {
            if (path.startsWith(QLatin1String("id:"))) {
                const QString id = path.mid(3);
                bool hitQuick = false;
                const QList<QAction *> qas = menu->quickActions();
                for (int i = 0; i < qas.size(); ++i) {
                    if (qas.at(i)->property(CtxMenu::kIdProp).toString() == id) {
                        menu->setQuickFocus(i);
                        hitQuick = true;
                        break;
                    }
                }
                if (!hitQuick) {
                    std::function<QAction *(QMenu *)> findById = [&](QMenu *m) -> QAction * {
                        const QList<QAction *> acts = m->actions();
                        for (QAction *a : acts) {
                            if (a->property(CtxMenu::kIdProp).toString() == id) {
                                return a;
                            }
                            if (QMenu *sub = a->menu()) {
                                if (QAction *hit = findById(sub)) {
                                    return hit;
                                }
                            }
                        }
                        return nullptr;
                    };
                    if (QAction *a = findById(menu)) {
                        menu->setActiveAction(a);
                    }
                }
            } else if (path.startsWith(QLatin1Char('q'))) {
                menu->setQuickFocus(path.mid(1).toInt());
            } else {
                const int k = path.toInt();
                const QList<QAction *> acts = appMenuBodyActions(menu);
                if (k >= 0 && k < acts.size()) {
                    menu->setActiveAction(acts.at(k));
                }
            }
            QTimer::singleShot(150, menu, [menu]() {
                QApplication::postEvent(menu, new QKeyEvent(
                    QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier));
            });
        });
    }
    // ctxmenuclick:<id> —— #85 回归探针：用**真实鼠标事件**（QMouseEvent press +
    // release，走 CtxMenu 的 mousePressEvent / mouseReleaseEvent 全链路）点击
    // id 对应的正文行，把「鼠标点击到底有没有生效」落成可断言的事实。
    // 与 ctxmenuenter 的区别：后者走 setActiveAction + 回车，**绕过** Qt 的鼠标
    // 命中测试，因此此前一直测不出 #85。键盘路径正常而鼠标路径失效正是本单根因。
    // 报告必须在关闭生效**之前**同步落盘（窗口一关进程就退，延后写会丢证据）：
    // 先发 press/release，再 processEvents 让排队的 close() 真正执行，然后立刻写
    // Temp/ctxclick-report.txt（closed=1 即主窗口确实关了）。
    else if (c.startsWith(QLatin1String("ctxmenuclick:"))) {
        const QString id = c.mid(13);
        auto *menu = qobject_cast<CtxMenu *>(buildContextMenu());
        menu->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
        QTimer::singleShot(300, menu, [this, menu, id]() {
            std::function<QAction *(QMenu *)> findById = [&](QMenu *m) -> QAction * {
                const QList<QAction *> acts = m->actions();
                for (QAction *a : acts) {
                    if (a->property(CtxMenu::kIdProp).toString() == id) {
                        return a;
                    }
                    if (QMenu *sub = a->menu()) {
                        if (QAction *hit = findById(sub)) {
                            return hit;
                        }
                    }
                }
                return nullptr;
            };
            QAction *target = findById(menu);
            const QRect row = target ? menu->actionGeometry(target) : QRect();
            const QPoint c = row.center();
            const int menuH = menu->height();
            const bool inMenu = target && row.isValid() && row.bottom() + 1 <= menuH;
            // 真实鼠标按下 + 释放（与用户左键点击同一条事件链路）
            QMouseEvent press(QEvent::MouseButtonPress, c, menu->mapToGlobal(c),
                              Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(menu, &press);
            const bool activeAfterPress = (menu->activeAction() == target);
            QMouseEvent release(QEvent::MouseButtonRelease, c, menu->mapToGlobal(c),
                                Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(menu, &release);
            // 让排队的 close()（singleShot(0)）与菜单收尾真正跑完，再同步落盘。
            for (int i = 0; i < 20 && isVisible(); ++i) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            const bool closed = !isVisible();
            if (QFile f(QStringLiteral("Temp/ctxclick-report.txt"));
                f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                ts.setEncoding(QStringConverter::Utf8);
                ts << "id=" << id
                   << " found=" << (row.isValid() ? 1 : 0)
                   << " rowgeom=" << row.x() << ',' << row.y() << ','
                   << row.width() << ',' << row.height()
                   << " menuh=" << menuH
                   << " inmenu=" << (inMenu ? 1 : 0)
                   << " activeafterpress=" << (activeAfterPress ? 1 : 0)
                   << " closed=" << (closed ? 1 : 0)
                   << '\n';
            }
        });
    }
    // opendialog:<file> —— 「文件 → 打开」链路的验收探针。
    // 原生 Windows 对话框无法在无桌面交互的会话里脚本化，这里用同一个
    // QFileDialog 的非原生模式（选择器语义一致），确认后仍落回 onOpen 使用的
    // 同一个 openFileFitting()，只验证「选择器 → 打开 → 上屏」这段接线。
    else if (c.startsWith(QLatin1String("opendialog:"))) {
        const QString file = c.mid(11);
        QFileDialog dlg(this, tr("打开图片"));
        dlg.setOption(QFileDialog::DontUseNativeDialog, true);
        dlg.setFileMode(QFileDialog::ExistingFile);
        dlg.setNameFilter(DirectoryLoader::imageFilter());
        dlg.setDirectory(QFileInfo(file).absolutePath());
        dlg.selectFile(file);
        QTimer::singleShot(400, &dlg, [&dlg, file]() {
            dlg.selectFile(file);
            // accept() 是 protected slot：走元对象系统调用，等价于用户点「打开」
            QMetaObject::invokeMethod(&dlg, "accept", Qt::DirectConnection);
        });
        if (dlg.exec() == QDialog::Accepted && !dlg.selectedFiles().isEmpty()) {
            openFileFitting(dlg.selectedFiles().first());
        }
    }
    // openpicker|<outdir>|<testdir>|<testfile> —— 统一「打开」选择器取证
    // （2026-11-21 打开入口单）。用 | 分隔而非 :，Windows 路径本身带冒号。
    // 走 makeOpenPickerDialog（与 onOpen 同一个构造函数），量三件事：
    // ① 文件侧：accept 后 selectedFiles 命中测试文件，并抓一张选择器自渲染图；
    // ② 文件夹侧：点「打开文件夹」钮后 folderTarget 等于测试目录、对话框已关闭；
    // ③ 文案清单：确认钮/取消钮/自定义钮的实际文字，防「两个都叫打开」这类回归。
    else if (c.startsWith(QLatin1String("openpicker|"))) {
        const QStringList a = c.mid(11).split(QLatin1Char('|'));
        const QString outDir = a.value(0);
        const QString testDir = a.value(1);
        const QString testFile = a.value(2);
        if (outDir.isEmpty() || testDir.isEmpty() || testFile.isEmpty()) {
            return;
        }
        QDir().mkpath(outDir);
        auto wait = [](int ms) {
            QEventLoop loop;
            QTimer::singleShot(ms, &loop, &QEventLoop::quit);
            loop.exec();
        };
        const QFileInfo wantFile(testFile);
        const QFileInfo wantDir(testDir);

        QStringList log;
        // 分阶段落盘：探针中途若崩，stage 文件能指出停在哪一步（比「没日志」可判定）
        const auto stage = [outDir](const char *t) {
            QFile f(outDir + QStringLiteral("/open-picker-stage.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                f.write(t);
                f.write("\n");
            }
        };
        stage("begin");
        // —— ① 文件侧 ——
        QString fileFolderTarget;
        QFileDialog *fileDlg = makeOpenPickerDialog(&fileFolderTarget);
        stage("dialog-built");
        fileDlg->setDirectory(testDir);
        fileDlg->selectFile(testFile);
        fileDlg->show();
        stage("shown");
        wait(500);   // 等目录列表/按钮布局稳定再抓
        stage("waited");
        const QImage shot = fileDlg->grab().toImage();
        stage("grabbed");
        const QString shotPath = outDir + QStringLiteral("/open-picker-file.png");
        shot.save(shotPath);
        fileDlg->selectFile(testFile);
        // accept() 是 protected slot：走元对象系统调用，等价于用户点「打开」
        QMetaObject::invokeMethod(fileDlg, "accept", Qt::DirectConnection);
        stage("accepted");
        const QStringList sel = fileDlg->selectedFiles();
        const bool filePickOk = !sel.isEmpty()
                                && QFileInfo(sel.first()) == wantFile
                                && fileFolderTarget.isEmpty();
        // 文案清单：确认钮/取消钮/自定义钮的实际文字（防「两个都叫打开」回归）
        QStringList texts;
        for (QPushButton *b : fileDlg->findChildren<QPushButton *>()) {
            texts << QStringLiteral("%1[%2]").arg(b->text(), b->objectName());
        }
        log << QStringLiteral("dialogTitle=%1").arg(fileDlg->windowTitle());
        log << QStringLiteral("selectedFiles=%1")
                   .arg(sel.isEmpty() ? QStringLiteral("<empty>") : sel.first());
        log << QStringLiteral("filePick=%1")
                   .arg(filePickOk ? QStringLiteral("PASS") : QStringLiteral("FAIL"));
        log << QStringLiteral("screenshot=%1 size=%2x%3")
                   .arg(shotPath).arg(shot.width()).arg(shot.height());
        log << QStringLiteral("buttons=%1").arg(texts.join(QStringLiteral(", ")));
        fileDlg->deleteLater();
        stage("file-side-done");

        // —— ② 文件夹侧 ——
        stage("dir-side-begin");
        QString dirTarget;
        QFileDialog *dirDlg = makeOpenPickerDialog(&dirTarget);
        dirDlg->setDirectory(testDir);
        dirDlg->show();
        stage("dir-shown");
        wait(500);
        QPushButton *folderBtn = dirDlg->findChild<QPushButton *>(QStringLiteral("openFolderButton"));
        stage(folderBtn ? "dir-btn-found" : "dir-btn-missing");
        bool folderPickOk = false;
        if (folderBtn) {
            folderBtn->click();
            stage("dir-btn-clicked");
            folderPickOk = !dirTarget.isEmpty() && QFileInfo(dirTarget) == wantDir
                           && !dirDlg->isVisible();
        }
        log << QStringLiteral("folderButton=%1")
                   .arg(folderBtn ? QStringLiteral("found") : QStringLiteral("MISSING"));
        log << QStringLiteral("folderTarget=%1")
                   .arg(dirTarget.isEmpty() ? QStringLiteral("<empty>") : dirTarget);
        log << QStringLiteral("folderPick=%1")
                   .arg(folderPickOk ? QStringLiteral("PASS") : QStringLiteral("FAIL"));
        dirDlg->deleteLater();
        stage("dir-side-done");

        log << QStringLiteral("RESULT=%1")
                   .arg(filePickOk && folderPickOk ? QStringLiteral("PASS")
                                                   : QStringLiteral("FAIL"));
        QFile f(outDir + QStringLiteral("/open-picker-log.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << log.join(QLatin1Char('\n')) << '\n';
        }
    }
    // hamgroupmenu|<outbase> —— 三横线菜单二级（嵌套）子菜单四角取证
    // （2026-11-21 子菜单修整单）。与 groupmenu 的区别：根菜单是顶栏三横线，
    // 二级菜单走 ViewerMenu::create(nested=true) 的 rounded 分支；采样四角，
    // 四角颜色应与页面背景一致（真透明），而不是 #ffffff 方角或纯黑块。
    else if (c.startsWith(QLatin1String("hamgroupmenu|"))) {
        // 可选第三段：hamgroupmenu|<outbase>|keys —— 子菜单弹出后按键盘走两格再截屏
        // （键盘路径与鼠标路径共用同一 popup，四角判定同样成立）。
        const QStringList spec = c.mid(13).split(QLatin1Char('|'));
        const QString outBase = spec.value(0).trimmed();
        const bool withKeys = spec.value(1).trimmed() == QLatin1String("keys");
        if (outBase.isEmpty()) {
            return;
        }
        QDir().mkpath(QFileInfo(outBase).absolutePath());
        // 清理启动期可能弹出的模态提示（如本机缺 libheif 链时的解码提示框）：
        // 它盖在子菜单上会把四角采样量成弹窗底色，取证必须先清场。
        if (QWidget *modal = QApplication::activeModalWidget()) {
            modal->close();
        }
        QMenu *root = buildHamburgerMenu();
        QMenu *sub = findSubmenuDeep(root->actions(), [this](QMenu *m) {
            return m->actions().contains(actPrevFrame);
        });
        const QPoint base = mapToGlobal(QPoint(width() / 2 - 180, height() / 3));
        root->popup(base);
        if (sub) {
            QTimer::singleShot(350, sub, [sub, base, root]() {
                if (root->isVisible() && !sub->isVisible()) {
                    sub->popup(base + QPoint(root->width() - 8, -6));
                }
            });
        }
        if (withKeys && sub) {
            // 键盘：Down ×2 → 选中第二行，再 Up 回一格，证明键盘导航后仍可正常绘制
            QTimer::singleShot(700, sub, [sub]() {
                for (int i = 0; i < 2; ++i) {
                    QKeyEvent ev(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
                    QApplication::sendEvent(sub, &ev);
                }
            });
            QTimer::singleShot(950, sub, [sub]() {
                QKeyEvent ev(QEvent::KeyPress, Qt::Key_Up, Qt::NoModifier);
                QApplication::sendEvent(sub, &ev);
            });
        }
        // 1.2s 后真实截屏：嵌套 popup 的自渲染 grab 与屏幕合成结果可能不同，
        // 四角透明/黑块只有真实屏抓才看得出来（沿用 groupmenu 的取证口径）。
        QTimer::singleShot(1200, this, [this, root, sub, outBase]() {
            QScreen *scr = sub ? QGuiApplication::screenAt(sub->geometry().center()) : nullptr;
            if (!scr) {
                scr = QGuiApplication::primaryScreen();
            }
            if (!scr) {
                return;
            }
            const QImage shot = scr->grabWindow(0).toImage();
            shot.save(outBase + QStringLiteral("-screen.png"));
            QFile f(outBase + QStringLiteral("-pixels.txt"));
            if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                return;
            }
            QTextStream ts(&f);
            ts << "grab=" << shot.width() << "x" << shot.height() << "\n";
            const QRect gr = root->geometry();
            ts << "rootRect=" << gr.x() << "," << gr.y() << " " << gr.width() << "x"
               << gr.height() << "\n";
            if (!sub || !sub->isVisible()) {
                ts << "subVisible=false\n";
                ts << "RESULT=FAIL(no submenu)\n";
                return;
            }
            const QRect gs = sub->geometry();
            ts << "subRect=" << gs.x() << "," << gs.y() << " " << gs.width() << "x"
               << gs.height() << "\n";
            // 截屏是物理像素图，菜单 geometry 是逻辑像素：按「物理宽/逻辑宽」换算
            // （Windows 显示缩放 100%/125%/150% 下 devicePixelRatio 拿不到真实比例）。
            const QRect sg = scr->geometry();
            const qreal sx = sg.width() > 0 ? qreal(shot.width()) / qreal(sg.width()) : 1.0;
            const qreal sy = sg.height() > 0 ? qreal(shot.height()) / qreal(sg.height()) : 1.0;
            auto px = [&shot, &sg, sx, sy](const QPoint &logical) {
                const QPoint p(qRound((logical.x() - sg.x()) * sx),
                               qRound((logical.y() - sg.y()) * sy));
                return shot.pixelColor(p);
            };
            ts << "screenLogical=" << sg.width() << "x" << sg.height() << " scale=" << sx
               << "x" << sy << "\n";
            // 四角：内缩 2px 采样（避开 1px 描边与抗锯齿过渡带）
            const QPoint pts[4] = {
                QPoint(gs.left() + 2, gs.top() + 2),
                QPoint(gs.right() - 2, gs.top() + 2),
                QPoint(gs.left() + 2, gs.bottom() - 2),
                QPoint(gs.right() - 2, gs.bottom() - 2),
            };
            const char *names[4] = { "cornerTL", "cornerTR", "cornerBL", "cornerBR" };
            for (int i = 0; i < 4; ++i) {
                ts << names[i] << '=' << px(pts[i]).name() << "\n";
            }
            ts << "subCenter=" << px(gs.center()).name() << "\n";
            // 页面背景参考点：空状态左下角一块纯背景区（避开居中文字/按钮与底岛）。
            // 探针在无图启动下跑（欢迎页），该点就是菜单圆角应该「露」出来的页面色。
            const QPoint pagePt = mapToGlobal(QPoint(40, height() - 40));
            const QColor page = px(pagePt);
            ts << "pageBg=" << page.name() << " at=" << pagePt.x() << "," << pagePt.y()
               << "\n";
            // 判定：四角 ≈ 页面背景（三通道差和 ≤18）= 真透明；
            // 纯白方角（#ffffff vs 页面 #f3f4f6 之类）差和约 12~18 之内也算通过，
            // 故另加一条硬判：四角不得为纯白 #ffffff 且不得为纯黑 #000000。
            bool ok = true;
            for (int i = 0; i < 4; ++i) {
                const QColor q = px(pts[i]);
                const int d = qAbs(q.red() - page.red()) + qAbs(q.green() - page.green())
                              + qAbs(q.blue() - page.blue());
                if (d > 18) {
                    ok = false;
                }
                if (q == QColor(Qt::white) || q == QColor(Qt::black)) {
                    ok = false;
                }
            }
            ts << "cornerVsPageMaxDelta=" << (ok ? QStringLiteral("<=18") : QStringLiteral(">18"))
               << "\n";
            ts << "RESULT=" << (ok ? QStringLiteral("PASS") : QStringLiteral("FAIL")) << "\n";
        });
    }
    // settingscombo:<page>:<index> —— 切页并展开第 index 个可见下拉。
    // 顶栏回归的验收点：下拉是「设置对话框」的 popup，不是 TopBar 自有菜单，
    // 展开期间主窗口顶栏必须保持隐藏。
    else if (c.startsWith(QLatin1String("settingscombo:"))) {
        const QStringList a = c.mid(14).split(QLatin1Char(':'));
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        // 与 settingspage / switchprobe 一致：未激活的对话框上 showPopup()，
        // 弹层会因父窗口非激活被 Qt 立即收起，探针读到 popup=0。
        dlg->raise();
        dlg->activateWindow();
        dlg->probeOpenCombo(dlg->probePageIndex(a.value(0)), a.value(1).toInt());
    }
    // settingspage:<id|index> 与 settingsgeo / settingscombo 使用同一份页面登记表。
    else if (c.startsWith(QLatin1String("settingspage:"))) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->raise();
        dlg->activateWindow();
        dlg->probePageAtSize(dlg->probePageIndex(c.mid(13)), 0, 0);
    }
    // switchprobe:<outdir>[:<W>x<H>] —— 开关统一规格验收（2026-11-22）：逐页几何落盘、
    // 点开关 / 整行点击 / 空格 / 父关子灰自检、焦点环与两页整窗截图。
    else if (c.startsWith(QLatin1String("switchprobe:"))) {
        const QStringList a = c.mid(12).split(u':');
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->raise();
        dlg->activateWindow();
        int w = 0;
        int h = 0;
        if (a.size() > 1) {
            const QStringList sz = a.value(1).split(u'x');
            w = sz.value(0).toInt();
            h = sz.value(1).toInt();
        }
        dlg->probeSwitchAcceptance(a.value(0), w, h);
    }
    // settingsgeo:<page>:<W>x<H> —— 最小窗口验收：把设置窗摆到指定尺寸再切页。
    else if (c.startsWith(QLatin1String("settingsgeo:"))) {
        const QStringList a = c.mid(12).split(u':');
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->raise();
        dlg->activateWindow();
        const QStringList sz = a.value(1).split(u'x');
        const int page = dlg->probePageIndex(a.value(0));
        dlg->probePageAtSize(page, sz.value(0).toInt(), sz.value(1).toInt(),
                             a.value(2) == QLatin1String("bottom"),
                             a.value(3) == QLatin1String("fold"));
    }
    // menudump —— 把三横菜单的完整信息架构（含二级菜单、快捷键、勾选/可用态）
    // 追加到 Temp/v2-menu.txt，供逐项核对；不弹菜单、不点任何业务槽。
    else if (c == QLatin1String("menudump")) {
        QFile f(QStringLiteral("Temp/v2-menu.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            std::function<void(QMenu *, int)> dump = [&](QMenu *menu, int depth) {
                for (QAction *a : menu->actions()) {
                    const QString pad(depth * 2, QLatin1Char(' '));
                    if (a->isSeparator()) {
                        ts << pad << "----\n";
                        continue;
                    }
                    ts << pad << (a->isChecked() ? "[x] " : "[ ] ") << a->text();
                    if (!a->shortcut().isEmpty()) {
                        ts << "  <" << a->shortcut().toString(QKeySequence::NativeText) << '>';
                    }
                    if (!a->isEnabled()) {
                        ts << "  (disabled)";
                    }
                    if (a->isCheckable()) {
                        ts << "  (checkable)";
                    }
                    ts << '\n';
                    if (a->menu()) {
                        dump(a->menu(), depth + 1);
                    }
                }
            };
            QMenu *menu = buildHamburgerMenu();
            dump(menu, 0);
            menu->deleteLater();
        }
    }
    // scheme:light|dark —— 仅验收用：覆盖应用级 colorScheme，模拟 Windows 深浅色
    // 变化（不动系统设置，不污染用户桌面）。配合 theme=system 验证「跟随系统」：
    // 主题应即时切换、设置页禁用开关应同步刷新，且取消后回到快照值。
    else if (c.startsWith(QLatin1String("scheme:"))) {
        const QString v = c.mid(7).trimmed();
        if (v == QLatin1String("light"))
            QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Light);
        else if (v == QLatin1String("dark"))
            QGuiApplication::styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    }
    // —— 临时几何探针（M-05 返工取证）：打开设置→键盘页，dump 关键部件几何 ——
    // 取证用，M-05 交付前删除。输出追加到 Temp/keyboard-layout-20261105/geom.txt，
    // 每行带 dpr 与窗口尺寸，便于 100%/125% 两档对比。
    else if (c == QLatin1String("keygeom")) {
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        QTimer::singleShot(1500, dlg, [dlg]() {
            // 语言无关：键盘页固定为第 5 个 checkable 导航项（原按「键盘」文案定位）。
            const auto btns = dlg->findChildren<QPushButton *>(QStringLiteral("navItem"));
            QList<QPushButton *> navs;
            for (QPushButton *b : btns) {
                if (b->isCheckable()) {
                    navs.append(b);
                }
            }
            constexpr int kKeyboardPage = 5;
            if (kKeyboardPage < navs.size()) {
                navs.at(kKeyboardPage)->click();
            }
            QTimer::singleShot(900, dlg, [dlg]() {
                QFile f(QStringLiteral("Temp/keyboard-layout-20261105/geom.txt"));
                if (!f.open(QIODevice::Append | QIODevice::Text)) {
                    return;
                }
                QTextStream ts(&f);
                auto fmt = [](QWidget *w) {
                    if (!w) return QStringLiteral("null");
                    const QRect r = w->geometry();
                    return QStringLiteral("x=%1 y=%2 %3x%4 (bottom=%5)")
                        .arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height())
                        .arg(r.y() + r.height());
                };
                auto *rowsArea = dlg->findChild<QScrollArea *>(QStringLiteral("keyRowsArea"));
                auto *rowsBox = dlg->findChild<QWidget *>(QStringLiteral("keyRowsBox"));
                auto *table = dlg->findChild<QWidget *>(QStringLiteral("keyTable"));
                auto *head = dlg->findChild<QWidget *>(QStringLiteral("keyHead"));
                auto *hint = dlg->findChild<QLabel *>(QStringLiteral("pageHint"));
                ts << "=== dpr=" << dlg->devicePixelRatioF()
                   << " dlgClient=" << dlg->width() << 'x' << dlg->height()
                   << " dlgFrame=" << fmt(dlg) << "\n";
                // 外层滚动区（内容区共用）：从 rowsArea 往上找最近的 QScrollArea
                QWidget *w = rowsArea ? rowsArea->parentWidget() : nullptr;
                QScrollArea *outer = nullptr;
                while (w) {
                    if (auto *sa = qobject_cast<QScrollArea *>(w)) {
                        if (sa != rowsArea) { outer = sa; break; }
                    }
                    w = w->parentWidget();
                }
                ts << "outerViewport=" << (outer ? fmt(outer->viewport()) : QStringLiteral("null"))
                   << "\n";
                ts << "hint=" << fmt(hint) << " head=" << fmt(head)
                   << " table=" << fmt(table) << "\n";
                ts << "rowsArea=" << fmt(rowsArea)
                   << " maxH=" << (rowsArea ? rowsArea->maximumHeight() : -1)
                   << " sizeHintH=" << (rowsArea ? rowsArea->sizeHint().height() : -1)
                   << " minH=" << (rowsArea ? rowsArea->minimumHeight() : -1)
                   << "\n";
                if (rowsArea) {
                    ts << "rowsAreaViewport=" << fmt(rowsArea->viewport())
                       << " vbarVisible=" << (rowsArea->verticalScrollBar()->isVisible() ? 1 : 0)
                       << " vbarValue=" << rowsArea->verticalScrollBar()->value()
                       << " vbarMax=" << rowsArea->verticalScrollBar()->maximum() << "\n";
                }
                ts << "rowsBox=" << fmt(rowsBox)
                   << " sizeHint=" << (rowsBox ? rowsBox->sizeHint().height() : -1) << "\n";
                if (rowsBox && rowsBox->layout()) {
                    if (auto *boxLay = qobject_cast<QVBoxLayout *>(rowsBox->layout())) {
                        ts << "rowsBoxLay: count=" << boxLay->count()
                           << " margins=" << boxLay->contentsMargins().left() << ','
                           << boxLay->contentsMargins().top() << ','
                           << boxLay->contentsMargins().right() << ','
                           << boxLay->contentsMargins().bottom()
                           << " spacing=" << boxLay->spacing() << "\n";
                    }
                    // 首行与末行几何：判断行组是否被推离顶部
                    for (int i : {0, 1}) {
                        if (auto *iw = rowsBox->layout()->itemAt(i)
                                           ? rowsBox->layout()->itemAt(i)->widget()
                                           : nullptr) {
                            ts << "  first[" << i << "] " << fmt(iw) << "\n";
                        }
                    }
                    // 最后两行（末行 + 末条分隔线）的几何：留白 = rowsArea 可视底 − 末行底
                    const int n = rowsBox->layout()->count();
                    for (int i = qMax(0, n - 2); i < n; ++i) {
                        if (auto *iw = rowsBox->layout()->itemAt(i)->widget()) {
                            ts << "  item[" << i << "] " << fmt(iw) << "\n";
                        }
                    }
                    const int lastRowBottom = [&]() {
                        for (int i = n - 1; i >= 0; --i) {
                            if (auto *iw = rowsBox->layout()->itemAt(i)->widget()) {
                                if (iw->height() > 4) {   // 分隔线高 1，行高 32
                                    return iw->geometry().y() + iw->geometry().height();
                                }
                            }
                        }
                        return -1;
                    }();
                    const int visBottom = rowsArea ? rowsArea->viewport()->height() : -1;
                    ts << "lastRowBottomInBox=" << lastRowBottom
                       << " viewportBottom=" << visBottom
                       << " gap=" << (visBottom - lastRowBottom) << "\n";
                }
                ts << "\n";
                f.close();

                // 第二次 dump：缩小窗口到 600 高，测整行吸附 + 滚到底留白
                dlg->resize(dlg->width(), 600);
                QTimer::singleShot(800, dlg, [dlg]() {
                    auto *ra = dlg->findChild<QScrollArea *>(QStringLiteral("keyRowsArea"));
                    auto *rb = dlg->findChild<QWidget *>(QStringLiteral("keyRowsBox"));
                    // 先滚到底
                    if (ra) ra->verticalScrollBar()->setValue(ra->verticalScrollBar()->maximum());
                    QTimer::singleShot(300, dlg, [dlg, ra, rb]() {
                        QFile f2(QStringLiteral("Temp/keyboard-layout-20261105/geom.txt"));
                        if (!f2.open(QIODevice::Append | QIODevice::Text)) return;
                        QTextStream ts2(&f2);
                        ts2 << "=== after resize to 600h (scrolled to bottom) ===\n";
                        ts2 << "dlgClient=" << dlg->width() << 'x' << dlg->height() << "\n";
                        ts2 << "rowsAreaH=" << (ra ? ra->height() : -1)
                            << " maxH=" << (ra ? ra->maximumHeight() : -1)
                            << " sizeHintH=" << (ra ? ra->sizeHint().height() : -1) << "\n";
                        if (ra) {
                            ts2 << "viewportH=" << ra->viewport()->height()
                                << " vbarVisible=" << (ra->verticalScrollBar()->isVisible() ? 1 : 0)
                                << " vbarMax=" << ra->verticalScrollBar()->maximum() << "\n";
                        }
                        if (rb && rb->layout() && ra) {
                            const int n = rb->layout()->count();
                            int lastRowBottom = -1;
                            for (int i = n - 1; i >= 0; --i) {
                                if (auto *iw = rb->layout()->itemAt(i)->widget()) {
                                    if (iw->height() > 4) { lastRowBottom = iw->geometry().y() + iw->height(); break; }
                                }
                            }
                            // 滚到底后，可视底 = viewportH + vbarValue，但末行在 box 坐标系
                            // 实际留白 = viewportH - (lastRowBottom - vbarValue)
                            const int vbarVal = ra->verticalScrollBar()->value();
                            const int gap = ra->viewport()->height() - (lastRowBottom - vbarVal);
                            ts2 << "lastRowBottomInBox=" << lastRowBottom
                                << " vbarVal=" << vbarVal
                                << " gapAtBottom=" << gap << "\n";
                        }
                        ts2 << "\n";
                    });
                });
            });
        });
    }
    // —— 键盘自定义验收探针（批次 D1，截图 + config 取证用）——
    else if (c == QLatin1String("keyconflict")) {
        // 把「删除」行热键改成 Ctrl+P（撞固定动作「打印」）走真实保存链路：
        // 应弹占用提示、冲突行高亮、config 不落盘。证据截图落 Temp/keys-conflict-*.png。
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        QTimer::singleShot(400, dlg, [dlg]() { dlg->probeKeyConflict(); });
    }
    else if (c == QLatin1String("keyreset")) {
        // footer「恢复默认」全链路（确认框自动答「是」）→ 14 项回出厂键位；
        // 之后 report 的 keys= 字段应回到出厂值。
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        connect(dlg, &QObject::destroyed, this, [this]() { applyShortcutConfig(); });
        QTimer::singleShot(400, dlg, [dlg]() { dlg->probeResetDefaults(); });
    }
    else if (c.startsWith(QLatin1String("pagereset:"))) {
        // 页级「恢复本页默认」全链路（切页 → 点按钮 → 确认框自动答「是」），
        // 用于取证「只删本页键、其它页不动」。参数为页序号。
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        const int page = dlg->probePageIndex(c.mid(10));
        QTimer::singleShot(400, dlg, [dlg, page]() { dlg->probeResetPage(page); });
    }
    else if (c == QLatin1String("convert")) {
        auto *dlg = new BatchConvertDialog(m_dir->files(), this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        // 非模态：--screenshot-ui 在没有模态框时按 activeWindow 取图，主窗口已激活，
        // 不主动抢焦点就会截成主窗口而不是本对话框。
        dlg->raise();
        dlg->activateWindow();
    }
    // —— 二级界面第 4 批（弹窗）验收探针，2026-11-22 ——
    // gammadlg：走真实入口 onGamma()（模态 exec），--screenshot-ui 截 activeModalWidget。
    // 需要先有一张图（--smoke 首图就绪后才派发命令，天然满足）。
    else if (c == QLatin1String("gammadlg")) {
        onGamma();
    }
    // bookmarksdlg：走真实入口 onEditBookmarks()（F3 同一槽，模态 exec）。
    // 列表要有内容才看得出行样式，先攒书签：--smoke fav,next,fav,bookmarksdlg
    else if (c == QLatin1String("bookmarksdlg")) {
        onEditBookmarks();
    }
    // saveprompt[:out]：设置窗造一条待保存草稿后走真实 reject() 链路弹
    // 「保存更改？」三选一；按钮顺序/默认/焦点由 SettingsDialog 探针落盘。
    else if (c.startsWith(QLatin1String("saveprompt"))) {
        QString out = QStringLiteral("Temp/saveprompt.txt");
        if (c.startsWith(QLatin1String("saveprompt:")))
            out = c.mid(11).trimmed();
        auto *dlg = new SettingsDialog(this);
        dlg->setAttribute(Qt::WA_DeleteOnClose);
        dlg->show();
        dlg->raise();
        dlg->activateWindow();
        QTimer::singleShot(700, dlg, [dlg, out]() { dlg->probeSavePrompt(out); });
    }
    // 验收探针：模拟 Tab 开关信息面板（走 actToggleMeta toggled 同一链路），
    // 用于对比「smoke info 直开」与「Tab 切换」两条路径下面板几何差异
    else if (c == QLatin1String("tabtoggle")) {
        if (actToggleMeta) {
            actToggleMeta->setChecked(!actToggleMeta->isChecked());
        }
    }
    else if (c == QLatin1String("tabname")) {
        // 冒烟：合成 Shift+TAB（与真实按键同一条 keyPressEvent 链路）
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_Backtab, Qt::ShiftModifier);
        QApplication::sendEvent(this, &ev);
    }
    else if (c.startsWith(QLatin1String("clickb:"))) {
        // 冒烟：向画布投递真实鼠标按下/松开（走 ImageCanvas 的映射判定），
        // 用法 clickb:left|right|middle|x|y:<x>:<y>（画布视口坐标）
        const QStringList parts = c.split(QLatin1Char(':'));
        const QString which = parts.value(1);
        const Qt::MouseButton btn = (which == QLatin1String("left")) ? Qt::LeftButton
                                   : (which == QLatin1String("right")) ? Qt::RightButton
                                   : (which == QLatin1String("middle")) ? Qt::MiddleButton
                                   : (which == QLatin1String("x")) ? Qt::XButton1
                                                                    : Qt::XButton2;
        const QPoint pos(parts.value(2).toInt(), parts.value(3).toInt());
        if (m_canvas) {
            QMouseEvent pr(QEvent::MouseButtonPress, pos,
                           m_canvas->viewport()->mapToGlobal(pos), btn, btn, Qt::NoModifier);
            QMouseEvent rl(QEvent::MouseButtonRelease, pos,
                           m_canvas->viewport()->mapToGlobal(pos), btn, Qt::NoButton,
                           Qt::NoModifier);
            QApplication::sendEvent(m_canvas->viewport(), &pr);
            QApplication::sendEvent(m_canvas->viewport(), &rl);
        }
    }
    else if (c.startsWith(QLatin1String("dblclickb:"))) {
        // 冒烟：投递 Qt 真实的双击事件序列（四步缺一不可，否则
        // mouseDoubleClickEvent 永不触发，双击最大化就没法自动验）。
        // 用法 dblclickb:left:<x>:<y>（画布视口坐标）。
        const QStringList parts = c.split(QLatin1Char(':'));
        const QString which = parts.value(1);
        const Qt::MouseButton btn = (which == QLatin1String("left")) ? Qt::LeftButton
                                   : (which == QLatin1String("right")) ? Qt::RightButton
                                                                      : Qt::XButton1;
        const QPoint pos(parts.value(2).toInt(), parts.value(3).toInt());
        if (m_canvas) {
            const QPoint global = m_canvas->viewport()->mapToGlobal(pos);
            QMouseEvent pr(QEvent::MouseButtonPress, pos, global, btn, btn, Qt::NoModifier);
            QMouseEvent rl1(QEvent::MouseButtonRelease, pos, global, btn, Qt::NoButton,
                            Qt::NoModifier);
            QMouseEvent dbl(QEvent::MouseButtonDblClick, pos, global, btn, btn, Qt::NoModifier);
            QMouseEvent rl2(QEvent::MouseButtonRelease, pos, global, btn, Qt::NoButton,
                            Qt::NoModifier);
            QApplication::sendEvent(m_canvas->viewport(), &pr);
            QApplication::sendEvent(m_canvas->viewport(), &rl1);
            QApplication::sendEvent(m_canvas->viewport(), &dbl);
            QApplication::sendEvent(m_canvas->viewport(), &rl2);
        }
    }
    else if (c.startsWith(QLatin1String("dragb:"))) {
        // 冒烟：投递 press → 若干 move → release，位移超过 isClick 的 3px 阈值，
        // 用来验「中央拖动不翻页、不最大化」。用法 dragb:left|right|middle:<x1>:<y1>:<x2>:<y2>
        const QStringList parts = c.split(QLatin1Char(':'));
        const QString which = parts.value(1);
        const Qt::MouseButton btn = (which == QLatin1String("left")) ? Qt::LeftButton
                                   : (which == QLatin1String("right")) ? Qt::RightButton
                                   : (which == QLatin1String("middle")) ? Qt::MiddleButton
                                                                       : Qt::XButton1;
        const QPoint from(parts.value(2).toInt(), parts.value(3).toInt());
        const QPoint to(parts.value(4).toInt(), parts.value(5).toInt());
        if (m_canvas) {
            QWidget *vp = m_canvas->viewport();
            QMouseEvent pr(QEvent::MouseButtonPress, from, vp->mapToGlobal(from), btn, btn,
                           Qt::NoModifier);
            QApplication::sendEvent(vp, &pr);
            // 分 5 步移动，模拟真实拖拽轨迹（一步跳过去可能被当成无位移）
            for (int s = 1; s <= 5; ++s) {
                const QPoint mid(from.x() + (to.x() - from.x()) * s / 5,
                                 from.y() + (to.y() - from.y()) * s / 5);
                QMouseEvent mv(QEvent::MouseMove, mid, vp->mapToGlobal(mid), Qt::NoButton,
                               btn, Qt::NoModifier);
                QApplication::sendEvent(vp, &mv);
            }
            QMouseEvent rl(QEvent::MouseButtonRelease, to, vp->mapToGlobal(to), btn, Qt::NoButton,
                           Qt::NoModifier);
            QApplication::sendEvent(vp, &rl);
        }
    }
    else if (c.startsWith(QLatin1String("wheelb:"))) {
        // 冒烟：向画布视口投递一个真实滚轮刻度（走 ImageCanvas::wheelEvent 的
        // 映射派发）。用法 wheelb:<up|down>[:<x>:<y>]，默认视口中心。
        const QStringList parts = c.split(QLatin1Char(':'));
        const int delta = parts.value(1) == QLatin1String("down") ? -120 : 120;
        if (m_canvas) {
            QWidget *vp = m_canvas->viewport();
            const QPoint pos(parts.size() >= 4 ? parts.value(2).toInt() : vp->width() / 2,
                             parts.size() >= 4 ? parts.value(3).toInt() : vp->height() / 2);
            QWheelEvent ev(QPointF(pos), QPointF(vp->mapToGlobal(pos)), QPoint(0, 0),
                           QPoint(0, delta), Qt::NoButton, Qt::NoModifier,
                           Qt::NoScrollPhase, false);
            QApplication::sendEvent(vp, &ev);
        }
    }
    else if (c == QLatin1String("filter")) {
        // 冒烟：把打开对话框的过滤器串写出来，用于核对「所有图片」是否在首项、
        // 以及 PSD/RAW/常规图扩展名是否都在首项里。对话框本身不打开。
        if (QFile f(QStringLiteral("Temp/filter-report.txt")); f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            const QStringList all = DirectoryLoader::imageFilter().split(QStringLiteral(";;"));
            QTextStream ts(&f);
            ts.setEncoding(QStringConverter::Utf8);
            ts << "count=" << all.size() << "\n";
            for (int i = 0; i < all.size(); ++i) {
                ts << "[" << i << "] " << all.at(i) << "\n";
            }
        }
    }
    else if (c == QLatin1String("info")) {
        // 直开信息 HUD：走 actToggleMeta 真实链路（动效/几何/菜单勾选同 Tab 开）
        if (actToggleMeta && !actToggleMeta->isChecked()) {
            actToggleMeta->setChecked(true);
        }
    }
    else if (c == QLatin1String("noop")) {
        // 冒烟定时序列的占位命令（用于把两条 previewstate 拉开）。
    }
    else if (c == QLatin1String("previewstate")) {
        // 定向回归探针：只读状态，不改图、不写源。字段供 CTest 断言。
        QDir().mkpath(QStringLiteral("Temp"));
        QFile f(QStringLiteral("Temp/preview-state.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            const bool pending = !m_tilePreviewPath.isEmpty()
                                 && m_tilePreviewPath == m_currentPath;
            const bool previewOnly = !m_previewOnlyPath.isEmpty()
                                     && m_previewOnlyPath == m_currentPath;
            ts << "pending=" << (pending ? 1 : 0)
               << " previewOnly=" << (previewOnly ? 1 : 0)
               << " tile=" << (m_displayedPyramid ? 1 : 0)
               << " guarded=" << (previewPixelsPending() ? 1 : 0)
               << " zoommode=" << m_zoomMode
               << " zoom=" << QString::number(m_canvas ? m_canvas->effectiveZoom() : -1.0,
                                              'f', 3)
               << " srcw=" << m_sourceImage.width()
               << " srch=" << m_sourceImage.height()
               << " curw=" << m_currentImage.width()
               << " curh=" << m_currentImage.height()
               << " lastw=" << m_lastShownPixelSize.width()
               << " lasth=" << m_lastShownPixelSize.height()
               << " srcsize=" << m_previewSourceSize.width()
               << "x" << m_previewSourceSize.height()
               << " netrot=" << m_netRotation
               << " file=" << QFileInfo(m_currentPath).fileName()
               << " l0tile=";
            if (m_pyramid && m_displayedPyramid) {
                const QImage l0 = m_pyramid->cachedTile(0, 0, 0);
                ts << (l0.isNull() ? QStringLiteral("0")
                                   : QStringLiteral("%1x%2").arg(l0.width()).arg(l0.height()));
            } else {
                ts << QStringLiteral("0");
            }
            ts << "\n";
            f.close();
        }
    }
    // 验收探针：切换信息 HUD 可见性（= Tab 真实链路：showHud/dismiss+菜单同步），
    // 验证折叠态跨翻图/重开保持
    else if (c == QLatin1String("infotoggle")) {
        if (actToggleMeta) {
            actToggleMeta->setChecked(!actToggleMeta->isChecked());
        }
    }
    // #67 验真探针：切到性能页 / 点真实按钮 / 写当前读数（只走产品同一条链路）。
    else if (c.startsWith(QLatin1String("hudpage:"))) {
        if (m_metadata) {
            m_metadata->setPage(c.endsWith(QLatin1String("perf")) ? 1 : 0);
        }
    }
    else if (c.startsWith(QLatin1String("hudsegclick:"))) {
        if (m_metadata) {
            m_metadata->clickSegment(c.mid(12).toInt());
        }
    }
    else if (c == QLatin1String("perfclear")) {
        if (m_metadata && m_metadata->m_perfClearBtn) {
            m_metadata->m_perfClearBtn->click();
        }
    }
    else if (c == QLatin1String("perfretest")) {
        if (m_metadata && m_metadata->m_perfRetestBtn) {
            m_metadata->m_perfRetestBtn->setEnabled(true);
            m_metadata->m_perfRetestBtn->click();
        }
    }
    else if (c == QLatin1String("perftoggle")) {
        if (m_metadata && m_metadata->m_perfSwitch) {
            m_metadata->m_perfSwitch->click();
        }
    }
    else if (c.startsWith(QLatin1String("perfreport"))) {
        QString out = QStringLiteral("Temp/perf-report.txt");
        if (c.startsWith(QLatin1String("perfreport:"))) {
            out = c.mid(11).trimmed();
        }
        if (m_metadata) {
            QFile f(out);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                ts << m_metadata->perfProbeText();
            }
        }
    }
    // 验收探针：合成 Esc 键（与真实按键同一条 keyPressEvent 链路），
    // 验证「HUD 可见时第一次 Esc 只关 HUD」的优先级
    else if (c == QLatin1String("esc")) {
        QKeyEvent ev(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(this, &ev);
    }
    // 验收探针：模拟应用失活（走 onActivationChanged 真实处理函数），
    // 验证失活后信息 HUD 与菜单勾选保持可见
    else if (c == QLatin1String("deactivate")) {
        onActivationChanged(false);
    }
    // #50 验收探针：关闭删除确认后按间隔连续触发 onDeleteFile（后台异步，
    // 每次由 m_deletePending 防重入）。仅 --smoke 可达，不写产品配置以外的状态。
    else if (c.startsWith(QLatin1String("delburst:"))) {
        const QStringList a = c.mid(9).split(QLatin1Char(':'));
        const int n = qBound(1, a.value(0).toInt(), 100);
        const int gap = qBound(100, a.value(1).toInt(), 10000);
        Config::instance().settings().setValue(QStringLiteral("config/delete_confirm"), false);
        Config::instance().settings().sync();
        auto *timer = new QTimer(this);
        auto *count = new int(0);
        connect(timer, &QTimer::timeout, this, [this, timer, count, n]() {
            if (*count >= n) {
                timer->stop();
                timer->deleteLater();
                delete count;
                return;
            }
            ++(*count);
            onDeleteFile();
        });
        timer->start(gap);
    }
    // #50：同一事件循环内连按两次 Delete，验证第二次被 pending 挡下。
    else if (c == QLatin1String("deldouble")) {
        Config::instance().settings().setValue(QStringLiteral("config/delete_confirm"), false);
        Config::instance().settings().sync();
        onDeleteFile();
        onDeleteFile();
    }
    // #50：落盘删除在飞状态与当前目录剩余张数（只读）。
    else if (c.startsWith(QLatin1String("delstate:"))) {
        const QString out = c.mid(9).trimmed();
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "deletePending=" << (m_deletePending.active() ? 1 : 0)
               << " path=" << m_currentPath
               << " dirCount=" << (m_dir ? m_dir->count() : -1)
               << '\n';
        }
    }
    // #50：给当前模态对话框合成回答（no=Esc 取默认 No，yes=方向键+回车）。
    else if (c.startsWith(QLatin1String("dlganswer:"))) {
        const QStringList parts = c.mid(10).split(QLatin1Char(':'));
        const QString ans = parts.value(0);
        const int delay = qBound(100, parts.value(1).toInt(), 20000);
        QTimer::singleShot(delay, this, [ans]() {
            QWidget *dlg = QApplication::activeModalWidget();
            if (!dlg) {
                return;
            }
            // 直接点对应的 QMessageBox 按钮，避免 Windows 下焦点/键位差异。
            if (auto *mb = qobject_cast<QMessageBox *>(dlg)) {
                QAbstractButton *btn = mb->button(ans == QLatin1String("yes")
                                                      ? QMessageBox::Yes : QMessageBox::No);
                if (btn) {
                    btn->click();
                    return;
                }
            }
            QKeyEvent key(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(dlg, &key);
        });
    }
    // #50 P1 验收探针：确认框显示 A → 嵌套事件循环内由真幻灯片定时器翻到 B →
    // 按 Yes/No/关闭。仅驱动真实入口（onDeleteFile / m_slideshowTimer /
    // onSlideshowTick），测试期间不真删由 AsyncTrash 的 dry-run env 硬拦截。
    // 语法：delrace:<yes|no|close|double>:<stepMs>:<answerMs>:<prefix>
    //   prefix 为相对当前目录的文件前缀（不含盘符冒号，避免和 : 分隔冲突）。
    else if (c.startsWith(QLatin1String("delrace:"))) {
        const QStringList a = c.mid(8).split(QLatin1Char(':'));
        const QString mode = a.value(0);
        const int stepMs = qBound(50, a.value(1).toInt(), 10000);
        const int answerMs = qBound(stepMs + 50, a.value(2).toInt(), 20000);
        const QString prefix = a.value(3).trimmed();
        auto writeFile = [](const QString &path, const QString &text) {
            QFile f(path);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                f.write(text.toUtf8());
            }
        };
        // 硬护栏：没有 dry-run/模拟 env 就拒绝运行，保证该探针任何情况下都不会
        // 走到真实 QFile::moveToTrash（即使外部忘了设置测试 env）。
        const bool dryRunArmed = qgetenv("SOLEVIEW_TRASH_DRYRUN") == "1"
                                 || qgetenv("SOLEVIEW_TRASH_TEST_FAIL") == "1"
                                 || qgetenv("SOLEVIEW_TRASH_TEST_OK") == "1";
        if (!dryRunArmed) {
            writeFile(prefix + QStringLiteral(".refused.txt"),
                      QStringLiteral("refused: dry-run env not set\n"));
            return;
        }
        Config::instance().settings().setValue(QStringLiteral("config/delete_confirm"), true);
        Config::instance().settings().sync();
        if (mode == QLatin1String("double")) {
            // 确认期间从嵌套循环再触发一次 Delete：应被弹窗前占位的 pending 挡下。
            QTimer::singleShot(stepMs, this, [this]() { onDeleteFile(); });
        } else {
            // 真幻灯片定时器：短间隔启动，tick 走 onSlideshowTick → onNext。
            m_slideshowTimer->setInterval(stepMs);
            setSlideshow(true);
        }
        QTimer::singleShot(answerMs, this, [this, mode, prefix, writeFile]() {
            setSlideshow(false);
            QWidget *dlg = QApplication::activeModalWidget();
            QString text;
            if (auto *mb = qobject_cast<QMessageBox *>(dlg)) {
                text = mb->text();
            }
            // 落盘确认框文案与「答话时刻」的当前路径，证明框里是 A、循环里已翻到 B。
            writeFile(prefix + QStringLiteral(".dialog.txt"),
                      QStringLiteral("modal=%1\ntext=%2\npath=%3\n")
                          .arg(dlg ? 1 : 0)
                          .arg(text, m_currentPath));
            if (!dlg) {
                return;
            }
            if (mode == QLatin1String("no")) {
                if (auto *mb = qobject_cast<QMessageBox *>(dlg)) {
                    if (QAbstractButton *btn = mb->button(QMessageBox::No)) {
                        btn->click();
                        return;
                    }
                }
                QKeyEvent key(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                QApplication::sendEvent(dlg, &key);
            } else if (mode == QLatin1String("close")) {
                dlg->close();
            } else {   // yes / double
                if (auto *mb = qobject_cast<QMessageBox *>(dlg)) {
                    if (QAbstractButton *btn = mb->button(QMessageBox::Yes)) {
                        btn->click();
                        return;
                    }
                }
            }
        });
        onDeleteFile();   // 阻塞在模态嵌套循环；上面的 singleShot 在循环内执行
        // 删除完成回调（dry-run 下立即返回）后的状态，用于确认 B 视图未被覆盖。
        QTimer::singleShot(1200, this, [this, prefix, writeFile]() {
            writeFile(prefix + QStringLiteral(".after.txt"),
                      QStringLiteral("pending=%1\npath=%2\ndisplayed=%3\ndirCount=%4\n")
                          .arg(m_deletePending.active() ? 1 : 0)
                          .arg(m_currentPath, m_displayedPath)
                          .arg(m_dir ? m_dir->count() : -1));
        });
    }

    // #68 验收探针：关闭当前可见设置窗（含 --smoke settings 创建的未登记实例），
    // 便于随后 settingshudcheck 观察 HUD 是否保留。仅 --smoke 路径可达。
    else if (c == QLatin1String("settingsclose")) {
        SettingsDialog *dlg = qobject_cast<SettingsDialog *>(m_settingsDlg.data());
        if (!dlg || !dlg->isVisible()) {
            const QWidgetList tops = QApplication::topLevelWidgets();
            for (QWidget *top : tops) {
                if (auto *candidate = qobject_cast<SettingsDialog *>(top)) {
                    if (candidate->isVisible()) {
                        dlg = candidate;
                        break;
                    }
                }
            }
        }
        if (dlg) {
            dlg->close();
        }
    }
    // #68 验收探针：在设置窗激活后调用真实 onActivationChanged(false)，
    // 落盘「是否识别为应用内顶层窗 + HUD/菜单勾选态」。只读观察，不改产品行为。
    else if (c.startsWith(QLatin1String("settingshudcheck"))) {
        const QString prefix = QStringLiteral("settingshudcheck:");
        const QString out = c.startsWith(prefix) ? c.mid(prefix.size()).trimmed()
                                                 : QStringLiteral("Temp/settings-hud-probe.txt");
        const bool inApp = appInternalWindowActive();
        // 只在设置窗确实激活时合成一次 ActivationChange(false)；关闭设置后
        // 主窗是真的 active，强行合成会人为制造失活（探针自身污染验收）。
        if (inApp) {
            onActivationChanged(false);
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            QWidget *aw = QApplication::activeWindow();
            ts << "inAppTopLevel=" << (inApp ? 1 : 0)
               << " hud=" << (m_metadata && m_metadata->isVisible()
                              && !m_metadata->isClosing() ? 1 : 0)
               << " menuhud=" << (actToggleMeta && actToggleMeta->isChecked() ? 1 : 0)
               << " activeWindow=" << (aw ? QString::fromLatin1(aw->metaObject()->className())
                                          : QStringLiteral("null"))
               << " settingsVisible=" << (m_settingsDlg && m_settingsDlg->isVisible() ? 1 : 0)
               << " popup=" << (QApplication::activePopupWidget() ? 1 : 0)
               << " hudpage=" << (m_metadata ? m_metadata->page() : -1)
               << " sampling=" << (m_metadata && m_metadata->perfSampling() ? 1 : 0)
               << '\n';
        }
    }
    // 验收探针：真实 Tab 语义（PSD→图层面板路由 / 普通图→HUD 开关）
    else if (c == QLatin1String("tab")) {
        onTabPressed();
    }
    // 验收探针：点击 HUD「复制参数」按钮（与鼠标点击同一 clicked 链路），
    // 配合退出后读系统剪贴板验证真实复制内容
    else if (c == QLatin1String("hudcopy")) {
        if (m_metadata && m_metadata->m_copyBtn) {
            m_metadata->m_copyBtn->click();
        }
    }
    // 验收探针：把 HUD 键值全文（与「复制参数」同源，含数据行）写盘。
    // 打印尺寸这类数值行用它核对，比截图读数可靠。
    else if (c.startsWith(QLatin1String("hudtext"))) {
        QString out = QStringLiteral("Temp/hud-text.txt");
        if (c.startsWith(QLatin1String("hudtext:"))) {
            out = c.mid(8).trimmed();
        }
        if (m_metadata) {
            QFile f(out);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                ts << m_metadata->copyText() << "\n";
            }
        }
    }
    // 验收探针：铬件字体取证（#57）。写当前界面语言、族栈、主字体，以及
    // 「具」「信」两个字最终由哪个字体出形（QTextLayout 的字形 rund 的 rawFont，
    // 这是唯一能证明「拿的是简中还是日文字形来源」的口径，截图看不出族名）。
    else if (c.startsWith(QLatin1String("fontprobe"))) {
        QString out = QStringLiteral("Temp/font-report.txt");
        if (c.startsWith(QLatin1String("fontprobe:"))) {
            out = c.mid(10).trimmed();
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            const QString lang = LangRuntime::Manager::instance().effectiveCode();
            const QFont chrome = UiFont::font(12, QFont::Normal, lang);
            ts << "lang=" << lang << "\n";
            ts << "families=" << Chrome::uiFontFamilies().join(QLatin1Char('|')) << "\n";
            ts << "primary=" << QFontInfo(chrome).family() << "\n";
            for (const QString &ch : {QStringLiteral("具"), QStringLiteral("信")}) {
                QTextLayout layout(ch, chrome);
                QTextOption opt;
                opt.setWrapMode(QTextOption::NoWrap);
                layout.setTextOption(opt);
                layout.beginLayout();
                QTextLine line = layout.createLine();
                layout.endLayout();
                QString fam = QStringLiteral("<none>");
                if (line.isValid()) {
                    const QList<QGlyphRun> runs = line.glyphRuns();
                    for (const QGlyphRun &run : runs) {
                        const QString name = run.rawFont().familyName();
                        if (!name.isEmpty()) {
                            fam = name;
                            break;
                        }
                    }
                }
                ts << "glyph_" << ch << "=" << fam << "\n";
            }
        }
    }
    // 验收探针：单独弹出汉堡「浏览与显示」子菜单并自渲染截图（锁定窗口大小    // 勾选态取证）。定位语言无关：该子菜单同时含 actPrevFrame/actNextFrame。
    else if (c.startsWith(QLatin1String("lockmenu"))) {
        QString out = QStringLiteral("Temp/lock-menu.png");
        if (c.startsWith(QLatin1String("lockmenu:"))) {
            out = c.mid(9).trimmed();
        }
        QMenu *root = buildHamburgerMenu();
        QMenu *view = findSubmenuDeep(root->actions(), [this](QMenu *m) {
            return m->actions().contains(actPrevFrame) && m->actions().contains(actNextFrame);
        });
        if (!view) {
            root->deleteLater();
            return;
        }
        // 先布局再弹出：没布局过的子菜单尺寸为 0，grab() 出空图。
        view->ensurePolished();
        view->adjustSize();
        view->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
        // root 是 view 的父菜单，截图落地前不能删（否则 view 跟着没了）。
        QTimer::singleShot(500, view, [view, root, out]() {
            const QPixmap pm = view->grab();
            const bool ok = !pm.isNull() && pm.save(out);
            QFile log(QStringLiteral("Temp/lockmenu-log.txt"));
            if (log.open(QIODevice::Append | QIODevice::Text)) {
                QTextStream ts(&log);
                ts.setEncoding(QStringConverter::Utf8);
                ts << "grab visible=" << (view->isVisible() ? 1 : 0)
                   << " size=" << view->width() << 'x' << view->height()
                   << " pm=" << pm.width() << 'x' << pm.height()
                   << " saved=" << (ok ? 1 : 0) << " out=" << out << '\n';
            }
            root->deleteLater();
        });
    }
    // 验收探针：模拟应用重新激活（走 onActivationChanged 真实处理函数），
    // 验证重新激活后信息 HUD 仍保持可见
    else if (c == QLatin1String("activate")) {
        onActivationChanged(true);
    }
    // 验收探针：折叠/展开直方图（等价点「▾ 直方图」标题），配合 next 验证
    // 折叠态不被翻图重置、卡片高度跟着收紧
    else if (c == QLatin1String("histtoggle")) {
        if (m_metadata && m_metadata->m_histToggle) {
            m_metadata->m_histToggle->click();
        }
    }
    // 验收探针：收藏/取消收藏当前图（等价按 B），配合 next 连打可验收
    // 「最大书签数」上限淘汰（B4）。
    else if (c == QLatin1String("fav")) {
        onToggleFavorite();
    }
    else if (c == QLatin1String("ctxmenutime")) {
        // #124 性能探针：连续 5 次重建 + polish + 布局 + 离屏渲染右键菜单，
        // 输出各阶段平均/最小/最大毫秒数，用于对比优化前后右键卡顿。
        QList<qreal> buildMs, layoutMs, paintMs, totalMs;
        int w = 0, h = 0, count = 0;
        for (int iter = 0; iter < 5; ++iter) {
            QElapsedTimer et;
            et.start();
            QMenu *menu = buildContextMenu();
            const qreal bms = et.nsecsElapsed() / 1000000.0;
            et.restart();
            menu->ensurePolished();
            menu->adjustSize();
            const QSize sz = menu->size();
            w = sz.width();
            h = sz.height();
            if (iter == 0)
                count = appMenuBodyActions(menu).size();
            const qreal lms = et.nsecsElapsed() / 1000000.0;
            et.restart();
            QPixmap pm(sz);
            pm.fill(Qt::transparent);
            menu->render(&pm);
            const qreal pms = et.nsecsElapsed() / 1000000.0;
            delete menu;
            buildMs << bms;
            layoutMs << lms;
            paintMs << pms;
            totalMs << (bms + lms + pms);
        }
        auto stat = [](const QList<qreal> &v, qreal *mn, qreal *mx) {
            qreal sum = 0, lo = 1e9, hi = 0;
            for (qreal x : v) { sum += x; lo = qMin(lo, x); hi = qMax(hi, x); }
            *mn = lo; *mx = hi;
            return sum / qMax(1, int(v.size()));
        };
        qreal bmn, bmx, lmn, lmx, pmn, pmx, tmn, tmx;
        const qreal bavg = stat(buildMs, &bmn, &bmx);
        const qreal lavg = stat(layoutMs, &lmn, &lmx);
        const qreal pavg = stat(paintMs, &pmn, &pmx);
        const qreal tavg = stat(totalMs, &tmn, &tmx);
        if (QFile f(QStringLiteral("Temp/ctxmenu-time.txt"));
            f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts.setEncoding(QStringConverter::Utf8);
            ts << "iterations=5 size=" << w << 'x' << h << " actions=" << count << '\n'
               << QStringLiteral("build avg=%1 min=%2 max=%3\n").arg(bavg, 0, 'f', 2).arg(bmn, 0, 'f', 2).arg(bmx, 0, 'f', 2)
               << QStringLiteral("layout avg=%1 min=%2 max=%3\n").arg(lavg, 0, 'f', 2).arg(lmn, 0, 'f', 2).arg(lmx, 0, 'f', 2)
               << QStringLiteral("paint avg=%1 min=%2 max=%3\n").arg(pavg, 0, 'f', 2).arg(pmn, 0, 'f', 2).arg(pmx, 0, 'f', 2)
               << QStringLiteral("total avg=%1 min=%2 max=%3\n").arg(tavg, 0, 'f', 2).arg(tmn, 0, 'f', 2).arg(tmx, 0, 'f', 2);
        }
    }
    else if (c == QLatin1String("ctxmenu")) {
        QMenu *menu = buildContextMenu();
        // 顺带导出菜单结构：验收「窗口置顶」入口/勾选态用，把「菜单里到底有没有
        // 这一项」从看图猜变成可断言的事实（同时给出各项可点击的中心坐标）。
        // 2026-11-14 起菜单为三层收纳结构：递归导出，路径列给出层级定位。
        if (QFile f(QStringLiteral("Temp/ctxmenu-report.txt"));
            f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts.setEncoding(QStringConverter::Utf8);
            menu->ensurePolished();
            menu->adjustSize();
            const QList<QAction *> acts = appMenuBodyActions(menu);
            ts << "count=" << acts.size()
               << " topmostFlag=" << (actualTopmost() ? 1 : 0)
               << " menusize=" << menu->size().width() << 'x' << menu->size().height()
               << "\n";
            int seq = 0;
            const std::function<void(QMenu *, int, const QString &)> dump =
                [&](QMenu *m, int depth, const QString &path) {
                    // #92：跳过顶部快捷区占位，路径下标与旧版（无占位动作）一致。
                    const QList<QAction *> acts = appMenuBodyActions(m);
                    for (int i = 0; i < acts.size(); ++i) {
                        QAction *a = acts.at(i);
                        const QString here = path + QString::number(i);
                        const QString indent(depth * 2, QChar(' '));
                        if (a->isSeparator()) {
                            ts << here << '\t' << indent << "<sep>\n";
                            continue;
                        }
                        ++seq;
                        const QRect gr = m->actionGeometry(a);
                        const QString label = a->property(CtxMenu::kLabelProp).isValid()
                                                  ? a->property(CtxMenu::kLabelProp).toString()
                                                  : a->text().section(QLatin1Char('\t'), 0, 0);
                        ts << here << '\t' << indent << label
                           << "\tcheckable=" << (a->isCheckable() ? 1 : 0)
                           << "\tchecked=" << (a->isChecked() ? 1 : 0)
                           << "\tradio=" << (a->property(CtxMenu::kRadioProp).toBool() ? 1 : 0)
                           << "\tenabled=" << (a->isEnabled() ? 1 : 0)
                           << "\tgeom=" << gr.x() << ',' << gr.y() << ','
                           << gr.width() << ',' << gr.height()
                           << "\tid=" << a->property(CtxMenu::kIdProp).toString();
                        if (a->menu()) {
                            ts << "\tsubmenu=" << a->menu()->size().width() << 'x'
                               << a->menu()->size().height();
                        }
                        ts << '\n';
                        if (a->menu()) {
                            dump(a->menu(), depth + 1, here + QLatin1Char('.'));
                        }
                    }
                };
            dump(menu, 0, QString());
            ts << "commands=" << seq << '\n';
            // 顶部快捷区：每个按钮是独立 QAction（#88 起顺序/内容由配置决定，
            // 不与正文共用实例），这里导出绑定 id / 可用 / 勾选 / 几何，供同步断言。
            if (auto *root = qobject_cast<CtxMenu *>(menu); root && root->hasQuickArea()) {
                const QList<QAction *> quickActs = root->quickActions();
                ts << "quick=" << quickActs.size() << '\n';
                for (int i = 0; i < quickActs.size(); ++i) {
                    QAction *qa = quickActs.at(i);
                    const QRect gr = root->quickButtonRect(i);
                    const QString label = qa->property(CtxMenu::kLabelProp).isValid()
                                              ? qa->property(CtxMenu::kLabelProp).toString()
                                              : qa->text().section(QLatin1Char('\t'), 0, 0);
                    ts << 'q' << i << '\t' << label
                       << "\tenabled=" << (qa->isEnabled() ? 1 : 0)
                       << "\tchecked=" << (qa->isCheckable() && qa->isChecked() ? 1 : 0)
                       << "\tgeom=" << gr.x() << ',' << gr.y() << ','
                       << gr.width() << ',' << gr.height()
                       << "\tid=" << qa->property(CtxMenu::kIdProp).toString()
                       << "\tshort=" << qa->property(CtxMenu::kQuickLabelProp).toString()
                       << '\n';
                }
            } else {
                ts << "quick=0\n";
            }
        }
        menu->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
    }
    // 验收探针：置顶切换的闪一下取证。在进程内逐拍记录可见性/激活态/几何/HWND，
    // 比外部轮询可靠（外部采样会漏掉短于采样间隔的隐藏）。判定「闪」= 出现
    // visible=0 的拍，或几何/HWND 中途变化。写 Temp/topmost-flash.txt。
    else if (c == QLatin1String("topflash")) {
        if (QFile f(QStringLiteral("Temp/topmost-flash.txt"));
            f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts.setEncoding(QStringConverter::Utf8);
            auto dump = [this, &ts](const char *tag) {
                const QRect g = geometry();
                ts << tag
                   << " visible=" << (isVisible() ? 1 : 0)
                   << " active=" << (isActiveWindow() ? 1 : 0)
                   << " minimized=" << (isMinimized() ? 1 : 0)
                   << " topmost=" << (actualTopmost() ? 1 : 0)
                   << " hwnd=" << static_cast<qulonglong>(winId())
                   << " geo=" << g.x() << ',' << g.y() << ',' << g.width() << ',' << g.height()
                   << '\n';
            };
            dump("before");
            // 连拍：用 0ms singleShot 递归抓取切换过程中的中间态
            QElapsedTimer timer;
            timer.start();
            QStringList frames;
            toggleAlwaysOnTop();
            dump("after-toggle");
            // 立刻再抓 20 拍，捕捉异步的隐藏/显示
            for (int i = 0; i < 20; ++i) {
                QCoreApplication::processEvents();
                const QRect g = geometry();
                frames << QStringLiteral("%1 visible=%2 active=%3 topmost=%4 hwnd=%5 geo=%6,%7,%8,%9")
                              .arg(i)
                              .arg(isVisible() ? 1 : 0)
                              .arg(isActiveWindow() ? 1 : 0)
                              .arg(actualTopmost() ? 1 : 0)
                              .arg(static_cast<qulonglong>(winId()))
                              .arg(g.x()).arg(g.y()).arg(g.width()).arg(g.height());
            }
            for (const QString &s : frames) {
                ts << "  " << s << '\n';
            }
            dump("settled");
            ts << "elapsed_ms=" << timer.elapsed() << '\n';
        }
    }
    // 验收探针：直接弹出「浏览方式」子菜单 —— 勾选态（缩放✔ + 双页✔ 同亮）只能靠
    // --screenshot-ui 截子菜单本身来判定。按 actTwoL2R 定位，不依赖菜单文案/语言；
    // 菜单改为三层收纳后按子菜单树递归查找。
    else if (c == QLatin1String("viewmenu")) {
        QMenu *menu = buildContextMenu();
        QMenu *show = findSubmenuDeep(menu->actions(), [this](QMenu *m) {
            return m->actions().contains(actTwoL2R);
        });
        if (show) {
            show->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
        }
    }
    // 验收探针（2026-11-16 嵌套子菜单黑块复现）：先弹右键主菜单，主菜单
    // popup 活动中再嵌套弹出「浏览与显示」分组子菜单——与用户实机操作路径
    // 一致。必须配合 grab:<out.png> 抓真实合成屏幕：--screenshot-ui 的
    // QWidget::grab 不走 DWM 合成，看不出嵌套 popup 丢 per-pixel alpha 的
    // 整块黑。定位语言无关：找「其某个子菜单含 actSortName」的分组菜单。
    // ctxsubgap[:out] —— 右键一级/二级菜单贴合回归断言：悬停展开「排序方式」
    // 子菜单后，校验子菜单左缘与主菜单右缘间距为原型规定的 5px（此前 Qt 的
    // actionRect 宽度大于自绘菜单实际宽度，子菜单被推到 36px 大缝）。
    else if (c.startsWith(QLatin1String("ctxsubgap"))) {
        const QString out = c.startsWith(QLatin1String("ctxsubgap:"))
                                ? c.mid(10).trimmed()
                                : QStringLiteral("Temp/ctxsubgap.txt");
        QMenu *menu = buildContextMenu();
        std::function<QAction *(QMenu *)> findSortParent = [&](QMenu *m) -> QAction * {
            for (QAction *a : m->actions()) {
                if (a->menu()) {
                    if (a->menu()->actions().contains(actSortName))
                        return a;
                    if (QAction *r = findSortParent(a->menu()))
                        return r;
                }
            }
            return nullptr;
        };
        QAction *parentAct = findSortParent(menu);
        menu->popup(mapToGlobal(QPoint(width() / 2 - 180, height() / 3)));
        QCoreApplication::processEvents(QEventLoop::AllEvents, 30);
        if (parentAct && parentAct->menu()) {
            const QRect ag = menu->actionGeometry(parentAct);
            const QPoint rowCenter = ag.center();
            QMouseEvent move(QEvent::MouseMove, QPointF(rowCenter),
                             QPointF(menu->mapToGlobal(rowCenter)),
                             Qt::NoButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(menu, &move);
            QPointer<QMenu> guard(menu);
            QPointer<QMenu> subGuard(parentAct->menu());
            QTimer::singleShot(700, this, [guard, subGuard, out]() {
                if (!guard || !subGuard)
                    return;
                const int gap = subGuard->x() - (guard->x() + guard->width());
                const bool visible = subGuard->isVisible();
                const bool pass = visible && gap == 5;
                if (QFile f(out); f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                    QTextStream ts(&f);
                    ts.setEncoding(QStringConverter::Utf8);
                    ts << "menu=" << guard->x() << ',' << guard->y() << ' '
                       << guard->width() << 'x' << guard->height()
                       << " menuRight=" << (guard->x() + guard->width()) << '\n'
                       << "subVisible=" << (visible ? 1 : 0)
                       << " sub=" << subGuard->x() << ',' << subGuard->y() << ' '
                       << subGuard->width() << 'x' << subGuard->height()
                       << " gap=" << gap << " expected=5\n"
                       << "RESULT: " << (pass ? "PASS" : "FAIL") << '\n';
                }
                guard->deleteLater();
            });
        } else {
            if (QFile f(out); f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                ts << "menu=missing parent=missing RESULT: FAIL\n";
            }
            menu->deleteLater();
        }
    }
    else if (c == QLatin1String("groupmenu")) {
        QMenu *menu = buildContextMenu();
        QMenu *browse = findSubmenuDeep(menu->actions(), [this](QMenu *m) {
            for (QAction *a : m->actions()) {
                if (a->menu() && a->menu()->actions().contains(actSortName)) {
                    return true;
                }
            }
            return false;
        });
        const QPoint base = mapToGlobal(QPoint(width() / 2 - 180, height() / 3));
        menu->popup(base);
        if (browse) {
            QTimer::singleShot(350, browse, [browse, base, menu]() {
                if (menu->isVisible() && !browse->isVisible()) {
                    browse->popup(base + QPoint(menu->width() - 8, -6));
                }
            });
        }
        // 真实屏幕色值采样（嵌套 popup 黑块诊断）：1.2s 后子菜单已稳定，
        // 抓整屏并采样主/子菜单面板空白处的 RGB 落盘——纯黑 = 未绘制/未合成，
        // #242528 = 面板色正常（黑块另有来源）。
        QTimer::singleShot(1200, this, [this, menu, browse]() {
            QScreen *scr = QGuiApplication::primaryScreen();
            if (!scr) {
                return;
            }
            const QImage shot = scr->grabWindow(0).toImage();
            shot.save(QStringLiteral("Temp/ctx-group-screen.png"));
            QFile f(QStringLiteral("Temp/menu-pixels.txt"));
            if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                return;
            }
            QTextStream ts(&f);
            ts << "grab=" << shot.width() << "x" << shot.height() << "\n";
            const QRect gMain = menu->geometry();
            ts << "mainRect=" << gMain.x() << "," << gMain.y() << " "
               << gMain.width() << "x" << gMain.height() << "\n";
            if (gMain.width() > 60) {
                ts << "mainTopPad=" << QColor(shot.pixelColor(
                           gMain.left() + 30, gMain.top() + 3)).name() << "\n";
                ts << "mainPanel=" << QColor(shot.pixelColor(
                           gMain.left() + 30, gMain.top() + 40)).name() << "\n";
            }
            if (browse && browse->isVisible()) {
                const QRect gSub = browse->geometry();
                ts << "subRect=" << gSub.x() << "," << gSub.y() << " "
                   << gSub.width() << "x" << gSub.height() << "\n";
                ts << "subTopPad=" << QColor(shot.pixelColor(
                           gSub.left() + gSub.width() / 2, gSub.y() + 2)).name() << "\n";
                ts << "subBottomPad=" << QColor(shot.pixelColor(
                           gSub.left() + gSub.width() / 2, gSub.bottom() - 2)).name() << "\n";
                ts << "subMidLeft=" << QColor(shot.pixelColor(
                           gSub.left() + 6, gSub.top() + gSub.height() / 2)).name() << "\n";
            } else {
                ts << "subVisible=false\n";
            }
        });
    }
    // cropzoom:<in.png>:<out.png>:<x>:<y>:<w>:<h> —— 截图局部最近邻放大 3x。
    // 整屏 grab 里的小浮层区域人工看不清，外部图像工具不进验收链路，
    // 用本探针放大后肉眼对照（前后对照验收嵌套子菜单黑块修复时引入）。
    else if (c.startsWith(QLatin1String("cropzoom:"))) {
        const QStringList parts = c.mid(9).split(':');
        if (parts.size() == 6) {
            const QImage src(parts.at(0));
            if (!src.isNull()) {
                const QRect rect(parts.at(2).toInt(), parts.at(3).toInt(),
                                 parts.at(4).toInt(), parts.at(5).toInt());
                src.copy(rect)
                    .scaled(rect.width() * 3, rect.height() * 3,
                            Qt::IgnoreAspectRatio, Qt::FastTransformation)
                    .save(parts.at(1));
            }
        }
    }
    // 验收探针：把右键菜单的「浏览导航」子菜单**自身**渲染成 png（第 12 期文案验收用）。
    // 用法 navmenu:<out.png>；按 ] 快捷键定位该子菜单，不依赖菜单文案/语言。
    // 弹窗在后台窗口里会被系统收回，--screenshot-ui 抓不到，所以直接 grab 控件。
    else if (c.startsWith(QLatin1String("navmenu"))) {
        QString out = QStringLiteral("Temp/navmenu.png");
        const int sep = c.indexOf(QLatin1Char(':'));
        if (sep > 0) {
            out = c.mid(sep + 1);
        }
        QMenu *menu = buildContextMenu();
        // 语言无关：按 action 对象定位「浏览导航」子菜单（原按「文件夹」文案子串，
        // 非简中下会失效）。与 viewmenu 探针同一手法。
        QMenu *nav = findSubmenuDeep(menu->actions(), [this](QMenu *m) {
            return m->actions().contains(actNextFolder)
                || m->actions().contains(actPrevFolder);
        });
        if (nav) {
            nav->popup(mapToGlobal(QPoint(width() / 2 - 120, height() / 3)));
            QTimer::singleShot(400, nav, [nav, out]() {
                nav->grab().save(out);
            });
        }
    }
    // 调试/验收：把缩放与边距的**真实数值**追加到日志（截图只能看个大概）
    // 验收探针：信息面板各层高度 dump（配合有/无 EXIF 图对比定位高度 bug）
    else if (c == QLatin1String("metadump")) {
        if (m_metadata) {
            m_metadata->dumpHeights(QStringLiteral("Temp/meta-dump.txt"));
        }
    }
    // PSD 解析验收探针：psdprobe 取全量，psdprobe0 只取元信息+合成图（定位解码卡点）。
    else if (c.startsWith(QLatin1String("psdprobe0:")) || c.startsWith(QLatin1String("psdprobe:"))) {
        const bool metaOnly = c.startsWith(QLatin1String("psdprobe0:"));
        const QString psdPath = c.mid(metaOnly ? 10 : 9).trimmed();
        const PsdDocument psdDoc = PsdLoader::load(psdPath, !metaOnly);
        QFile f(QStringLiteral("Temp/psd-probe.txt"));
        if (f.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "PATH=" << psdPath
               << " canvas=" << psdDoc.canvasSize.width() << 'x' << psdDoc.canvasSize.height()
               << " composite=" << psdDoc.composite.width() << 'x' << psdDoc.composite.height()
               << " layers=" << psdDoc.layers.size()
               << " error=" << psdDoc.error
               << " limits=" << psdDoc.limitations.join(QStringLiteral(" / ")) << '\n';
            for (int i = 0; i < psdDoc.layers.size(); ++i) {
                const PsdLayer &L = psdDoc.layers.at(i);
                ts << "  [" << i << "] name=" << L.name
                   << " visible=" << (L.visible ? 1 : 0)
                   << " opacity=" << L.opacity
                   << " bounds=" << L.bounds.x() << ',' << L.bounds.y()
                   << ' ' << L.bounds.width() << 'x' << L.bounds.height()
                   << " groupDepth=" << L.groupDepth
                   << " groupStart=" << (L.groupStart ? 1 : 0)
                   << " groupEnd=" << (L.groupEnd ? 1 : 0)
                   << " blend=" << L.blendKey
                   << " previewable=" << (L.previewable ? 1 : 0)
                   << " image=" << L.image.width() << 'x' << L.image.height()
                   << " limit=" << L.limitation << '\n';
            }
        }
        if (!psdDoc.composite.isNull())
            psdDoc.composite.save(QStringLiteral("Temp/psd-composite.png"));
    }
    // wingeom —— 窗口几何读回探针（窗口几何持久化验收用）：把当前几何、
    // 还原态几何、最大化态与配置里的记录值落盘，供脚本逐像素比对。
    else if (c == QLatin1String("wingeom")) {
        const QRect g = geometry();
        const QRect ng = normalGeometry();
        Config &cfg = Config::instance();
        QFile f(QStringLiteral("Temp/wingeom-report.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "geom=" << g.x() << ',' << g.y() << ',' << g.width() << ',' << g.height() << '\n'
               << "normal=" << ng.x() << ',' << ng.y() << ',' << ng.width() << ',' << ng.height() << '\n'
               << "maximized=" << (isMaximized() ? 1 : 0) << '\n'
               << "cfg_has=" << (cfg.hasWindowGeometry() ? 1 : 0) << '\n'
               << "cfg=" << cfg.winX() << ',' << cfg.winY() << ','
               << cfg.winW() << ',' << cfg.winH() << ',' << (cfg.winMaximized() ? 1 : 0) << '\n';
            QScreen *scr = QGuiApplication::screenAt(g.center());
            if (!scr) scr = QGuiApplication::primaryScreen();
            if (scr) {
                const QRect av = scr->availableGeometry();
                ts << "screen_avail=" << av.x() << ',' << av.y() << ',' << av.width() << ',' << av.height() << '\n';
            }
        }
    }
    // winpos|x|y —— 把主窗口移到指定屏幕坐标（子菜单靠边翻转验收用：
    // 窗口贴右边时二级菜单应向左翻，不再压屏外）。用 | 分隔，避免与
    // --smoke 的逗号分命令冲突。
    else if (c.startsWith(QLatin1String("winpos|"))) {
        const QStringList a = c.mid(7).split(QLatin1Char('|'));
        if (a.size() >= 3) {
            move(a.value(1).trimmed().toInt(), a.value(2).trimmed().toInt());
        }
    }
    // PSD 图层验收探针（仅 --smoke 路径）：模拟面板/眼睛/单层预览操作
    else if (c == QLatin1String("psdpanel")) {
        togglePsdLayers();
    }
    else if (c.startsWith(QLatin1String("psdeye:"))) {
        const int i = c.mid(7).trimmed().toInt();
        if (i >= 0 && i < m_psdVisible.size()) {
            m_psdVisible[i] = !m_psdVisible.at(i);
            refreshPsdView();
        }
    }
    else if (c.startsWith(QLatin1String("psdpreview:"))) {
        const int i = c.mid(11).trimmed().toInt();
        if (i >= 0 && i < m_psdDoc.layers.size()) {
            m_psdPreviewIndex = i;
            refreshPsdView();
        }
    }
    else if (c.startsWith(QLatin1String("psdfold:"))) {
        if (m_layerPanel) m_layerPanel->toggleGroup(c.mid(8).trimmed().toInt());
    }
    else if (c == QLatin1String("psdcomposite")) {
        m_psdPreviewIndex = -1;
        refreshPsdView();
    }
    // grab:<path> —— 抓主屏整屏（不是自渲染）：验证「设置对话框的下拉展开时，
    // 主窗口顶栏是否露出来」必须让两个顶层窗口同框。
    else if (c.startsWith(QLatin1String("grab:"))) {
        const QString path = c.mid(5);
        if (QScreen *screen = QGuiApplication::primaryScreen()) {
            screen->grabWindow(0).save(path);
        }
    }
    // archreport —— 压缩包直读取证（派单 2026-11-18 §五.2 / §五.3）：
    // 条目数、自然排序抽样、当前条目三档解码耗时、进程峰值工作集。
    else if (c == QLatin1String("archreport")) {
        QFile f(QStringLiteral("Temp/archive-report.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            const QString archivePath = ArchiveStore::archivePathOf(m_currentPath);
            ts << "archive=" << (archivePath.isEmpty() ? QStringLiteral("(none)") : archivePath)
               << "\n";
            ts << "isEntry=" << (ArchiveStore::isEntryPath(m_currentPath) ? 1 : 0) << "\n";
            ts << "current=" << m_currentPath << "\n";
            ts << "displayName=" << ArchiveStore::displayName(m_currentPath) << "\n";
            ts << "windowTitle=" << windowTitle() << "\n";
            ts << "entries=" << (m_dir ? m_dir->count() : -1)
               << " index=" << (m_dir ? m_dir->index() : -1) << "\n";
            if (m_dir && !m_dir->files().isEmpty()) {
                const QStringList files = m_dir->files();
                QStringList head;
                QStringList tail;
                for (int i = 0; i < qMin(6, int(files.size())); ++i) {
                    head << QFileInfo(files.at(i)).fileName();
                }
                for (int i = qMax(0, int(files.size()) - 6); i < files.size(); ++i) {
                    tail << QFileInfo(files.at(i)).fileName();
                }
                ts << "head=" << head.join(QLatin1String(" | ")) << "\n";
                ts << "tail=" << tail.join(QLatin1String(" | ")) << "\n";
            }
            if (ArchiveStore::isEntryPath(m_currentPath)) {
                QString entryErr;
                QElapsedTimer clock;
                clock.start();
                const QImage thumb = ArchiveStore::decode(m_currentPath, QSize(240, 320), &entryErr);
                const qint64 thumbMs = clock.elapsed();
                clock.restart();
                const QImage full = ArchiveStore::decode(m_currentPath, QSize(), &entryErr);
                const qint64 fullMs = clock.elapsed();
                ts << "thumbMs=" << thumbMs << " thumb=" << thumb.width() << 'x'
                   << thumb.height() << "\n";
                ts << "fullMs=" << fullMs << " full=" << full.width() << 'x' << full.height()
                   << "\n";
                if (!entryErr.isEmpty()) {
                    ts << "decodeError=" << entryErr << "\n";
                }
            }
#ifdef Q_OS_WIN
            PROCESS_MEMORY_COUNTERS pmc{};
            if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
                ts << "peakWorkingSetMb="
                   << QString::number(double(pmc.PeakWorkingSetSize) / (1024.0 * 1024.0), 'f', 1)
                   << "\n";
                ts << "currentWorkingSetMb="
                   << QString::number(double(pmc.WorkingSetSize) / (1024.0 * 1024.0), 'f', 1)
                   << "\n";
            }
#endif
        }
    }
    // loadreport —— 图像加载诊断：把插件搜索路径、已注册的图像格式与最近一次
    // 解码失败原因落盘。空白画布取证时，这一份是唯一的可读证据。
    else if (c == QLatin1String("loadreport")) {
        QFile f(QStringLiteral("Temp/load-report.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "appDir=" << QCoreApplication::applicationDirPath() << "\n";
            ts << "libraryPaths=" << QCoreApplication::libraryPaths().join(QLatin1Char(';')) << "\n";
            ts << "supported="
               << QString::fromLatin1(QImageReader::supportedImageFormats().join(',')) << "\n";
            ts << "current=" << m_currentPath << "\n";
            ts << "idx=" << (m_dir ? m_dir->index() : -1) << "/"
               << (m_dir ? m_dir->count() : -1) << "\n";
            ts << "pixmap=" << (m_currentImage.isNull() ? 0 : 1) << " size="
               << currentImageLogicalSize().width() << "x"
               << currentImageLogicalSize().height() << "\n";
            ts << "lastError="
               << (m_lastLoadError.isEmpty() ? QStringLiteral("(none)") : m_lastLoadError)
               << "\n";
        }
    }
    // metareport[:out] —— #53 信息浮层内容转储：把面板当前键值行原样落盘，
    // 供 offscreen 验收读「大小/修改日期/EXIF」是否随内容代次更新。
    else if (c.startsWith(QLatin1String("metareport"))) {
        QString out = QStringLiteral("Temp/meta-report.txt");
        if (c.startsWith(QLatin1String("metareport:")))
            out = c.mid(11).trimmed();
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << m_metadata->copyText() << "\n";
        }
    }
    // watchreport[:Temp/xxx.txt] —— 目录监视取证：监视目录/页位/重建次数/耗时。
    // 防抖验收读 rebuilds（100 文件批量写入应只 +1）；大目录读 lastScanMs/lastRefreshMs。
    else if (c.startsWith(QLatin1String("watchreport"))) {
        QString out = QStringLiteral("Temp/watch-report.txt");
        if (c.startsWith(QLatin1String("watchreport:"))) {
            out = c.mid(12).trimmed();
        }
        if (!out.isEmpty()) {
            writeWatchReport(out);
        }
    }
    // —— 命令注册表取证（派单 2026-11-18 H1-7 第一阶段）——
    // cmd:<CMD_ID>[:<arg>] —— 走 triggerCommand 真执行一次命令，结果追加落盘，
    // 用来证明「快捷键/鼠标/探针/后续 CLI 共用同一张动作表」不是纸面约定。
    else if (c.startsWith(QLatin1String("cmd:"))) {
        const QStringList a = c.mid(4).split(QLatin1Char(':'));
        const QString id = a.value(0).trimmed();
        const QString arg = a.value(1).trimmed();
        const bool ok = triggerCommand(id, arg);
        QFile f(QStringLiteral("Temp/command-trigger.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "cmd=" << id << " arg=" << arg << " ok=" << (ok ? 1 : 0)
               << " idx=" << (m_dir ? m_dir->index() : -1) << '/' << (m_dir ? m_dir->count() : 0)
               << "\n";
        }
    }
    // cmdreport[:out] —— 命令 ID 全表 + 当前键位（回执「ID 全表」证据）
    else if (c.startsWith(QLatin1String("cmdreport"))) {
        QString out = QStringLiteral("Temp/command-report.txt");
        if (c.startsWith(QLatin1String("cmdreport:")))
            out = c.mid(10).trimmed();
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << commandReport() << "\n";
        }
    }
    // cmdcheck[:out] —— 命令表与 mk() 注册表对账（验收第 1 条的漏项证据）
    else if (c.startsWith(QLatin1String("cmdcheck"))) {
        QString out = QStringLiteral("Temp/command-check.txt");
        if (c.startsWith(QLatin1String("cmdcheck:")))
            out = c.mid(9).trimmed();
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << commandCheckReport() << "\n";
        }
    }
    else if (c == QLatin1String("report")) {
        // 顶部快捷区探针（#88 回归断言）：只描述**当前弹出的**右键菜单，没弹层时
        // 各字段给 -1，避免把上一次的残留当成本次结果。
        QStringList ctxQuick;
        QStringList ctxBody;
        int ctxQuickCount = -1;
        int ctxDup = 0;
        int ctxWidth = -1;
        bool ctxTopInBody = false;
        bool ctxSettings = false;
        if (auto *ctx = qobject_cast<CtxMenu *>(QApplication::activePopupWidget())) {
            for (QAction *a : ctx->quickActions()) {
                const QString id = a->property(CtxMenu::kIdProp).toString();
                if (!id.isEmpty()) {
                    ctxQuick << id;
                }
            }
            ctxQuickCount = int(ctxQuick.size());
            ctxWidth = ctx->width();
            std::function<void(QMenu *)> collect = [&](QMenu *m) {
                for (QAction *a : m->actions()) {
                    if (a->isSeparator() || CtxMenu::isQuickSpacer(a)) {
                        continue;
                    }
                    const QString id = a->property(CtxMenu::kIdProp).toString();
                    if (!id.isEmpty()) {
                        ctxBody << id;
                    }
                    if (a->menu()) {
                        collect(a->menu());
                    }
                }
            };
            collect(ctx);
            for (const QString &id : std::as_const(ctxBody)) {
                if (ctxQuick.contains(id)) {
                    ++ctxDup;   // 同一命令同时出现在快捷区与正文 = 去重漏了
                }
                if (id == QLatin1String("always_on_top")) {
                    ctxTopInBody = true;
                }
                if (id == QLatin1String("settings")) {
                    ctxSettings = true;
                }
            }
            if (ctxQuick.contains(QStringLiteral("settings"))) {
                ctxSettings = true;
            }
        }
        QFile f(QStringLiteral("Temp/zoom-report.txt"));
        if (f.open(QIODevice::Append | QIODevice::Text)) {
            QTextStream ts(&f);
            const QPointF ctr = m_canvas->viewCenterNormalized();
            ts << "mode=" << m_zoomMode
               << " zoom=" << QString::number(m_canvas->zoom(), 'f', 4)
               << " center=" << QString::number(ctr.x(), 'f', 4) << '/' << QString::number(ctr.y(), 'f', 4)
               << " fitWin=" << (m_canvas->isFitToWindow() ? 1 : 0)
               << " fitW=" << (m_canvas->isFitToWidth() ? 1 : 0)
               << " canvas=" << m_canvas->width() << 'x' << m_canvas->height()
               << " viewport=" << m_canvas->viewport()->width() << 'x' << m_canvas->viewport()->height()
               // 可拖行程实测：拖动验收/自由拖动返工用（range=单侧×2）
               << " scrH=" << m_canvas->horizontalScrollBar()->value() << '/'
               << m_canvas->horizontalScrollBar()->maximum()
               << " scrV=" << m_canvas->verticalScrollBar()->value() << '/'
               << m_canvas->verticalScrollBar()->maximum()
               << " margins=" << m_canvasInsets.left() << ',' << m_canvasInsets.top() << ','
               << m_canvasInsets.right() << ',' << m_canvasInsets.bottom()
               << " win=" << width() << 'x' << height()
               << " idx=" << m_dir->index() << '/' << m_dir->count()
               << " cap=" << (m_control ? m_control->size().width() : 0) << 'x'
               << (m_control ? m_control->size().height() : 0)
               << " page=" << (m_control ? m_control->page() : 0)
               << " group=" << (Config::instance().groupRawJpg() ? 1 : 0)
               << " gshowraw=" << (Config::instance().groupShowRaw() ? 1 : 0)
               << " track=" << (m_control ? m_control->trackWidth() : -1)
               << " zoomtxt=" << (m_control ? m_control->zoomText() : QString())
               << " dockfocus=" << (m_control && m_control->hasFocus() ? 1 : 0)
               << " tophidden=" << (m_topBar ? m_topBar->hiddenActionIds().size() : -1)
               << " toplock=" << (m_topLocked ? 1 : 0)
               << " borderless=" << (m_pictureBorderless ? 1 : 0)
               << " fullscreen=" << (isFullScreen() ? 1 : 0)
               << " shownTop=" << (m_topBar->isVisible() ? 1 : 0)
               << " shownDock=" << (m_control->isVisible() ? 1 : 0)
               << " geometry=" << x() << ',' << y() << ',' << width() << ',' << height()
               << " docklock=" << (m_dockLocked ? 1 : 0)
               << " pinned=" << (m_topBar && m_topBar->isPinned() ? 1 : 0)
               << " topmost=" << (actualTopmost() ? 1 : 0)
               << " weakened=" << (m_control && m_control->isWeakened() ? 1 : 0)
               << " inset=" << (m_statusOverlay ? m_statusOverlay->bottomInset() : -1)
               << " rot=" << m_netRotation
               << " vm=" << (isSpreadMode() ? m_spreadMode : m_zoomMode)
               << " spread=" << m_spreadMode
               << " icon=" << (m_control ? m_control->trackWidth() : -1)
               << " zlock=" << (m_zoomLocked ? 1 : 0)
               << " neg=" << (m_negative ? 1 : 0)
               // 连续翻页加载反馈（派单 2026-11-14）：探针据此断言等待/失败态
               << " disp=" << QFileInfo(m_displayedPath).fileName()
               << " cur=" << QFileInfo(m_currentPath).fileName()
               << " loadstate=" << (m_loadFailed ? "failed"
                                   : (m_loadStatus && m_loadStatus->isVisible()
                                          ? "waiting" : "off"))
               << " loadfail=" << (m_loadFailed ? 1 : 0)
               << " gam=" << QString::number(m_gamma, 'f', 2)
               << " stretch=" << (m_canvas && m_canvas->stretchSmall() ? 1 : 0)
               << " interp=" << m_interpMode
               // 显隐状态机相位（0 Hidden / 1 Showing / 2 Visible / 3 Hiding），
               // 滞回与防闪烁只能靠它验证，截图看不出中间态
               << " dock=" << static_cast<int>(m_dockPhase)
               << " filmstrip=" << (m_browser && m_browser->isExpanded() ? 1 : 0)
               << " filmgeo=" << (m_browser && m_browser->isVisible()
                                     ? QStringLiteral("%1,%2,%3,%4").arg(m_browser->x())
                                           .arg(m_browser->y())
                                           .arg(m_browser->width())
                                           .arg(m_browser->height())
                                     : QStringLiteral("-"))
               << " filmcurrent=" << (m_browser ? m_browser->currentIndex() : -1)
               << " filminview=" << (m_browser && m_browser->currentInView() ? 1 : 0)
               << " dockbottom=" << (m_control ? height() - m_control->y() : -1)
               << " dockvis=" << (m_control && m_control->isVisible() ? 1 : 0)
               << " dockop=" << (m_dockOpacity ? QString::number(m_dockOpacity->progress(), 'f', 2) : QStringLiteral("na"))
               << " top=" << static_cast<int>(m_topPhase)
               << " topvis=" << (m_topBar && m_topBar->isVisible() ? 1 : 0)
               << " topop=" << (m_captionOpacity ? QString::number(m_captionOpacity->opacity(), 'f', 2) : QStringLiteral("na"))
               // 弹窗归属（显隐回归断言用）：popup 表示当前确有弹层，
               // popuptop 表示它是顶栏自有菜单。两者都不参与显隐判定本身。
               << " popup=" << (QApplication::activePopupWidget() ? 1 : 0)
               << " popuptop=" << (ViewerPopup::isTopBarPopup(QApplication::activePopupWidget()) ? 1 : 0)
               // 顶部快捷区（#88）：ctxquick=实际格数 / ctxquickids=渲染顺序 /
               // ctxdup=同一 id 在正文重复出现的次数（必须 0）/
               // ctxbodytop=置顶是否在正文（快捷区没它时应为 1）/
               // ctxsettings=设置入口可达（快捷区或正文原位，critical 入口必须 1）/
               // ctxwin=弹出菜单宽度（5 格与更少格数的收窄断言）
               << " ctxquick=" << ctxQuickCount
               << " ctxquickids=" << (ctxQuick.isEmpty()
                                         ? QStringLiteral("-")
                                         : ctxQuick.join(QLatin1Char('/')))
               << " ctxdup=" << ctxDup
               << " ctxbodytop=" << (ctxTopInBody ? 1 : 0)
               << " ctxsettings=" << (ctxSettings ? 1 : 0)
               << " ctxwin=" << ctxWidth
               // 信息 HUD 状态机（Tab-HUD 回归断言用）：hud= 有效可见（关闭动画
               // 85ms 窗口内不算），menuhud= 菜单勾选态，hudfold= 直方图折叠，
               // hudgeo= 浮层几何 x,y,w,h（锚点/宽度约束验收）
               << " hud=" << (m_metadata && m_metadata->isVisible() && !m_metadata->isClosing() ? 1 : 0)
               << " menuhud=" << (actToggleMeta && actToggleMeta->isChecked() ? 1 : 0)
               << " hudfold=" << (m_metadata && m_metadata->histFolded() ? 1 : 0)
               << " hudpage=" << (m_metadata ? m_metadata->page() : -1)
               << " hudgeo=" << (m_metadata && m_metadata->isVisible()
                                     ? QStringLiteral("%1,%2,%3,%4").arg(m_metadata->x())
                                           .arg(m_metadata->y())
                                           .arg(m_metadata->width())
                                           .arg(m_metadata->height())
                                     : QStringLiteral("-"))
               // 图层浮层状态机（浮层标准统一回归断言用）：与 hud= 同口径，
               // 关闭动画 85ms 窗口内不算可见；layergeo= 浮层几何 x,y,w,h
               << " layers=" << (m_layerPanel && m_layerPanel->isVisible()
                                         && !m_layerPanel->isClosing() ? 1 : 0)
               << " layergeo=" << (m_layerPanel && m_layerPanel->isVisible()
                                       ? QStringLiteral("%1,%2,%3,%4").arg(m_layerPanel->x())
                                             .arg(m_layerPanel->y())
                                             .arg(m_layerPanel->width())
                                             .arg(m_layerPanel->height())
                                       : QStringLiteral("-"))
               << " dpr=" << devicePixelRatioF()
               << " maximized=" << (isMaximized() ? 1 : 0)
               << " winstate=" << static_cast<int>(windowState())
               // 幻灯片运行态（批次13 真实按键取证：slide=1 计时器在走，0 已停）
               << " slide=" << (m_slideshow ? 1 : 0)
               << " slide_timer=" << (m_slideshowTimer && m_slideshowTimer->isActive() ? 1 : 0)
               << " keys=" << shortcutsReport()
               << "\n";
        }
    }
    // animreport[:out] —— 动画播放探针：逐帧 tick 时刻/延迟统计丢帧与卡顿，
    // 仅 --smoke 取证用；不落配置、不参与产品行为。
    else if (c.startsWith(QLatin1String("animreport"))) {
        QString out = QStringLiteral("Temp/anim-report.txt");
        if (c.startsWith(QLatin1String("animreport:"))) {
            out = c.mid(11).trimmed();
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            const int n = m_animTraceMs.size();
            const qint64 span = n > 1 ? m_animTraceMs.last() - m_animTraceMs.first() : 0;
            qint64 nominal = 0;
            for (int d : m_animTraceDelay) {
                nominal += d;
            }
            qint64 minIv = -1, maxIv = -1, sumIv = 0;
            int late = 0;
            for (int i = 1; i < n; ++i) {
                const qint64 iv = m_animTraceMs[i] - m_animTraceMs[i - 1];
                sumIv += iv;
                if (minIv < 0 || iv < minIv) minIv = iv;
                if (maxIv < 0 || iv > maxIv) maxIv = iv;
                const int d = m_animTraceDelay.value(i, 100);
                if (iv > qRound(d * 1.5)) ++late;
            }
            ts << "playing=" << (m_animPlaying ? 1 : 0)
               << " ticks=" << n
               << " span_ms=" << span
               << " nominal_ms=" << nominal
               << " frame=" << (m_frames ? m_frames->frameIndex() : -1)
               << " frames_total=" << (m_frames ? m_frames->frameCount() : 0)
               << " behind=" << m_animBehind
               << " late=" << late;
            if (n > 1) {
                ts << " iv_min=" << minIv
                   << " iv_avg=" << QString::number(sumIv / qreal(n - 1), 'f', 1)
                   << " iv_max=" << maxIv;
            }
            ts << "\n";
            for (int i = 0; i < n; ++i) {
                ts << i << " t=" << m_animTraceMs[i]
                   << " delay=" << m_animTraceDelay[i] << "\n";
            }
        }
    }
    // playbarstate[:out] —— 播放控制栏取证：可见性/帧号/总帧/播放态/本地几何，
    // 仅 --smoke 通道落盘，不参与产品行为。
    else if (c.startsWith(QLatin1String("playbarstate"))) {
        QString out = QStringLiteral("Temp/playbar-state.txt");
        if (c.startsWith(QLatin1String("playbarstate:"))) {
            out = c.mid(13).trimmed();
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            const bool vis = m_playBar && m_playBar->isVisible();
            ts << "visible=" << (vis ? 1 : 0)
               << " playing=" << (m_playBar ? (m_playBar->playing() ? 1 : 0) : -1)
               << " index=" << (m_playBar ? m_playBar->frameIndex() : -1)
               << " total=" << (m_playBar ? m_playBar->frameTotal() : -1)
               << " slider=" << (m_playBar && m_playBar->sliderEnabled() ? 1 : 0)
               << " eligible=" << (playBarEligible() ? 1 : 0)
               << " file_index=" << (m_dir ? m_dir->index() : -1)
               << " file_total=" << (m_dir ? m_dir->count() : 0) << "\n";
            ts << "window=" << width() << "x" << height()
               << "@" << pos().x() << "," << pos().y() << "\n";
            if (m_control) {
                ts << "control=" << m_control->geometry().left() << ","
                   << m_control->geometry().top() << ","
                   << m_control->geometry().width() << "x"
                   << m_control->geometry().height()
                   << " visible=" << (m_control->isVisible() ? 1 : 0) << "\n";
            }
            if (m_browser) {
                ts << "browser=" << m_browser->geometry().left() << ","
                   << m_browser->geometry().top() << ","
                   << m_browser->geometry().width() << "x"
                   << m_browser->geometry().height()
                   << " visible=" << (m_browser->isVisible() ? 1 : 0) << "\n";
            }
            if (m_statusOverlay) {
                ts << "status=" << m_statusOverlay->geometry().left() << ","
                   << m_statusOverlay->geometry().top() << ","
                   << m_statusOverlay->geometry().width() << "x"
                   << m_statusOverlay->geometry().height() << "\n";
            }
            if (m_playBar) {
                ts << "playbar=" << m_playBar->geometry().left() << ","
                   << m_playBar->geometry().top() << ","
                   << m_playBar->geometry().width() << "x"
                   << m_playBar->geometry().height() << "\n";
                ts << m_playBar->layoutDump();
            }
            if (m_canvas) {
                const QPointF c = m_canvas->viewCenterNormalized();
                ts << "canvas_zoom=" << QString::number(m_canvas->zoom(), 'f', 3)
                   << " canvas_center=" << QString::number(c.x(), 'f', 3) << ","
                   << QString::number(c.y(), 'f', 3) << "\n";
            }
        }
    }
    // frameseek:<index> / framefirst / framelast / framerev / framefwd /
    // frameplaypause —— 播放栏动作的冒烟通道，走真实槽位，仅 --smoke 用。
    // hdrpanel / hdrev:<档> —— HDR 浮层验收（H1-8）：开合面板、设曝光。
    else if (c == QLatin1String("hdrpanel")) {
        toggleHdrPanel();
    }
    else if (c.startsWith(QLatin1String("hdrev:"))) {
        applyHdrExposure(c.mid(6).toDouble());
    }
    // hdrstat[:out] —— 曝光验收：等刷新帧落屏后，把「当前显示帧」的亮度统计写盘
    //（sRGB 均值 / 线性均值 / 过曝占比 / 当时 EV）。+1 EV 应约等于线性均值 ×2。
    else if (c.startsWith(QLatin1String("hdrstat"))) {
        QString out = QStringLiteral("Temp/hdr-stat.txt");
        if (c.startsWith(QLatin1String("hdrstat:"))) {
            out = c.mid(8).trimmed();
        }
        QTimer::singleShot(1800, this, [this, out]() {
            QFile f(out);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                return;
            }
            QTextStream ts(&f);
            ts << "path=" << m_displayedPath << "\n";
            ts << "refresh_pending=" << (m_hdrRefreshPath.isEmpty() ? 0 : 1) << "\n";
            const QImage img = m_currentImage;
            if (img.isNull()) {
                ts << "image=none\n";
                return;
            }
            const QImage s = img.scaled(320, 320, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                                 .convertToFormat(QImage::Format_RGB32);
            double srgbSum = 0.0;
            double linSum = 0.0;
            qint64 over = 0;
            qint64 n = 0;
            for (int y = 0; y < s.height(); ++y) {
                const QRgb *row = reinterpret_cast<const QRgb *>(s.constScanLine(y));
                for (int x = 0; x < s.width(); ++x) {
                    const QRgb p = row[x];
                    const double r = qRed(p) / 255.0;
                    const double g = qGreen(p) / 255.0;
                    const double b = qBlue(p) / 255.0;
                    const double y8 = 0.2126 * r + 0.7152 * g + 0.0722 * b;
                    srgbSum += y8;
                    linSum += std::pow(y8, 2.2);
                    if (qRed(p) >= 254 && qGreen(p) >= 254 && qBlue(p) >= 254) {
                        ++over;
                    }
                    ++n;
                }
            }
            ts << QStringLiteral("mean_srgb=%1 mean_linear=%2 over_ratio=%3 ev=%4\n")
                      .arg(srgbSum / n * 255.0, 0, 'f', 2)
                      .arg(linSum / n, 0, 'f', 5)
                      .arg(double(over) / double(n) * 100.0, 0, 'f', 2)
                      .arg(double(Config::instance().hdrExposureEv()), 0, 'f', 2);
        });
    }
    // hdrprobe[:out] —— H1-8 验收探针：全部走产品同一条事件链路（顶栏按钮命中区 /
    // 面板自身事件 / 滑条 / 快捷键），不直接改成员。依次验证：
    //   ① 顶栏 HDR 按钮点击开合 ② 段位点击切档（面板 mode 与配置同步）
    //   ③ 双击滑条归零 ④ Esc 关面板并回收焦点 ⑤ 开合前后画布视口一致、浮层位置合规。
    else if (c.startsWith(QLatin1String("hdrprobe"))) {
        QString out = QStringLiteral("Temp/hdr-probe.txt");
        if (c.startsWith(QLatin1String("hdrprobe:"))) {
            out = c.mid(9).trimmed();
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            const auto canvasState = [this]() {
                if (!m_canvas) {
                    return QStringLiteral("zoom=none center=none");
                }
                const QPointF c = m_canvas->viewCenterNormalized();
                return QStringLiteral("zoom=%1 center=%2,%3")
                    .arg(QString::number(m_canvas->zoom(), 'f', 4),
                         QString::number(c.x(), 'f', 4), QString::number(c.y(), 'f', 4));
            };
            // 顶栏 HDR 按钮的真实点击：按下 + 抬起都送给 TopBar 自己命中区。
            const auto clickTopBarHdr = [this]() {
                if (!m_topBar) {
                    return false;
                }
                const QRect r = m_topBar->hdrButtonRect();
                if (r.isNull()) {
                    return false;
                }
                const QPoint local = r.center();
                const QPointF global(m_topBar->mapToGlobal(local));
                QMouseEvent press(QEvent::MouseButtonPress, QPointF(local), global, Qt::LeftButton,
                                  Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(m_topBar, &press);
                QMouseEvent release(QEvent::MouseButtonRelease, QPointF(local), global,
                                    Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(m_topBar, &release);
                return true;
            };
            ts << "canvas_before=" << canvasState() << "\n";
            ts << "topbar_hdr_rect=" << (m_topBar ? m_topBar->hdrButtonRect().x() : -1) << ","
               << (m_topBar ? m_topBar->hdrButtonRect().y() : -1) << ","
               << (m_topBar ? m_topBar->hdrButtonRect().width() : -1) << "x"
               << (m_topBar ? m_topBar->hdrButtonRect().height() : -1) << "\n";
            if (m_hdrPanel && m_hdrPanel->isVisible()) {
                m_hdrPanel->hide();
            }
            ts << "click_open=" << (clickTopBarHdr() ? 1 : 0)
               << " panel_visible=" << (m_hdrPanel && m_hdrPanel->isVisible() ? 1 : 0) << "\n";
            if (m_hdrPanel) {
                ts << "panel_geo=" << m_hdrPanel->x() << "," << m_hdrPanel->y() << ","
                   << m_hdrPanel->width() << "x" << m_hdrPanel->height() << "\n";
                ts << "mode_initial=" << m_hdrPanel->mode() << "\n";
                // ① 段位点击：按面板真实命中区发左键
                for (int seg = 2; seg >= 0; --seg) {
                    const QRect r = m_hdrPanel->segmentGeometry(seg);
                    const QPoint local = r.center();
                    QMouseEvent press(QEvent::MouseButtonPress, QPointF(local),
                                      QPointF(m_hdrPanel->mapToGlobal(local)), Qt::LeftButton,
                                      Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(m_hdrPanel, &press);
                    ts << "segment_click=" << seg << " panel_mode=" << m_hdrPanel->mode()
                       << " config_mode=" << Config::instance().hdrMode() << "\n";
                }
                // ② 双击滑条归零：先把 EV 拨到 +1.5，再发真实双击
                applyHdrExposure(1.5);
                ts << "ev_before_dblclick=" << m_hdrPanel->ev() << "\n";
                if (QSlider *slider = m_hdrPanel->exposureSlider()) {
                    const QPoint local = slider->rect().center();
                    QMouseEvent dbl(QEvent::MouseButtonDblClick, QPointF(local),
                                    QPointF(slider->mapToGlobal(local)), Qt::LeftButton,
                                    Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(slider, &dbl);
                    ts << "slider_value_after=" << slider->value() << "\n";
                }
                ts << "ev_after_dblclick=" << m_hdrPanel->ev()
                   << " config_ev=" << Config::instance().hdrExposureEv() << "\n";
                ts << "canvas_open=" << canvasState() << "\n";
                // ③ Esc：关面板 + 焦点回落
                QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                QApplication::sendEvent(m_hdrPanel, &esc);
                ts << "panel_visible_after_esc=" << (m_hdrPanel->isVisible() ? 1 : 0) << "\n";
                QWidget *focus = QApplication::focusWidget();
                ts << "focus_widget="
                   << (focus ? QString::fromLatin1(focus->metaObject()->className())
                             : QStringLiteral("none"))
                   << " focus_is_canvas=" << (focus && focus == m_canvas ? 1 : 0) << "\n";
                // ④ 再点一次顶栏按钮：应重新打开；再点一次：应关闭（开合双向）
                ts << "click_reopen=" << (clickTopBarHdr() ? 1 : 0)
                   << " visible=" << (m_hdrPanel->isVisible() ? 1 : 0) << "\n";
                ts << "click_close=" << (clickTopBarHdr() ? 1 : 0)
                   << " visible=" << (m_hdrPanel->isVisible() ? 1 : 0) << "\n";
                // ⑤ 弹层外点击（图片区）：Qt 把外部点击送到 Popup 窗口时，必须收起
                //    弹层并归还画布焦点，不能吞掉点击把查看器锁死。
                ts << "click_reopen_for_outside=" << (clickTopBarHdr() ? 1 : 0)
                   << " visible=" << (m_hdrPanel->isVisible() ? 1 : 0) << "\n";
                if (m_canvas) {
                    const QPoint localOut = m_hdrPanel->mapFromGlobal(
                        m_canvas->mapToGlobal(m_canvas->rect().center()));
                    QMouseEvent outsidePress(QEvent::MouseButtonPress, QPointF(localOut),
                                             QPointF(m_hdrPanel->mapToGlobal(localOut)),
                                             Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(m_hdrPanel, &outsidePress);
                    ts << "outside_local=" << localOut.x() << "," << localOut.y()
                       << " inside_panel_rect=" << (m_hdrPanel->rect().contains(localOut) ? 1 : 0)
                       << "\n";
                }
                ts << "panel_visible_after_outside_click="
                   << (m_hdrPanel->isVisible() ? 1 : 0) << "\n";
                QWidget *focusOut = QApplication::focusWidget();
                ts << "focus_is_canvas_after_outside_click="
                   << (focusOut && focusOut == m_canvas ? 1 : 0) << "\n";
                ts << "canvas_after=" << canvasState() << "\n";
            }
        }
    }
    else if (c.startsWith(QLatin1String("frameseek:"))) {
        onSeekFrame(c.mid(10).toInt());
    }
    else if (c == QLatin1String("frameplaypause")) onPlayPause();
    else if (c == QLatin1String("framefirst")) onFirstFrame();
    else if (c == QLatin1String("framelast")) onLastFrame();
    else if (c == QLatin1String("framerev")) onPrevFrame();
    else if (c == QLatin1String("framefwd")) onNextFrame();
    // topaudit[:out] —— 顶栏结构取证：按钮 id/提示/命中区 + 文件名块。
    // 顶栏四入口移除后据此断言：没有 2..5 号残留槽、文件名块接到右组前。
    else if (c.startsWith(QLatin1String("topaudit"))) {
        QString out = QStringLiteral("Temp/topbar-audit.txt");
        if (c.startsWith(QLatin1String("topaudit:"))) {
            out = c.mid(9).trimmed();
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << (m_topBar ? m_topBar->layoutDump() : QStringLiteral("(no topbar)\n"));
        }
    }
    // hamsub:<标题> —— 弹出三横菜单并展开指定二级子菜单（配合 --screenshot-ui
    // 抓级联实拍；子菜单此时是最上层窗口）。
    else if (c.startsWith(QLatin1String("hamsub:"))) {
        const QString title = c.mid(7).trimmed();
        QMenu *menu = buildHamburgerMenu();
        ViewerPopup::markTopBarMenu(menu);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(mapToGlobal(QPoint(40, 52)));
        for (QAction *a : menu->actions()) {
            if (a->menu() && a->text() == title) {
                QMenu *sub = a->menu();
                sub->popup(menu->mapToGlobal(
                    QPoint(menu->width() + 2, menu->actionGeometry(a).top() - 6)));
                break;
            }
        }
    }
    // keyfind:<PortableText> 或 keyfind:<out>:<PortableText> —— 键盘安装结果取证：
    // 扫描全部 QAction 的快捷键，返回持有该键的动作数量与名字。旧「裁剪」绑定
    // 删除后应 hits=0。同一份报告里 cropaction=1 表示注册表仍留着 crop，必须为 0。
    else if (c.startsWith(QLatin1String("keyfind:"))) {
        const QString arg = c.mid(8).trimmed();
        QString out = QStringLiteral("Temp/keyfind.txt");
        QString seqArg = arg;
        // 键位 PortableText 不含 ':'；带前缀的写法是「输出文件:键位」。
        const int sep = arg.indexOf(QLatin1Char(':'));
        if (sep > 0) {
            out = arg.left(sep).trimmed();
            seqArg = arg.mid(sep + 1).trimmed();
        }
        const QKeySequence seq = QKeySequence::fromString(seqArg, QKeySequence::PortableText);
        int hits = 0;
        QStringList owners;
        for (QAction *a : findChildren<QAction *>()) {
            for (const QKeySequence &s : a->shortcuts()) {
                if (!seq.isEmpty() && s == seq) {
                    ++hits;
                    QString label = a->text();
                    label.remove(QLatin1Char('&'));
                    owners << label;
                }
            }
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "seq=" << seqArg << " parsed=" << seq.toString(QKeySequence::PortableText)
               << " hits=" << hits << " owners=" << owners.join(QLatin1Char('|'))
               << " cropaction=" << (m_actions.contains(QStringLiteral("crop")) ? 1 : 0)
               << " actions=" << m_actions.size() << "\n";
        }
    }
    // mouseact:<action> —— 直接走画布鼠标派发器（旧 mouse/btn_* 映射的落点），
    // 落盘动作名与裁剪模式状态。已移除的 crop 不应再进入裁剪模式。
    else if (c.startsWith(QLatin1String("mouseact:"))) {
        const QString action = c.mid(9).trimmed();
        onMouseAction(action);
        QFile f(QStringLiteral("Temp/mouseact.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "action=" << action << " cropmode=" << (m_cropMode ? 1 : 0)
               << " cropaction=" << (m_actions.contains(QStringLiteral("crop")) ? 1 : 0)
               << "\n";
        }
    }
    // hamact:<二级标题>:<项文本前缀> —— 在真实构建出来的三横菜单里定位条目并
    // 触发其 QAction（与鼠标点选走同一个槽）。落盘 found/触发文本，配合
    // --screenshot-ui 可拍「转换图片」对话框，确认入口仍在且可用。
    else if (c.startsWith(QLatin1String("hamact:"))) {
        const QString arg = c.mid(7);
        const int sep = arg.indexOf(QLatin1Char(':'));
        const QString title = sep > 0 ? arg.left(sep) : arg;
        const QString item = sep > 0 ? arg.mid(sep + 1) : QString();
        int found = 0;
        QString hit;
        QMenu *menu = buildHamburgerMenu();
        for (QAction *a : menu->actions()) {
            if (!a->menu() || a->text() != title) {
                continue;
            }
            for (QAction *leaf : a->menu()->actions()) {
                if (leaf->isSeparator() || !leaf->text().startsWith(item)) {
                    continue;
                }
                found = 1;
                hit = leaf->text();
                leaf->trigger();
                break;
            }
            break;
        }
        menu->deleteLater();
        QFile f(QStringLiteral("Temp/hamact.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "submenu=" << title << " item=" << item << " found=" << found
               << " text=" << hit << "\n";
        }
    }
    // —— 复制与剪贴板三件 验收探针（--smoke）——
    // clipcopy:exif|path|visible|file 执行对应复制；clippaste 取图；
    // clipsettext:<txt文件> / clipsetimg:<img> / clipseturl:<file> / clipclear 注入；
    // clipdump:<out> / clipstate:<out> 落证据。文本用文件传入以避开命令行中文乱码。
    else if (c.startsWith(QLatin1String("clipcopy:"))) {
        const QString kind = c.mid(9);
        if (kind == QLatin1String("exif"))          onCopyExif();
        else if (kind == QLatin1String("path"))     onCopyImagePath();
        else if (kind == QLatin1String("visible"))  onCopyVisibleImage();
        else if (kind == QLatin1String("file"))     onCopyImageFile();
        else if (kind == QLatin1String("orig"))     onCopyToClipboard();
        // J-4 取证：复制动图当前帧，配合 clipdump 校验剪贴板里的图与当前帧一致。
        else if (kind == QLatin1String("frame"))    onCopyCurrentFrame();
    }
    else if (c == QLatin1String("clippaste")) {
        onPasteFromClipboard();
    }
    else if (c.startsWith(QLatin1String("clipsettext:"))) {
        QFile f(c.mid(12));
        if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
            QGuiApplication::clipboard()->setText(
                QString::fromUtf8(f.readAll()).trimmed());
        }
    }
    else if (c.startsWith(QLatin1String("clipsetimg:"))) {
        const QImage img(c.mid(11));
        if (!img.isNull()) {
            QGuiApplication::clipboard()->setImage(img);
        }
    }
    else if (c.startsWith(QLatin1String("clipseturl:"))) {
        const QString p = c.mid(11);
        auto *mime = new QMimeData();
        mime->setUrls({ QUrl::fromLocalFile(QFileInfo(p).absoluteFilePath()) });
        QGuiApplication::clipboard()->setMimeData(mime);
    }
    else if (c == QLatin1String("clipclear")) {
        QGuiApplication::clipboard()->clear();
    }
    else if (c.startsWith(QLatin1String("clipdump:"))) {
        QFile f(c.mid(9));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            const QMimeData *m = QGuiApplication::clipboard()->mimeData();
            ts << "formats=" << (m ? m->formats().join(QLatin1Char(' ')) : QString()) << "\n";
            ts << "hasText=" << (m && m->hasText()) << " hasImage="
               << (m && m->hasImage()) << " hasUrls=" << (m && m->hasUrls()) << "\n";
            if (m && m->hasText()) {
                ts << "text=" << m->text().left(500) << "\n";
            }
            if (m && m->hasImage()) {
                const QImage im = qvariant_cast<QImage>(m->imageData());
                ts << "imageSize=" << im.width() << "x" << im.height() << "\n";
            }
            if (m && m->hasUrls()) {
                for (const QUrl &u : m->urls()) {
                    ts << "url=" << u.toLocalFile() << "\n";
                }
            }
        }
    }
    else if (c.startsWith(QLatin1String("clipstate:"))) {
        QFile f(c.mid(10));
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            ts << "current=" << m_currentPath << "\n"
               << "displayed=" << m_displayedPath << "\n"
               << "hasImage=" << (!m_currentImage.isNull()) << "\n";
        }
    }
    // 浏览行为三小件验收：按 config/etc/image_editor 触发一次「用外部编辑器打开」，
    // 用于断言参数模板切分、%1 替换与无效路径回退（走的是 Ctrl+E 同一个入口）。
    else if (c == QLatin1String("editor")) {
        onOpenWithEditor();
    }
    // 浏览行为三小件验收：向画布视口投递一次真实 QKeyEvent（L/R/U/D 或 Left/Right/Up/Down）。
    // 等价于「该键没有被 QAction 快捷键吃掉」之后的送达路径；键到底还在不在
    // 快捷键表里由同一次 report 的 keys= 字段证明，两者合起来才是完整断言。
    else if (c.startsWith(QLatin1String("arrow:"))) {
        const QString d = c.mid(6).trimmed().toUpper();
        Qt::Key key = Qt::Key_unknown;
        if (d == QLatin1String("L") || d == QLatin1String("LEFT")) {
            key = Qt::Key_Left;
        } else if (d == QLatin1String("R") || d == QLatin1String("RIGHT")) {
            key = Qt::Key_Right;
        } else if (d == QLatin1String("U") || d == QLatin1String("UP")) {
            key = Qt::Key_Up;
        } else if (d == QLatin1String("D") || d == QLatin1String("DOWN")) {
            key = Qt::Key_Down;
        }
        if (key != Qt::Key_unknown && m_canvas) {
            QKeyEvent ev(QEvent::KeyPress, key, Qt::NoModifier);
            QApplication::sendEvent(m_canvas->viewport(), &ev);
        }
    }
}
