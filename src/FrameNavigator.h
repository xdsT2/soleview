#pragma once

#include <QImage>
#include <QString>
#include <QVector>

class QImageReader;

// 多帧图片导航：动画 GIF / MNG / Animated WebP / APNG / ANI / AVIF / JXL、
// 多页 TIFF 的逐帧读取。
// 独立于主窗口，MainWindow 只负责把它返回的帧显示出来。
//
// 三种工作模式：
//  1) 随机访问（GIF / TIFF）：imageCount() 有效，frameAt() 任意定位；
//  2) 顺序访问（MNG）：libmng 插件不实现 imageCount / jumpToImage，
//     只能 read() 一路往下读，到末尾重建 reader 回绕；
//  3) 内存帧列表（Animated WebP / APNG / ANI / AVIF / JXL）：由 ExtraImageLoader
//     一次解码整套合成画布帧与精准延迟，支持任意帧跳转与双向轮播。
class FrameNavigator
{
public:
    FrameNavigator() = default;
    ~FrameNavigator();
    FrameNavigator(const FrameNavigator &) = delete;
    FrameNavigator &operator=(const FrameNavigator &) = delete;

    // 打开文件，若为多帧则持有 reader 或缓存帧表，否则清空。
    void open(const QString &path);
    void clear();

    bool hasFrames() const { return m_memoryMode || m_sequential || m_count > 1; }
    int frameIndex() const { return m_index; }
    // 总帧数；0 表示未知（MNG 顺序模式不预扫描，避免打开即全解一遍）
    int frameCount() const { return m_sequential ? 0 : m_count; }

    // 最近一次成功取到的帧的文件自带延迟（毫秒）。
    // P0 动图自动播放按它推进，禁止用固定值（需求书硬规则 1）。
    int lastDelay() const { return m_lastDelay; }
    // 是否属于“应自动播放”的格式：GIF / MNG / WebP / APNG / ANI / AVIF / JXL。
    // 多页 TIFF 保持手动逐帧（扫描件自动翻页是干扰）。
    bool animatable() const { return m_animatable; }
    bool isGif() const { return !m_gifFrame.isNull(); }

    // 读取指定帧；越界/失败返回空 QImage。
    QImage frameAt(int index);
    QImage nextFrame();  // 回绕
    QImage prevFrame();  // 回绕

private:
    void restartSequential();   // 顺序模式：重建 reader 回到第 0 帧

    QImageReader *m_reader = nullptr;
    QImage m_gifFrame; // 只保留当前合成帧，另存时保留透明部分
    QVector<QImage> m_cachedFrames;
    QVector<int> m_cachedDelays;
    int m_index = 0;
    int m_count = 0;
    int m_lastDelay = 0;
    int m_seqPos = 0;           // 顺序模式：当前已读到第几帧（0 基）
    bool m_animatable = false;
    bool m_sequential = false;
    bool m_memoryMode = false;
};
