#include "MainWindow.h"

#include "ArchiveStore.h"
#include "Chrome.h"
#include "Config.h"
#include "DecodeService.h"
#include "HdrPanel.h"
#include "ImageCache.h"
#include "ImageCanvas.h"
#include "MetadataPanel.h"
#include "PerfProbe.h"
#include "UltraHdrLoader.h"

#include <QApplication>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QScreen>
#include <QSlider>
#include <QTimer>
#include <QWindow>
#include <cmath>

bool MainWindow::currentIsHdrImage() const
{
    return !m_currentPath.isEmpty() && m_currentPath == m_displayedPath
        && m_hdrFrame.kind != HdrFrame::Kind::None;
}

bool MainWindow::canUseHdrSourcePixels() const
{
    // 原生层和拖动采样均来自原图，不能覆盖用户已做的几何变换或图片效果。
    return m_netRotation == 0 && !m_flipH && !m_flipV && !m_negative && m_effect == 0
        && qFuzzyCompare(m_gamma, 1.0);
}

void MainWindow::replaceHdrFrame(const QImage &frame)
{
    // 同图换曝光、切屏或改识别方式。复用几何与调色，避免触发写回或重开实况/动图。
    m_sourceImage = frame;
    m_originalImage = sourceWithGeometry();
    m_currentImage = adjustedImage();
    PerfProbe::markImageShown();
    PerfProbe::mark(PerfProbe::currentSeq(), "show-full", "");
    m_canvas->replacePixmapInPlace(QPixmap::fromImage(m_currentImage));
    PerfProbe::mark(PerfProbe::currentSeq(), "show-done", "");
    m_metadata->showImage(m_displayedPath, frame, ArchiveStore::entryBytes(m_displayedPath),
                          ArchiveStore::entryModified(m_displayedPath), currentImageLogicalSize());
    m_loadFailed = false;
    hideLoadStatus();
    syncHdrPanelState();
    applyChromeLayout();
    scheduleHdrPresent();
    perfFinishLoad();
}

void MainWindow::syncHdrPanelState()
{
    if (!m_hdrPanel || !m_hdrPanel->isVisible())
        return;
    const auto &cfg = Config::instance();
    m_hdrPanel->setAutoMetadata(cfg.hdrAutoMetadata());
    m_hdrPanel->setState(cfg.hdrMode(), m_hdrEv,
        currentIsHdrImage() ? m_hdrFrame.kind : HdrFrame::Kind::None,
        m_hdrScreen.active, m_hdrOutput.active(), !m_hdrRefreshPath.isEmpty()
            || (!currentIsHdrImage() && m_cache->isFullPending(m_currentPath)));
}

void MainWindow::placeHdrPanel()
{
    if (!m_hdrPanel || !m_topBar)
        return;
    const QRect button = m_topBar->hdrButtonRect();
    const int gap = 8;
    int left = button.isValid() ? button.center().x() - m_hdrPanel->width() / 2 : gap;
    if (m_metadata && m_metadata->isVisible()) {
        const int beside = m_metadata->geometry().right() + gap;
        if (beside + m_hdrPanel->width() <= width())
            left = qMax(left, beside);
    }
    const QPoint origin = m_topBar->mapToGlobal(QPoint());
    m_hdrPanel->setTriggerRect(button.translated(origin));
    const QRect bounds = screen() ? screen()->availableGeometry() : frameGeometry();
    const int maxX = qMax(bounds.left(), bounds.right() - m_hdrPanel->width() + 1);
    const int maxY = qMax(bounds.top(), bounds.bottom() - m_hdrPanel->height() + 1);
    m_hdrPanel->move(qBound(bounds.left(), origin.x() + qMax(0, left), maxX),
                     qBound(bounds.top(), origin.y() + m_topBar->height(), maxY));
}

void MainWindow::toggleHdrPanel()
{
    if (!m_hdrPanel)
        return;
    if (m_hdrPanel->isVisible()) {
        m_hdrPanel->hide();
        return;
    }
    refreshHdrScreen();
    m_topHideTimer->stop();
    setTopChromeVisible(true, false);
    m_topPhase = ChromePhase::Visible;
    placeHdrPanel();
    m_hdrPanel->show();
    syncHdrPanelState();
    m_topBar->setHdrActive(true);
    m_hdrPanel->setFocus();
}

void MainWindow::prepareHdrScreen(const QString &path, bool gainMapCandidate)
{
    const auto &cfg = Config::instance();
    HdrPolicy policy{cfg.hdrMode(), cfg.hdrAutoMetadata(), false};
    if (policy.mode == 2 || QGuiApplication::platformName() != QLatin1String("windows"))
        return;
    const QString ext = QFileInfo(path).suffix().toLower();
    if (!(gainMapCandidate && policy.gainMaps()) && ext != QLatin1String("hdr")
        && ext != QLatin1String("pic") && ext != QLatin1String("exr"))
        return;
    // 首次打开 HDR 文件时在 requestFull 前确定是否保留 FP16，避免重复整图解码。
    m_hdrScreen = HdrScreen::forWindow(quintptr(internalWinId()));
    policy.screenHdr = m_hdrScreen.active;
    m_cache->setHdrPolicy(policy);
}

void MainWindow::refreshHdrScreen()
{
    if (!m_cache || QGuiApplication::platformName() != QLatin1String("windows"))
        return;
    const HdrScreen next = HdrScreen::forWindow(quintptr(internalWinId()));
    const bool changed = m_hdrScreen.active != next.active;
    if (m_hdrScreen.monitor != next.monitor || changed)
        m_hdrOutput.reset();
    m_hdrScreen = next;
    m_hdrPresentFailed = false;
    if (changed)
        updateHdrPolicy();
    scheduleHdrPresent();
    syncHdrPanelState();
}

void MainWindow::applyHdrMode(int mode)
{
    Config::instance().setHdrMode(mode);
    updateHdrPolicy();
}

void MainWindow::updateHdrPolicy()
{
    const auto &cfg = Config::instance();
    const HdrPolicy policy{cfg.hdrMode(), cfg.hdrAutoMetadata(), m_hdrScreen.active};
    const bool pending = m_cache->isFullPending(m_currentPath);
    m_hdrPresentFailed = false;
    if (!policy.native() || (!policy.gainMaps() && m_hdrFrame.kind == HdrFrame::Kind::UltraJpeg)) {
        m_hdrOutput.reset();
        m_hdrFrame.linear = {};
    }
    if (!policy.gainMaps()) {
        m_canvas->setExposurePreview({});
        m_hdrFrame.sample = {};
    }
    if (m_cache->setHdrPolicy(policy)) {
        const QString ext = QFileInfo(m_currentPath).suffix().toLower();
        if (currentIsHdrImage() || UltraHdrLoader::isCandidatePath(m_currentPath)
            || ext == QLatin1String("hdr") || ext == QLatin1String("pic")
            || ext == QLatin1String("exr") || pending)
            reloadHdrImage();
    }
    syncHdrPanelState();
}

void MainWindow::applyHdrExposure(double ev)
{
    if (currentIsHdrImage() && Config::instance().hdrMode() != 2) {
        m_hdrEv = qBound(-3.0f, float(ev), 3.0f);
        previewHdrExposure();
        m_hdrExposureTimer->stop();
        if (!m_hdrPanel->exposureSlider()->isSliderDown())
            m_hdrExposureTimer->start();
    }
    syncHdrPanelState();
}

void MainWindow::previewHdrExposure()
{
    if (!currentIsHdrImage() || Config::instance().hdrMode() == 2)
        return;
    if (!m_hdrFrame.linear.isNull()) {
        // 原生预览只改着色器常数，不重传纹理。
        scheduleHdrPresent();
        return;
    }
    if (m_hdrEv == m_hdrFrame.appliedEv) {
        m_canvas->setExposurePreview({});
        return;
    }
    if (m_hdrPreviewBusy || m_hdrFrame.sample.pixels.isNull() || !canUseHdrSourcePixels())
        return;
    // 同时只计算一帧。拖动中如有新值，完成时直接追到最新档，跳过中间过期档。
    const auto sample = m_hdrFrame.sample;
    const float ev = m_hdrEv;
    auto *watch = new QFutureWatcher<QImage>(this);
    m_hdrPreviewBusy = true;
    connect(watch, &QFutureWatcher<QImage>::finished, this, [this, watch, ev, key = sample.pixels.cacheKey()] {
        m_hdrPreviewBusy = false;
        watch->deleteLater();
        if (key != m_hdrFrame.sample.pixels.cacheKey() || ev != m_hdrEv) {
            previewHdrExposure();
            return;
        }
        if (currentIsHdrImage() && !watch->isCanceled() && canUseHdrSourcePixels())
            m_canvas->setExposurePreview(watch->result());
    });
    watch->setFuture(DecodeService::instance().submit(DecodeService::Lane::InteractiveFast,
        [sample, ev] { return UltraHdrLoader::previewExposure(sample, ev); }));
}

void MainWindow::clearHdrFrame()
{
    m_hdrRefreshPath.clear();
    m_hdrExposureTimer->stop();
    if (m_hdrEv != m_cache->hdrExposureEv())
        m_cache->setHdrExposureEv(m_hdrEv);
    m_hdrOutput.reset();
    m_canvas->setExposurePreview({});
    m_hdrFrame = {};
    syncHdrPanelState();
}

void MainWindow::reloadHdrImage()
{
    if (!m_cache || m_currentPath.isEmpty() || pyramidActive())
        return;
    if (m_displayedPath == m_currentPath && !m_currentImage.isNull())
        m_hdrRefreshPath = m_currentPath;
    m_cache->requestFull(m_currentPath, QSize(), true);
    m_preloadTimer->start();
    syncHdrPanelState();
}

// 只在有 FP16 主帧时跟随 Qt 的更新请求。没有每帧轮询，布局不变时不重复上传。
void MainWindow::scheduleHdrPresent()
{
    if (m_hdrPresentQueued || m_hdrFrame.linear.isNull() || m_hdrPresentFailed)
        return;
    if (m_hdrResumeQueued && m_hdrOutput.occluded() && isVisible() && !isMinimized())
        return;
    m_hdrPresentQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_hdrPresentQueued = false;
        presentHdr();
    });
}

void MainWindow::presentHdr()
{
    const bool active = m_hdrOutput.active();
    QRegion visible;
    QRectF image;
    if (m_hdrScreen.active && currentIsHdrImage() && !m_hdrFrame.linear.isNull()
        && m_hdrFrame.linear.size() == m_currentImage.size() && canUseHdrSourcePixels()
        && isVisible() && !isMinimized() && !isSpreadMode() && m_canvas && !pyramidActive())
        image = m_canvas->hdrImageRect(&visible);
    if (!visible.isEmpty()) {
        // 这些控件与画布共用同一个 HWND，必须把它们从合成层扣除。原生弹窗独立合成。
        const auto widgets = findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly);
        for (const auto *widget : widgets) {
            if (widget == m_canvas || widget->isWindow() || !widget->isVisible())
                continue;
            if (widget == m_statusOverlay)
                visible -= m_statusOverlay->textRegion().translated(widget->pos());
            else
                visible -= widget->geometry();
        }
    }
    if (visible.isEmpty()) {
        m_hdrOutput.reset();
    } else {
        const qreal scale = devicePixelRatioF();
        const QTransform pixels = QTransform::fromScale(scale, scale);
        const HdrOutput::Layout layout{size() * scale, pixels.mapRect(image), pixels.map(visible),
            m_canvas->interpolationMode() == ImageCanvas::InterpBilinear,
            std::exp2(m_hdrEv - m_hdrFrame.appliedEv)};
        if (!m_hdrOutput.present(quintptr(internalWinId()), m_hdrScreen, m_hdrFrame.linear, layout)) {
            m_hdrPresentFailed = !m_hdrOutput.occluded();
            if (!m_hdrPresentFailed && !m_hdrResumeQueued) {
                m_hdrResumeQueued = true;
                QTimer::singleShot(750, this, [this] {
                    m_hdrResumeQueued = false;
                    if (m_hdrOutput.occluded())
                        scheduleHdrPresent();
                });
            }
        }
    }
    if (active != m_hdrOutput.active())
        syncHdrPanelState();
}
