#include "LivePlayback.h"
#include "live/LiveStream.h"

#include <QUuid>

LivePlayback::LivePlayback(QObject *parent) : QObject(parent)
{
    m_tick.setTimerType(Qt::PreciseTimer);
    m_tick.setSingleShot(true);
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(20000);
    connect(&m_tick, &QTimer::timeout, this, [this] { request(); });
    connect(&m_timeout, &QTimer::timeout, this, [this] { end(tr("实况解码超时")); });
}

LivePlayback::~LivePlayback()
{
    if (m_worker) {
        m_worker->disconnect(this);
        m_worker->closeWriteChannel();
        m_worker->waitForFinished(1000);
    }
}

void LivePlayback::start(const QString &program, const QString &path)
{
    if (active())
        return;
    m_index = m_count = 0;
    m_requested = m_pending = -1;
    m_playing = true;
    m_clock.invalidate();
    m_memory.setKey(QUuid::createUuid().toString(QUuid::Id128));
    auto *worker = m_worker = new QProcess(this);
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QLatin1String(LiveStream::keyEnv), m_memory.key());
    worker->setProcessEnvironment(env);
    connect(worker, &QProcess::readyReadStandardOutput, this, &LivePlayback::receive);
    connect(worker, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        end(tr("无法启动实况解码，请检查实况组件"));
    });
    connect(worker, &QProcess::finished, this, [this, worker] {
        if (worker == m_worker) {
            receive();
            if (worker == m_worker)
                end(tr("实况解码已中断，请检查实况组件"));
        }
    });
    m_timeout.start();
    worker->start(program, {QStringLiteral("--probe-only"), QStringLiteral("--image"), path});
}

void LivePlayback::end(const QString &error)
{
    if (!active())
        return;
    m_timeout.stop();
    m_tick.stop();
    auto *worker = m_worker;
    m_worker = nullptr;
    worker->disconnect(this);
    if (worker->state() == QProcess::NotRunning) {
        worker->deleteLater();
    } else {
        // 正常关管道，让组件自行清除临时片段，翻页时不在界面线程 wait。
        connect(worker, &QProcess::finished, worker, &QObject::deleteLater);
        worker->closeWriteChannel();
        QTimer::singleShot(20000, worker, &QProcess::kill);
    }
    if (m_memory.isAttached())
        m_memory.detach();
    m_frame = {};
    emit finished(error);
}

void LivePlayback::stop()
{
    end({});
}

void LivePlayback::toggle()
{
    if (!active())
        return;
    m_playing = !m_playing;
    m_tick.stop();
    if (m_playing) {
        m_clock.invalidate();
        if (!m_timeout.isActive())
            schedule();
    }
    emit stateChanged(m_index, m_count, m_playing);
}

void LivePlayback::seek(int frame)
{
    if (!active() || m_count < 1)
        return;
    m_playing = false;
    m_tick.stop();
    frame = qBound(0, frame, m_count - 1);
    emit stateChanged(frame, m_count, false);
    if (m_timeout.isActive())
        m_pending = frame;  // 高频拖动只保留最后一个落点
    else if (frame != m_index)
        request(frame);
}

void LivePlayback::step(int delta)
{
    const int target = m_pending >= 0 ? m_pending : m_requested;
    seek((target >= 0 ? target : m_index) + delta);
}

void LivePlayback::request(int frame)
{
    if (!active())
        return;
    m_timeout.start();
    m_requested = frame;
    const QByteArray command = frame < 0 ? QByteArrayLiteral("next") : QByteArray::number(frame);
    m_worker->write(command + '\n');
}

void LivePlayback::schedule()
{
    if (!m_clock.isValid()) {
        m_clock.start();
        m_deadline = 0;
    }
    m_deadline += qRound64(1000000.0 / m_fps);
    const auto elapsed = m_clock.nsecsElapsed() / 1000;
    m_deadline = qMax(m_deadline, elapsed);
    m_tick.start(int((m_deadline - elapsed + 500) / 1000));
}

void LivePlayback::receive()
{
    if (!active() || !m_worker->canReadLine())
        return;
    m_timeout.stop();
    const auto line = m_worker->readLine(4096).trimmed();
    if (line == "END")
        return stop();
    if (line.startsWith("ERROR "))
        return end(QString::fromUtf8(line.mid(6)));
    const auto fields = line.split(' ');
    if (fields.size() != 6 || fields.first() != "FRAME")
        return end(tr("请在「设置 → 扩展」更新实况组件"));

    const int w = fields[1].toInt(), h = fields[2].toInt();
    const qint64 pixels = qint64(w) * h;
    bool validIndex = false, validCount = false;
    const int index = fields[3].toInt(&validIndex), count = fields[4].toInt(&validCount);
    m_fps = fields[5].toDouble();
    if (w <= 0 || h <= 0 || pixels > LiveStream::maxPixels || !(m_fps > 0 && m_fps <= 1000)
        || !validIndex || !validCount || index < 0 || index > 86400000 || count < 0 || count > 86400000
        || (!m_memory.isAttached() && !m_memory.attach(QSharedMemory::ReadOnly))
        || m_memory.size() < pixels * 4)
        return end(tr("无法读取实况画面"));
    m_requested = -1;
    m_count = count > 0 ? qMax(index + 1, count) : 0;
    m_index = index;
    m_pending = qMin(m_pending, m_count - 1);
    if (m_pending >= 0 && m_pending != m_index) {
        const int frame = m_pending;
        m_pending = -1;
        return request(frame);
    }
    m_pending = -1;
    // 组件收到下一条命令才会覆写共享区。先取独立快照，确保暂停和另存时不会撕裂。
    m_frame = QImage(static_cast<const uchar *>(m_memory.constData()), w, h, w * 4,
                     QImage::Format_RGB32).copy();
    if (m_frame.isNull())
        return end(tr("无法读取实况画面"));
    emit frameReady(m_frame);
    emit stateChanged(m_index, m_count, m_playing);
    if (playing())
        schedule();
}
