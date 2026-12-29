#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QProcess>
#include <QSharedMemory>
#include <QTimer>

// 只在主窗口显示帧。解码与源文件操作留在可选组件，主线程不等待读帧。
class LivePlayback : public QObject
{
    Q_OBJECT
public:
    explicit LivePlayback(QObject *parent);
    ~LivePlayback() override;
    void start(const QString &program, const QString &path);
    void stop();
    void toggle();
    void seek(int frame);
    void step(int delta);
    bool active() const { return m_worker != nullptr; }
    bool playing() const { return active() && m_playing; }
    int index() const { return m_index; }
    int count() const { return m_count; }
    QImage frame() const { return m_frame; }

signals:
    void frameReady(const QImage &frame);
    void stateChanged(int index, int count, bool playing);
    void finished(const QString &error);

private:
    void end(const QString &error);
    void request(int frame = -1);
    void receive();
    void schedule();

    QProcess *m_worker = nullptr;
    QSharedMemory m_memory;
    QTimer m_tick;
    QTimer m_timeout;
    QElapsedTimer m_clock;
    qint64 m_deadline = 0;
    qreal m_fps = 30;
    int m_index = 0;
    int m_count = 0;
    int m_pending = -1;
    int m_requested = -1;
    bool m_playing = false;
    QImage m_frame;
};
