#include "LiveStream.h"
#include "LivePhotoMetadata.h"
#include "LiveVideoDecoder.h"

#include <QFile>
#include <QSharedMemory>
#include <QTemporaryDir>
#include <QTextStream>
#include <cstring>

int LiveStream::run(const LivePhoto::Info &info, const QString &key)
{
    // 单帧握手，消费者复制完成才会请求下一帧。读到 EOF 即释放视频和临时文件。
    QFile input, output;
    if (!input.open(stdin, QIODevice::ReadOnly | QIODevice::Unbuffered)
        || !output.open(stdout, QIODevice::WriteOnly | QIODevice::Unbuffered))
        return 2;
    QTextStream out(&output);
    out.setEncoding(QStringConverter::Utf8);
    auto fail = [&](QString message) {
        out << "ERROR " << message.simplified() << Qt::endl;
        return 3;
    };
    if (!info.valid())
        return fail(QStringLiteral("未找到可播放的动态片段"));

    QTemporaryDir tmp;
    if (!tmp.isValid())
        return fail(QStringLiteral("无法创建实况临时目录"));
    const auto video = tmp.filePath(info.kind == LivePhoto::Kind::AppleLivePhoto
                                     ? QStringLiteral("live.mov") : QStringLiteral("live.mp4"));
    QString error;
    LiveVideoDecoder decoder;
    if (!LivePhoto::extractVideoToFile(info, video, &error) || !decoder.open(video, &error))
        return fail(error);

    QSharedMemory memory(key);
    QImage frame = decoder.nextFrame(nullptr, &error);
    const QSize size = frame.size();
    if (frame.isNull())
        return fail(error);
    // 手机视频的帧间隔不一定相等。时长只用于估计总数，逐帧与定位按实际输出计数。
    int index = 0;
    qint64 count = qRound64(decoder.durationMs() * decoder.fps() / 1000.0);
    const qint64 pixels = qint64(frame.width()) * frame.height();
    if (pixels > maxPixels || !memory.create(pixels * 4))
        return fail(QStringLiteral("无法为实况画面分配缓冲区"));
    while (!frame.isNull()) {
        if (frame.size() != size)
            return fail(QStringLiteral("实况视频尺寸发生变化"));
        frame.convertTo(QImage::Format_RGB32);
        if (frame.isNull() || frame.sizeInBytes() != pixels * 4)
            return fail(QStringLiteral("实况画面格式无效"));
        std::memcpy(memory.data(), frame.constBits(), size_t(frame.sizeInBytes()));
        out << "FRAME " << size.width() << ' ' << size.height() << ' '
            << index << ' ' << count << ' ' << decoder.fps() << Qt::endl;
        if (out.status() != QTextStream::Ok)
            return 0;
        const QByteArray command = input.readLine(64).trimmed();
        if (command.isEmpty())
            return 0;
        bool end = false;
        error.clear();
        if (command == "next") {
            frame = decoder.nextFrame(&end, &error);
            ++index;
            if (end) {
                out << "END" << Qt::endl;
                return 0;
            }
        } else {
            bool ok = false;
            const int target = command.toInt(&ok);
            if (!ok || target < 0 || target >= count)
                return fail(QStringLiteral("实况视频定位超出范围"));
            // 实况只有数十帧。前进沿用当前读取器，回拖时才回到第一帧。
            if (target < index) {
                frame = decoder.frameAtMs(0, &error);
                index = 0;
            }
            while (!frame.isNull() && index < target) {
                auto next = decoder.nextFrame(&end, &error);
                if (end) {
                    count = index + 1; // 拖到估计末帧时保留最后一帧供用户保存
                    break;
                }
                frame = std::move(next);
                ++index;
            }
        }
    }
    return fail(error.isEmpty() ? QStringLiteral("无法读取实况画面") : error);
}
