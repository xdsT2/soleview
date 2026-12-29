#include "MainWindow.h"
#include "Chrome.h"
#include "ControlBar.h"
#include "FrameNavigator.h"
#include "ImageCanvas.h"
#include "LivePhotoChip.h"
#include "LivePhotoExtension.h"
#include "LivePlayback.h"
#include "PanoChip.h"
#include "ThumbnailBrowser.h"

#include <QApplication>
#include <QFile>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTextStream>
#include <QThread>
#include <QTimer>

namespace {

template <typename Ready>
bool waitForPlayback(Ready ready, int timeout = 5000)
{
    QElapsedTimer t;
    t.start();
    while (!ready() && t.elapsed() < timeout) {
        QApplication::processEvents(QEventLoop::AllEvents, 15);
        QThread::msleep(5);
    }
    return ready();
}

void clickPlayback(QWidget *widget, const QPoint &p)
{
    const auto g = widget->mapToGlobal(p);
    QMouseEvent down(QEvent::MouseButtonPress, p, g, Qt::LeftButton, Qt::LeftButton, {});
    QMouseEvent up(QEvent::MouseButtonRelease, p, g, Qt::LeftButton, Qt::NoButton, {});
    QApplication::sendEvent(widget, &down);
    QApplication::sendEvent(widget, &up);
}

} // namespace

// 使用隔离的实况组件和临时素材，核对真实控件点击、缩放几何、自动收回与换图。
void MainWindow::smokeInlineLive(bool uninterrupted)
{
    QFile file(QStringLiteral("Temp/live-assert.txt"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream out(&file);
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
    clickPlayback(m_liveChip, m_liveChip->rect().center());
    if (!waitForPlayback([&] { return frames >= 2 || !m_livePlayback->active(); }) || frames < 2
        || !m_liveBar->isVisible() || m_liveChip->isVisible()
        || m_liveBar->geometry().intersects(m_control->geometry()))
        return;
    if (uninterrupted) {
        const QSize video = m_livePlayback->frame().size();
        out << "photo=" << initial.width() << "x" << initial.height()
            << " frame=" << video.width() << "x" << video.height()
            << " ready_ms=" << elapsed.elapsed() << Qt::endl;
        if (waitForPlayback([&] { return !m_livePlayback->active(); }, 15000) && failure.isEmpty()
            && m_liveChip->isVisible() && !m_liveBar->isVisible()
            && m_canvas->imageViewportRect() == initial && frames > 2)
            out << "auto-return frames=" << frames << " total_ms=" << elapsed.elapsed() << " PASS" << Qt::endl;
        return;
    }
    clickPlayback(m_liveBar, m_liveBar->playButtonRect().center());
    if (m_livePlayback->playing())
        return;
    const int before = frames;
    clickPlayback(m_liveBar, m_liveBar->sliderRect().center());
    if (!waitForPlayback([&] { return frames > before; }) || m_livePlayback->playing())
        return;
    out << "paused at " << m_livePlayback->index() << "/" << m_livePlayback->count() << Qt::endl;
    grab().save(QStringLiteral("Temp/live-paused.png"));
    const int middle = m_livePlayback->index();
    auto seekPaused = [&](int target) {
        m_livePlayback->seek(target);
        return waitForPlayback([&] { return m_livePlayback->index() == target; })
               && m_livePlayback->active() && !m_livePlayback->playing();
    };
    if (!seekPaused(m_livePlayback->count() - 1) || !seekPaused(0))
        return;
    m_livePlayback->step(1);
    m_livePlayback->step(1);
    if (!waitForPlayback([&] { return m_livePlayback->index() == 2; }) || !seekPaused(middle))
        return;
    clickPlayback(m_liveBar, m_liveBar->playButtonRect().center());
    if (!waitForPlayback([&] { return !m_livePlayback->active(); }) || !failure.isEmpty()
        || !m_liveChip->isVisible() || m_liveBar->isVisible()
        || m_canvas->imageViewportRect() != initial || frames <= before + 1)
        return;
    out << "auto-return frames=" << frames << Qt::endl;
    clickPlayback(m_liveChip, m_liveChip->rect().center());
    if (!waitForPlayback([&] { return m_liveBar->isVisible(); }))
        return;
    QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(this, &esc);
    if (m_livePlayback->active() || !m_liveChip->isVisible() || m_liveBar->isVisible())
        return;
    clickPlayback(m_liveChip, m_liveChip->rect().center());
    if (!waitForPlayback([&] { return m_liveBar->isVisible(); }) || m_dir->count() < 2)
        return;
    jumpFromSlider((m_dir->index() + 1) % m_dir->count());
    if (waitForPlayback([&] { return m_currentPath == m_displayedPath; })
        && !m_livePlayback->active() && !m_liveChip->isVisible() && !m_liveBar->isVisible())
        out << "PASS" << Qt::endl;
}

// 六帧无限循环 GIF，首尾延迟分别是 200 和 300 毫秒，完整一轮 900 毫秒。
void MainWindow::smokeInlineGif()
{
    QFile file(QStringLiteral("Temp/gif-assert.txt"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream out(&file);
    auto idle = [&] {
        return m_frames->isGif() && !m_animPlaying && !m_gifSession && !m_animTimer->isActive()
               && m_frames->frameIndex() == 0 && m_liveChip->isGif() && m_liveChip->isVisible()
               && (!m_gifBar || m_gifBar->isHidden()) && m_playBar->isHidden()
               && !m_livePlayback->active();
    };
    if (!waitForPlayback(idle, 1800))
        return;
    out << "idle count=" << m_frames->frameCount() << " first=" << m_frames->lastDelay() << Qt::endl;
    if (m_frames->frameCount() != 6 || m_frames->lastDelay() != 200)
        return;
    onZoomIn();
    if (!waitForPlayback([&] { return !m_canvas->isZoomAnimating(); }, 1000))
        return;
    const QRect initial = m_canvas->imageViewportRect();
    const QImage first = m_frames->frameAt(0);
    auto play = [&] {
        clickPlayback(m_liveChip, m_liveChip->rect().center());
        return m_gifSession && m_animPlaying && m_liveChip->isHidden() && m_gifBar
               && m_gifBar->isVisible() && m_playBar->isHidden() && !m_livePlayback->active()
               && !m_gifBar->geometry().intersects(m_control->geometry());
    };
    QElapsedTimer elapsed;
    elapsed.start();
    if (!play() || !waitForPlayback(idle, 2800))
        return;
    out << "cycle=" << elapsed.elapsed() << " steps=" << m_animTraceMs.size()
        << " geometry=" << (m_canvas->imageViewportRect() == initial)
        << " first=" << (m_frames->frameAt(0) == first) << " delays=";
    for (int delay : m_animTraceDelay)
        out << delay << ' ';
    out << Qt::endl;
    if (elapsed.elapsed() < 815 || m_animTraceDelay != QVector<int>{100, 100, 100, 100, 300}
        || m_canvas->imageViewportRect() != initial || m_frames->frameAt(0) != first)
        return;
    if (!play())
        return;
    clickPlayback(m_gifBar, m_gifBar->playButtonRect().center());
    clickPlayback(m_gifBar, m_gifBar->sliderRect().center());
    const int middle = m_frames->frameIndex();
    const QImage frame = m_frames->frameAt(middle);
    out << "pause playing=" << m_animPlaying << " middle=" << middle << Qt::endl;
    if (m_animPlaying || !m_gifSession || middle <= 0 || middle >= 5 || frame == first)
        return;
    onNextFrame();
    if (m_frames->frameIndex() != middle + 1)
        return;
    onPrevFrame();
    if (m_frames->frameIndex() != middle || m_frames->frameAt(middle) != frame)
        return;
    out << "seek=" << middle << " forward/back" << Qt::endl;
    onLastFrame();
    onNextFrame();
    if (m_animPlaying || m_frames->frameIndex() != 5)
        return;
    clickPlayback(m_gifBar, m_gifBar->playButtonRect().center());
    if (!waitForPlayback(idle, 1000) || !play())
        return;
    QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(this, &esc);
    if (!idle())
        return;
    // 关闭动画控制栏时仍能点播，播放中按钮和控制栏应同时隐藏。
    m_liveAnimControlOverrideSet = true;
    m_liveAnimControlOverride = false;
    clickPlayback(m_liveChip, m_liveChip->rect().center());
    if (!m_animPlaying || m_liveChip->isVisible() || m_gifBar->isVisible())
        return;
    finishGifPlayback();
    m_liveAnimControlOverrideSet = false;
    out << "hidden controls" << Qt::endl;
    if (!idle() || !play() || m_dir->count() != 2)
        return;
    jumpFromSlider(1 - m_dir->index());
    if (waitForPlayback([&] { return m_currentPath == m_displayedPath; })
        && !m_gifSession && !m_animPlaying && !m_liveChip->isVisible() && !m_gifBar->isVisible())
        out << "PASS" << Qt::endl;
}
