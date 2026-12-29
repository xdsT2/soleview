#include "BatchConvertJob.h"

#include "DecodeLimits.h"
#include "ExtraImageLoader.h"
#include "HeifLoader.h"
#include "PsdLoader.h"
#include "RawImageLoader.h"
#include "SvgLoader.h"

#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QImageWriter>
#include <QTemporaryFile>
#include <QTransform>

namespace BatchConvert {
namespace {

const QSize kPreviewBox(960, 960);

bool tooLarge(QSize size, int bytesPerPixel = 4)
{
    const auto gate = DecodeLimits::evaluate(size, bytesPerPixel);
    return gate.tooLarge || gate.shortMemory;
}

// 预览与转换走相同的格式分派、方向与解码门限。QImageReader 可以直接请求缩略图，
// 其它解码器拿到原始尺寸后立即缩小，不将大图保留在界面线程。
QImage readImage(const QString &path, bool autoRotate, QSize *previewSize, Error &error)
{
    QImage image;
    if (PsdLoader::isPsdPath(path)) {
        image = PsdLoader::load(path, false).composite;
    } else if (SvgLoader::isSvgPath(path)) {
        image = SvgLoader::render(path, QSize(), false);
    } else if (ExtraImageLoader::isExtraPath(path)) {
        image = ExtraImageLoader::load(path);
    } else if (isRawFilePath(path)) {
        image = loadRawImage(path, nullptr);
    } else {
        QImageReader reader(path);
        reader.setAutoTransform(autoRotate);
        const QSize original = reader.size();
        if (tooLarge(original)) {
            error = Error::Size;
            return {};
        }
        if (previewSize && !original.isEmpty()) {
            *previewSize = original;
            if (autoRotate && reader.transformation().testFlag(QImageIOHandler::TransformationRotate90)) {
                previewSize->transpose();
            }
            if (original.width() > kPreviewBox.width() || original.height() > kPreviewBox.height()) {
                reader.setScaledSize(original.scaled(kPreviewBox, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
            }
        }
        image = reader.read();
        if (image.isNull()) {
            image = loadHeifImage(path, nullptr);
            if (previewSize) *previewSize = image.size();
        }
    }
    if (image.isNull()) {
        error = Error::Read;
        return {};
    }
    if (previewSize) {
        if (previewSize->isEmpty()) *previewSize = image.size();
        if (image.width() > kPreviewBox.width() || image.height() > kPreviewBox.height()) {
            const QSize size = image.size().scaled(kPreviewBox, Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
            image = image.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
    }
    return image;
}

} // namespace

Preview preview(const QString &path, bool autoRotate)
{
    Preview result;
    Error error = Error::None;
    result.image = readImage(path, autoRotate, &result.original, error);
    return result;
}

QImage rotated(const QImage &image, int rotation)
{
    if (rotation < 1 || rotation > 3) return image;
    QTransform transform;
    transform.rotate(rotation == 1 ? -90.0 : (rotation == 2 ? 90.0 : 180.0));
    return image.transformed(transform, Qt::SmoothTransformation);
}

QSize outputSize(QSize oriented, const Options &options)
{
    if (oriented.isEmpty()) return {};
    const int width = options.bounds.width();
    const int height = options.bounds.height();
    if (!options.keepRatio || (width <= 0 && height <= 0)) {
        return QSize(width > 0 ? width : oriented.width(), height > 0 ? height : oriented.height());
    }
    if (width > 0 && height > 0) {
        return oriented.scaled(width, height, Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
    }
    if (width > 0) return QSize(width, qMax(1, qRound(double(width) * oriented.height() / oriented.width())));
    return QSize(qMax(1, qRound(double(height) * oriented.width() / oriented.height())), height);
}

QString outputName(const QString &source, const Options &options)
{
    return options.prefix + QFileInfo(source).completeBaseName() + QLatin1Char('.') + options.extension;
}

Result convert(const QString &source, const Options &options)
{
    const QString name = outputName(source, options);
    // 不允许绕过界面校验的调用者通过前缀指定子路径、绝对路径或 NTFS 数据流。
    if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))
        || name.contains(QLatin1Char(':'))) return {{}, Error::Write};
    Error error = Error::None;
    QImage image = readImage(source, options.rotation == 4, nullptr, error);
    if (image.isNull()) return {{}, error};
    image = rotated(image, options.rotation);
    if (image.isNull()) return {{}, Error::Transform};
    const QSize target = outputSize(image.size(), options);
    if (target != image.size()) {
        if (tooLarge(target, qMax(4, image.depth() / 8))) return {{}, Error::Size};
        image = image.scaled(target, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        if (image.isNull()) return {{}, Error::Transform};
    }

    const QDir dir(options.directory.isEmpty() ? QFileInfo(source).absolutePath() : options.directory);
    if (!dir.isAbsolute() || !QDir().mkpath(dir.absolutePath())) return {{}, Error::Folder};

    // 先在目标目录完整编码，再用不会覆盖已有文件的 rename 发布。即使其它进程在
    // 选名后抢先写入，也只会换名或失败；取消或失败时自动移除本次临时文件。
    QTemporaryFile file(dir.filePath(QStringLiteral(".soleview-XXXXXX")));
    if (!file.open()) return {{}, Error::Write};
    {
        QImageWriter writer(&file, options.extension.toLatin1());
        if (options.quality >= 0) writer.setQuality(options.quality);
        if (!writer.write(image) || !file.flush()) return {{}, Error::Write};
    }
    file.close();
    const QString base = QFileInfo(name).completeBaseName();
    for (int n = 0; n < 10000; ++n) {
        const QString candidate = n == 0 ? name : base + (n == 1
            ? QStringLiteral("_converted.") : QStringLiteral("_converted_%1.").arg(n)) + options.extension;
        const QString path = dir.filePath(candidate);
        if (QFileInfo::exists(path)) continue;
        if (file.rename(path)) {
            file.setAutoRemove(false);
            return {path, Error::None};
        }
        if (!QFileInfo::exists(path)) return {{}, Error::Write};
    }
    return {{}, Error::NameConflict};
}

} // namespace BatchConvert
