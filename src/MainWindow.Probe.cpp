// MainWindow 的 probe/dump 实现（从 MainWindow.cpp 原样搬出，纯移动）。
// 只服务 --smoke / 环境变量探针；正常看图路径不依赖这些函数。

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
#include "StyledMenu.h"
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
inline short xFromLparam(long v) { return static_cast<short>(LOWORD(v)); }
inline short yFromLparam(long v) { return static_cast<short>(HIWORD(v)); }
// #67 性能页资源占用：进程工作集与 CPU 时间（100ns）。读失败返回 -1，界面显示「—」。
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

// 热区判定统一从这里取「鼠标在窗口内的位置」。默认就是真实光标；
// --smoke hover:x:y 会灌入一个合成坐标，让滞回/防闪烁能被复现地验证
// （外部挪鼠标的时序跟窗口位置都不稳，测出来不可信）。
QPoint MainWindow::probeLocalPoint() const
{
    return m_probeCursorActive ? m_probeCursor : mapFromGlobal(QCursor::pos());
}

QString MainWindow::menuProbeReport()
{
    QMenu *menu = buildHamburgerMenu();
    QStringList lines;
    std::function<void(QMenu *, int)> dump = [&](QMenu *m, int depth) {
        const QString name = m->title().isEmpty() ? QStringLiteral("root") : m->title();
        lines << QStringLiteral("%1%2: hint=%3 qt=%4")
                     .arg(QString(depth * 2, QLatin1Char(' ')), name)
                     .arg(m->sizeHint().width())
                     .arg(m->QMenu::sizeHint().width());
        for (QAction *a : m->actions()) {
            if (QMenu *sub = a->menu())
                dump(sub, depth + 1);
        }
    };
    dump(menu, 0);
    menu->deleteLater();
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

void MainWindow::startPyramidProbe(const QString &path, const QSize &previewSize,
                                   bool preempt, bool deferFull, quint64 token)
{
    m_pyramidProbePath = path;
    // 探测期间保持上一张画面；只更新等待提示，不阻塞 GUI。
    m_loadFailed = false;
    hideLoadStatus();
    if (m_currentImage.isNull() && m_emptyState) {
        m_emptyState->setStatus(tr("正在打开 %1 …").arg(QFileInfo(path).fileName()), false);
        m_emptyState->update();
    } else if (path != m_displayedPath) {
        startLoadWaitTimer();
    }

    auto *watcher = new QFutureWatcher<std::shared_ptr<PyramidEngine>>(this);
    connect(watcher, &QFutureWatcher<std::shared_ptr<PyramidEngine>>::finished, this,
            [this, watcher, token, path, previewSize, preempt, deferFull]() {
        const std::shared_ptr<PyramidEngine> engine = watcher->result();
        watcher->deleteLater();
        if (token != m_pyramidProbeToken || path != m_currentPath) {
            return;   // 已切到别的图
        }
        m_pyramidProbePath.clear();
        if (engine && engine->info().hasIcc && engine->isEligibleIgnoringIcc()) {
            // S3a ICC 口径 A：瓦片缓存不烘焙色彩管理，带 ICC 的 TIFF 不接管，
            // 明确提示后回退原有安全路径（超大图会按原 TooLarge 拒绝）。
            m_iccFallbackPath = path;
            m_toast->showMessage(
                tr("该 TIFF 带 ICC 色彩配置，瓦片模式暂不接管，已按原安全路径解码（保留 ICC 处理）"),
                Chrome::Toast::Tone::Warning);
        }
        if (engine && engine->isEligible()) {
            startPyramidLoad(path, engine);
            return;
        }
        // M3 唯一分流点：PyramidEngine 明确不接管（非 tiled / 未达阈值）时，
        // 无金字塔条带 TIFF 走流式瓦片建层；其余一切（含多页/16bit/CMYK/SEPARATE/
        // OJPEG/预乘 alpha/关闭 ICC 的带 ICC 图）原样回落整图。
        // 该 else if 与上面的 PyramidEngine 分支互斥，绝不存在第二个入口。
        if (engine && Config::instance().tileStore()
            && !PathNormalize::isUncPath(path)
            && !ArchiveStore::isEntryPath(path)) {
            const PyramidInfo &pInfo = engine->info();
            const QSize pSize = pInfo.size();
            const bool useIcc = Config::instance().imageIcc();
            // 条带 TIFF 走瓦片管线：巨图按 exceedsTilePipeline 放行（从不整图驻留）。
            if (!DecodeLimits::exceedsTilePipeline(pSize)
                && RegionProvider::wantsOverview(pSize, previewSize)
                && PyramidMath::stripTileEligible(pInfo, useIcc)) {
                TileRowPump::SourceInfo sinfo;
                sinfo.valid = true;
                sinfo.eligible = true;
                sinfo.format = TileRowPump::Format::Tiff;
                sinfo.width = pInfo.width;
                sinfo.height = pInfo.height;
                sinfo.requiredChannels = pInfo.samplesPerPixel == 4 ? 4 : 3;
                sinfo.orientation = int(pInfo.orientation);
                openTiledStore(path, previewSize, preempt, deferFull, sinfo, useIcc,
                               token);
                return;
            }
        }
        // 非分块 / 未达阈值 / 探测失败：回原有普通解码路径。
        m_cache->requestFull(path, previewSize, preempt, deferFull);
        if (m_preloadTimer) {
            m_preloadTimer->start();
        }
    });
    // S2.5：金字塔建层（tiled TIFF 探测 + 层级构建）走 DecodeService 共享工作池的
    // Heavy 车道（与 RAW/EXR/大图全量解码同档，受 qBound(1, cores/2, 4) 约束）。
    watcher->setFuture(DecodeService::instance().submit(DecodeService::Lane::Heavy,
        [path]() -> std::shared_ptr<PyramidEngine> {
        auto engine = PyramidEngine::create(path);
        if (engine) {
            // 引擎在 worker 里创建；移到 GUI 线程，tileReady 才能排队到主线程。
            engine->moveToThread(QCoreApplication::instance()->thread());
        }
        return engine;
    }));
}

// 360° 全景识别（派单 2026-11-20「识别结果与入口」）：只扫 JPEG 头部 XMP，
// 走线程池，绝不阻塞上屏。m_panoGen 是代次令牌：换图即自增，旧结果回来直接丢弃，
// 所以「连续切到普通图时旧图的入口不会留在新图上」不靠时序、靠代次保证。
void MainWindow::updatePanoProbe(const QString &path)
{
    const quint64 gen = ++m_panoGen;
    m_panoPath = path;
    m_pano = Pano::Info();
    if (m_panoChip) {
        m_panoChip->setActive(false);
    }
    // 双页拼图是一张合成图，压缩包条目没有独立路径，都不参与全景判定。
    if (path.isEmpty() || isSpreadMode() || ArchiveStore::isEntryPath(path)) {
        return;
    }
    const QString suffix = QFileInfo(path).suffix().toLower();
    const bool jpegLike = suffix == QLatin1String("jpg")
                          || suffix == QLatin1String("jpeg")
                          || suffix == QLatin1String("jfif");
    const bool hdrLike = HdrExrDecode::isHdrSuffix(suffix)
                         || HdrExrDecode::isExrSuffix(suffix);
    if (!jpegLike && !hdrLike) {
        return;   // 只认 JPEG 与 HDR/EXR：其它格式连头部扫描都不做
    }

    auto *watcher = new QFutureWatcher<Pano::Info>(this);
    connect(watcher, &QFutureWatcher<Pano::Info>::finished, this, [this, watcher, gen, path]() {
        const Pano::Info info = watcher->result();
        watcher->deleteLater();
        if (gen != m_panoGen || path != m_panoPath || path != m_displayedPath) {
            return;   // 已翻到别的图，旧结果作废
        }
        m_pano = info;
        if (m_panoChip) {
            m_panoChip->setActive(info.autoEntry && !m_pictureBorderless);
            if (m_panoChip->isVisible()) {
                applyChromeLayout();
            }
        }
    });
    // S2.5：全景探测（读头部判等距柱状/球面）收口到共享工作池的 Background 车道。
    watcher->setFuture(DecodeService::instance().submit(DecodeService::Lane::Background,
        [path]() { return Pano::probeFile(path); }));
}

// 实况探测（B1 / Issue #12）：与全景同一套范式 —— 切图即异步跑一次纯字节扫描，
// m_liveGen 是代次令牌，快速翻图时旧结果回来直接丢弃。探测本身不解码视频、不读
// 整张图，命中才显示「实况播放」入口；不命中（含伪 XMP、损坏 livp）安静退出。
void MainWindow::updateLiveProbe(const QString &path)
{
    const quint64 gen = ++m_liveGen;
    m_livePath = path;
    m_live = LivePhoto::Info();
    if (m_liveChip) {
        m_liveChip->setActive(false);
        m_liveChip->setPlaying(false);
    }
    // 双页拼图是合成图、压缩包条目没有独立路径：都不参与实况判定。
    if (path.isEmpty() || isSpreadMode() || ArchiveStore::isEntryPath(path)) {
        return;
    }
    // 只有可能承载实况的格式才探：JPEG（XMP / Samsung 标记 / 侧车主图）、
    // HEIC/HEIF/PNG（侧车主图）、.livp（Apple 容器）。其余格式连文件都不开。
    const QString suffix = QFileInfo(path).suffix().toLower();
    static const QSet<QString> kLiveSuffixes = {
        QStringLiteral("jpg"), QStringLiteral("jpeg"), QStringLiteral("jfif"),
        QStringLiteral("heic"), QStringLiteral("heif"), QStringLiteral("hif"),
        QStringLiteral("png"), QStringLiteral("livp"),
    };
    if (!kLiveSuffixes.contains(suffix)) {
        return;
    }

    auto *watcher = new QFutureWatcher<LivePhoto::Info>(this);
    connect(watcher, &QFutureWatcher<LivePhoto::Info>::finished, this,
            [this, watcher, gen, path]() {
        const LivePhoto::Info info = watcher->result();
        watcher->deleteLater();
        if (gen != m_liveGen || path != m_livePath || path != m_displayedPath) {
            return;   // 已翻到别的图，旧结果作废
        }
        m_live = info;
        if (m_liveChip) {
            m_liveChip->setActive(info.live && !m_pictureBorderless);
            if (!info.live) {
                m_liveChip->setPlaying(false);
            }
            if (m_liveChip->isVisible()) {
                applyChromeLayout();
            }
        }
        syncFileBadges();
    });
    watcher->setFuture(DecodeService::instance().submit(DecodeService::Lane::Background,
        [path]() { return LivePhoto::probeFile(path); }));
}

QString MainWindow::batch21RuntimeDump() const
{
    const QString dir = activeWatchedDirectory();
    const QStringList files = m_dir ? m_dir->files() : QStringList();
    QStringList names;
    for (const QString &f : files)
        names << QFileInfo(f).fileName();
    QString out;
    out += QStringLiteral("dir=%1 count=%2 files=%3\n")
               .arg(dir.isEmpty() ? QStringLiteral("(none)") : dir)
               .arg(files.size())
               .arg(names.isEmpty() ? QStringLiteral("(empty)") : names.join(QLatin1Char('|')));
    out += QStringLiteral("current=%1 img=%2 failed=%3 failure=\"%4\"\n")
               .arg(m_currentPath.isEmpty() ? QStringLiteral("(none)")
                                            : QFileInfo(m_currentPath).fileName())
               .arg(m_currentImage.isNull()
                        ? QStringLiteral("null")
                        : QStringLiteral("%1x%2").arg(m_currentImage.width())
                                                 .arg(m_currentImage.height()))
               .arg(m_loadFailed ? 1 : 0)
               .arg(m_lastFailureText);
    return out;
}

QString MainWindow::imageProcLiveStateDump() const
{
    // 批次04：只读真实对象——插值档、当前缩放、画布强锐化标记、大图对齐标记、
    // 缓存上限与实际占用、预读是否开、命中/未命中/预读启动次数。验收脚本据此判
    // 「切换后运行态真的变了」，而不只是 ini 变了。
    const QString cur = m_currentPath.isEmpty() ? QStringLiteral("(none)")
                                                : QFileInfo(m_currentPath).fileName();
    QString out = QStringLiteral(
                      "interp=%1 zoom=%2 sharp=%3 align=%4 cacheLimit=%5 cacheUsed=%6 "
                      "hits=%7 misses=%8 preloadStarts=%9 preloadOn=%10 cur=%11")
                      .arg(m_canvas ? m_canvas->interpolationMode() : -1)
                      .arg(m_canvas ? QString::number(m_canvas->zoom(), 'f', 4)
                                    : QStringLiteral("na"))
                      .arg(m_canvas && m_canvas->strongSharpen() ? 1 : 0)
                      .arg(m_canvas && m_canvas->alignTopWhenLarge() ? 1 : 0)
                      .arg(m_cache ? m_cache->fullCacheLimitMb() : -1)
                      .arg(m_cache ? m_cache->fullCacheBytes() : -1)
                      .arg(m_cache ? m_cache->cacheHits() : -1)
                      .arg(m_cache ? m_cache->cacheMisses() : -1)
                      .arg(m_cache ? m_cache->preloadStarts() : -1)
                      .arg(Config::instance().cacheNextImage() ? 1 : 0)
                      .arg(cur);
    if (m_canvas) {
        // 大图对齐的可观察量：视口纵向滚动位置（0=顶、居中=中段），以及图片显示
        // 高度是否超过视口（否则两态本来就无差异，说明原因用）。
        auto *vb = m_canvas->verticalScrollBar();
        out += QStringLiteral(" vscroll=%1/%2 larger=%3")
                   .arg(vb->value())
                   .arg(vb->maximum())
                   .arg(m_canvas->viewport() && m_canvas->zoom() > 0.0
                             && m_currentImage.height() * m_canvas->zoom()
                                    > m_canvas->viewport()->height()
                             ? 1
                             : 0);
    }
    // 批次05：解码覆盖位、翻页档、画布背景、GIF 铺底、菜单勾选态。
    out += QStringLiteral(" preview=%1 pagefx=%2 lastfx=%3 backdrop=%4 gif=%5 menu=%6")
               .arg(m_livePreviewMode >= 0 ? (m_livePreviewMode != 0 ? 1 : 0)
                                           : (Config::instance().previewMode() ? 1 : 0))
               .arg(m_livePageTurnFx >= 0 ? m_livePageTurnFx : Config::instance().pageTurnFx())
               .arg(m_lastPageTurnFxUsed)
               .arg(m_canvas ? (m_canvas->canvasBackdrop()
                                        == int(UiStyle::canvas::Backdrop::Solid)
                                    ? QStringLiteral("solid") : QStringLiteral("checker"))
                             : QStringLiteral("na"))
               .arg(m_liveGifTransparent >= 0 ? m_liveGifTransparent
                                              : Config::instance().gifTransparent())
               .arg(QStringLiteral("%1%2%3")
                        .arg(actInterpFast && actInterpFast->isChecked() ? 1 : 0)
                        .arg(actInterpSmooth && actInterpSmooth->isChecked() ? 1 : 0)
                        .arg(actInterpLanczos && actInterpLanczos->isChecked() ? 1 : 0));
    return out;
}

QString MainWindow::viewLiveStateDump() const
{
    // 「运行态」不读配置、只读真实对象：浮层在不在屏上、这张图的缩放记忆条目、
    // 系统工具提示是否可见。验收脚本据此判断「切换后行为真的变了」，而不是只看 ini。
    return QStringLiteral("overlayvis=%1 opacity=%2 saved=%3 tipvis=%4 cur=%5")
        .arg(m_nameOverlay && m_nameOverlay->isVisible() ? 1 : 0)
        .arg(m_nameOverlayFx ? QString::number(m_nameOverlayFx->opacity(), 'f', 2)
                             : QStringLiteral("na"))
        .arg(Config::instance().savedViewState(m_currentPath))
        .arg(QToolTip::isVisible() ? 1 : 0)
        .arg(m_currentPath.isEmpty() ? QStringLiteral("(none)")
                                     : QFileInfo(m_currentPath).fileName());
}
