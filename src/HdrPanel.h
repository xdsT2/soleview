#pragma once

#include <QWidget>

class QAbstractButton;
class QPushButton;
class QSlider;
class QTimer;

// 顶栏 HDR 浮层（需求池 H1-8 / Issue #4；#115 2026-12-16 Apple HIG 重绘）。
//
// 三档显示模式 + 曝光 EV，数据口径不变：三档只决定「请求什么输出」，本版没有
// 原生 HDR 输出路径，三种模式最终都走 SDR 预览，底部一行把原因写清。
// 视觉：256px 卡片（13px 圆角、深/浅双色毛玻璃与发丝描边）；标题「HDR 色调映射」
//       + 右侧 HDR/SDR 状态；Apple 分段控件（自动检测｜开启｜关闭）；曝光行
//       （标签 + 当前 EV + 重置）；Apple 蓝进度滑条与 -3/0/+3 标尺；「自动识别
//       HDR 元数据」开关（预留接口：当前无后端数据口，Wave 2 可接）。
// 防误关约束：内部点击分段 / 拖动滑条 / 点击重置与元数据开关时弹层保持打开；
//       仅点击弹层外部区域（Qt::Popup 原生）或按 Esc 才隐藏，并在 closed() 中
//       让宿主把焦点交回画布。
class HdrPanel : public QWidget
{
    Q_OBJECT
public:
    explicit HdrPanel(QWidget *parent = nullptr);

    // mode：0 自动检测 / 1 开启 / 2 关闭。hdrImage：当前图是否 HDR/EXR（决定滑块可用）。
    void setState(int mode, double ev, bool hdrImage);
    int mode() const { return m_mode; }
    double ev() const { return m_ev; }
    // 段位命中区（控件坐标）：冒烟探针按它发真实点击，不靠硬编码像素。
    QRect segmentGeometry(int index) const;
    // 曝光滑条（探针发双击用）。
    QSlider *exposureSlider() const { return m_slider; }

    // #115 预留：自动识别 HDR 元数据开关（无后端数据口，Wave 2 可接此 API）。
    void setAutoMetadata(bool on);
    bool autoMetadata() const { return m_autoMeta; }

signals:
    void modePicked(int mode);
    void evPicked(double ev);
    void autoMetadataPicked(bool on);
    // 面板收起（Esc / 点外面 / 再点顶栏）：宿主据此把焦点还给画布。
    void closed();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    QRect segmentRect(int index) const;
    int segmentAt(const QPoint &pos) const;
    QString statusText() const;
    void resetExposure();
    void syncControlStyle();

    QPushButton *m_resetButton = nullptr;
    QSlider *m_slider = nullptr;
    QAbstractButton *m_autoSwitch = nullptr;
    QTimer *m_stateTimer = nullptr;

    int m_mode = 0;
    double m_ev = 0.0;
    bool m_hdrImage = false;
    bool m_autoMeta = true;
    int m_hoverSegment = -1;
};
