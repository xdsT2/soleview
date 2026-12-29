#pragma once

#include <QWidget>

class QTimer;

// 主窗「实况播放」入口（B1 / Issue #12）。
// ---------------------------------------------------------------------------
// 实况照片与多帧 GIF 共用此入口；与 PanoChip 同一套胶囊视觉（半透明深色、
// 不发光不加阴影），位置在 360° 胶囊左侧 8px，两者同时出现时互不遮挡。
// 与 PanoChip 一样刻意设成 Qt::NoFocus：它是一张图的附加入口，不能抢走画布的
// 键盘焦点，翻转/缩放/翻页快捷键必须保持原样可达。
class LivePhotoChip : public QWidget
{
    Q_OBJECT
public:
    explicit LivePhotoChip(QWidget *parent = nullptr);
    void setGif(bool gif);
    bool isGif() const { return m_gif; }

    void setActive(bool active);  // false = 隐藏（当前图不是实况图）
    // #115：Apple Vibrancy 胶囊 + 动态呼吸播放态（true = 正在播放实况）。
    void setPlaying(bool playing);
    bool isPlaying() const { return m_playing; }
    QSize sizeHint() const override;

signals:
    void clicked();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void enterEvent(QEnterEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    void syncBreathTimer();
    QString currentLabel() const;

    bool m_active = false;
    bool m_gif = false;
    bool m_hover = false;
    bool m_pressed = false;
    bool m_playing = false;
    qreal m_phase = 0.0;
    QTimer *m_breathTimer = nullptr;
};
