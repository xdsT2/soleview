#pragma once

#include <QWidget>
#include "HdrFrame.h"

class QAbstractButton;
class QPushButton;
class QSlider;

// 配置、文件类型、显示器能力、实际呈现状态分别传入。只有提交成功才显示 HDR 输出。
class HdrPanel : public QWidget
{
    Q_OBJECT
public:
    explicit HdrPanel(QWidget *parent = nullptr);

    void setState(int mode, double ev, HdrFrame::Kind kind, bool screenHdr,
                  bool presenting, bool pending);
    QString statusText() const;
    QAbstractButton *metadataSwitch() const { return m_autoSwitch; }
    int mode() const { return m_mode; }
    double ev() const { return m_ev; }
    // 段位命中区（控件坐标）：冒烟探针按它发真实点击，不靠硬编码像素。
    QRect segmentGeometry(int index) const;
    // 曝光滑条（探针发双击用）。
    QSlider *exposureSlider() const { return m_slider; }

    void setAutoMetadata(bool on);
    void setTriggerRect(const QRect &globalRect) { m_triggerRect = globalRect; }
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
    void resetExposure();
    void syncControlStyle();

    QPushButton *m_resetButton = nullptr;
    QSlider *m_slider = nullptr;
    QAbstractButton *m_autoSwitch = nullptr;
    HdrFrame::Kind m_kind = HdrFrame::Kind::None;
    bool m_screenHdr = false;
    bool m_presenting = false;
    bool m_pending = false;
    QRect m_triggerRect;

    int m_mode = 0;
    double m_ev = 0.0;
    bool m_hdrImage = false;
    bool m_autoMeta = true;
    int m_hoverSegment = -1;
};
