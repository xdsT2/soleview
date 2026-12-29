#include "MainWindow.h"
#include "Chrome.h"
#include "ChromeLayoutMath.h"
#include "ControlBar.h"
#include "FrameNavigator.h"
#include "ImageCanvas.h"
#include "LivePhotoChip.h"
#include "LivePhotoExtension.h"
#include "LivePlayback.h"
#include "OverviewPanel.h"
#include "PanoChip.h"
#include "SettingsDialog.h"
#include "ThumbnailBrowser.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QSaveFile>

void MainWindow::initLivePlayback()
{
    m_livePlayback = new LivePlayback(this);
    connect(m_liveChip, &LivePhotoChip::clicked, this, [this] {
        if (m_liveChip->isGif())
            onPlayPause();
        else
            onOpenLive();
    });
    connect(m_livePlayback, &LivePlayback::frameReady, this, [this](const QImage &frame) {
        m_canvas->setLiveFrame(frame);
        if (m_liveBar->isHidden())
            layoutMediaControls();
    });
    connect(m_livePlayback, &LivePlayback::finished, this, [this](const QString &error) {
        m_canvas->setLiveFrame({});
        m_liveChip->setPlaying(false);
        layoutMediaControls();
        if (!error.isEmpty() && m_toast)
            m_toast->showMessage(error, Chrome::Toast::Tone::Warning);
    });
}

void MainWindow::onOpenLive()
{
    if (m_livePlayback->active()) {
        m_livePlayback->stop();
        return;
    }
    if (!m_live.valid() || m_livePath != m_displayedPath || m_livePath != m_currentPath
        || m_cropMode || isSpreadMode())
        return;
    const auto component = LivePhotoExt::Manager::instance().status();
    if (component.state != LivePhotoExt::State::Installed || !component.compatible) {
        onSettings();
        if (auto *dlg = qobject_cast<SettingsDialog *>(m_settingsDlg.data()))
            dlg->focusExtensionsPage();
        m_toast->showMessage(tr("请在「设置 → 扩展」安装匹配的实况照片组件"),
                             Chrome::Toast::Tone::Info);
        return;
    }

    if (!m_liveBar) {
        using Bar = Chrome::PlayBar;
        m_liveBar = new Bar(this, Bar::Kind::Live);
        m_liveBar->hide();
        connect(m_livePlayback, &LivePlayback::stateChanged, m_liveBar, &Bar::setState);
        connect(m_liveBar, &Bar::playToggleClicked, m_livePlayback, &LivePlayback::toggle);
        connect(m_liveBar, &Bar::prevClicked, this, [this] { m_livePlayback->step(-1); });
        connect(m_liveBar, &Bar::nextClicked, this, [this] { m_livePlayback->step(1); });
        connect(m_liveBar, &Bar::framePreviewRequested, m_livePlayback, &LivePlayback::seek);
        connect(m_liveBar, &Bar::frameRequested, m_livePlayback, &LivePlayback::seek);
        connect(m_liveBar, &Bar::saveFrameClicked, this, &MainWindow::savePlaybackFrame);
        connect(m_liveBar, &Bar::closeClicked, m_livePlayback, &LivePlayback::stop);
    }
    m_liveChip->setPlaying(true);
    m_livePlayback->start(component.path, m_livePath);
    layoutMediaControls();
}

void MainWindow::syncGifControls()
{
    // GIF 由已有帧导航器读图，不依赖实况扩展。只在第一次播放时创建控制条。
    if (m_gifSession && !m_gifBar) {
        using Bar = Chrome::PlayBar;
        m_gifBar = new Bar(this, Bar::Kind::Gif);
        m_gifBar->hide();
        connect(m_gifBar, &Bar::playToggleClicked, this, &MainWindow::onPlayPause);
        connect(m_gifBar, &Bar::prevClicked, this, &MainWindow::onPrevFrame);
        connect(m_gifBar, &Bar::nextClicked, this, &MainWindow::onNextFrame);
        connect(m_gifBar, &Bar::framePreviewRequested, this, &MainWindow::onSeekFrame);
        connect(m_gifBar, &Bar::frameRequested, this, &MainWindow::onSeekFrame);
        connect(m_gifBar, &Bar::saveFrameClicked, this, &MainWindow::savePlaybackFrame);
        connect(m_gifBar, &Bar::closeClicked, this, &MainWindow::finishGifPlayback);
    }
    if (m_gifSession)
        m_gifBar->setState(m_frames->frameIndex(), m_frames->frameCount(), m_animPlaying);
    // 即使设置中隐藏了播放栏，播放开始时也要收起入口，不能让按钮盖在动图上。
    if (!m_animPlaying || m_liveChip->isVisible() || !m_gifBar
        || m_gifBar->isVisible() != playBarEligible())
        layoutMediaControls();
}

void MainWindow::finishGifPlayback()
{
    if (!m_gifSession)
        return;
    m_gifSession = false;
    stopAnimation();
    if (m_frames->isGif() && m_currentPath == m_displayedPath) {
        const QImage first = m_frames->frameAt(0);
        if (!first.isNull())
            showAnimFrame(first);
        updateInfoOverlay();
    }
    layoutMediaControls();
}

void MainWindow::savePlaybackFrame()
{
    const bool gif = m_gifSession && m_frames->isGif();
    if (gif)
        stopAnimation();
    else if (m_livePlayback->playing())
        m_livePlayback->toggle();
    const int index = gif ? m_frames->frameIndex() : m_livePlayback->index();
    const auto frame = gif ? m_frames->frameAt(index) : m_livePlayback->frame();
    if (frame.isNull())
        return;
    const QFileInfo source(gif ? m_displayedPath : m_livePath);
    const auto name = QStringLiteral("%1/%2-%3.png").arg(source.absolutePath(), source.completeBaseName())
                         .arg(index + 1);
    const auto path = QFileDialog::getSaveFileName(this, tr("保存当前帧"), name, tr("PNG 图片 (*.png)"));
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    if (QFileInfo(path) == source || !file.open(QIODevice::WriteOnly)
        || !frame.save(&file, "PNG") || !file.commit())
        m_toast->showMessage(tr("无法保存当前帧，请换一个文件名或位置"), Chrome::Toast::Tone::Warning);
    else
        m_toast->showMessage(tr("当前帧已保存"), Chrome::Toast::Tone::Success);
}

void MainWindow::layoutMediaControls()
{
    if (!m_livePlayback || !m_control)
        return;
    const bool show = !m_pictureBorderless && !(m_overview && m_overview->isVisible());
    const bool playingLive = m_livePlayback->active() && !m_livePlayback->frame().isNull();
    const bool current = show && !playingLive && !m_currentPath.isEmpty()
                         && m_currentPath == m_displayedPath && m_previewOnlyPath.isEmpty();
    const bool gif = current && m_frames->isGif() && !isSpreadMode() && !m_cropMode;
    const bool gifControls = gif && m_gifSession && playBarEligible();
    const bool pano = current && m_pano.autoEntry && m_panoPath == m_currentPath;
    const bool chip = gif ? !m_gifSession || (!gifControls && !m_animPlaying)
                          : current && m_live.valid() && m_livePath == m_currentPath;
    m_panoChip->setActive(pano);
    m_liveChip->setGif(gif);
    m_liveChip->setActive(chip);
    if (m_liveBar)
        m_liveBar->setVisible(playingLive);
    if (m_gifBar)
        m_gifBar->setVisible(gifControls);
    Chrome::PlayBar *bar = playingLive ? m_liveBar : gifControls ? m_gifBar : nullptr;
    if (!chip && !pano && !bar)
        return;
    const int bottom = ChromeLayoutMath::mediaBottom(
        m_control->y(), m_browser && m_browser->isExpanded() ? m_browser->height() : 0,
        m_playBar && m_playBar->isVisible() ? m_playBar->height() : 0);
    if (bar) {
        const int w = qMin(bar->preferredWidth(), qMax(1, width() - 12));
        const int h = bar->height();
        const auto photo = m_canvas->imageViewportRect().translated(
            m_canvas->viewport()->mapTo(this, QPoint()));
        const int anchor = photo.height() >= 3 * h && photo.width() >= w
                           && photo.bottom() > h + 48 ? qMin(bottom, photo.bottom() + 1) : bottom;
        bar->setGeometry((width() - w) / 2, qMax(0, anchor - h), w, h);
        bar->raise();
        return;
    }
    const int groupWidth = (chip ? m_liveChip->width() : 0) + (pano ? m_panoChip->width() : 0)
                           + (chip && pano ? 8 : 0);
    int x = (width() - groupWidth) / 2;
    if (chip) {
        m_liveChip->move(x, qMax(0, bottom - m_liveChip->height()));
        m_liveChip->raise();
        x += m_liveChip->width() + 8;
    }
    if (pano) {
        m_panoChip->move(x, qMax(0, bottom - m_panoChip->height()));
        m_panoChip->raise();
    }
}
