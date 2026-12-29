#pragma once

#include "ImageFacts.h"
#include "ImageSourceStamp.h"

#include <QCache>
#include <QFutureWatcher>
#include <QImage>
#include <QMetaType>
#include <QObject>
#include <QStringList>

// 单个文件的头信息探测结果（需求池 D2-4：开图前头信息预探测层）。
// 除尺寸与拍摄日期外，其余字段都是「能判定就填、判定不了就是未知/否」：
// 不同格式能从文件头拿到的信息量差别很大（JPEG 有 precision 与 IFD1 缩略图，
// 裸 TIFF 的 BitsPerSample 要跟随偏移、代价高），调用方不要拿它们做硬判断。
struct ImageProbeResult : ImageFacts
{
    int orientation = 0;            // EXIF Orientation，0 = 未知，1 = 正常
    int bitDepth = 0;               // 每通道位深，0 = 未知
    bool hasAlpha = false;          // 文件头能判定时填
    bool hasEmbeddedThumb = false;  // JPEG EXIF IFD1 / HEIF 内嵌缩略图存在性，尽力而为
    QString format;                 // 小写格式名（QImageReader::format() 或后缀）
};
Q_DECLARE_METATYPE(ImageProbeResult)

// 图片总览每次只关心一份文件列表。换目录或关闭时取消旧请求，已在执行
// 的任务只持有值拷贝。文件状态检查、读头和 EXIF 解析全在后台车道完成。
class ImageProbe : public QObject
{
    Q_OBJECT
public:
    explicit ImageProbe(QObject *parent = nullptr);
    ~ImageProbe() override;

    // 仅供后台连翻预览使用。返回未按 EXIF 旋转的缩略图，不能写入原图缓存。
    static QImage jpegThumbnail(const QString &path, QSize encodedSize);

    // GUI 线程调用。替换而非追加，缓存命中也通过 probed 交付。
    void setFiles(const QStringList &paths);
    void cancel();
    bool isIdle() const { return m_next == m_paths.size() && m_active.isEmpty(); }

signals:
    // 下标始终属于最近一次 setFiles 传入的列表。
    void probed(qsizetype index, const ImageProbeResult &result);

private:
    struct Entry {
        ImageProbeResult result;
        ImageSourceStamp source;
    };

    static Entry readEntry(const QString &path, const Entry &cached);
    static ImageProbeResult probeFile(const QString &path);
    void pump();

    // 仅在 GUI 线程读写。切回旧目录时后台验证 mtime 和长度后才能复用。
    QCache<QString, Entry> m_cache{8192};
    QStringList m_paths;
    qsizetype m_next = 0;
    QList<QFutureWatcher<Entry> *> m_active;
};
