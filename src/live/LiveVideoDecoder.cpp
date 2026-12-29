#include "LiveVideoDecoder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QElapsedTimer>
#include <QTransform>
#include <QtEndian>

#include <cstring>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#endif

namespace {

QString hresultText(quint32 hr)
{
    return QStringLiteral("0x%1").arg(hr, 8, 16, QLatin1Char('0'));
}

} // namespace

struct LiveVideoDecoder::MfState
{
#ifdef Q_OS_WIN
    IMFSourceReader *reader = nullptr;
    bool comInited = false;
    bool mfStarted = false;
    // 带视频处理 MFT 的读取器 seek 不可靠：true 时定位走「重开 + 前滚」。
    bool reopenSeek = false;
    QSize rawSize;
    qint64 stride = 0;
    int rotation = 0;
#endif
};

LiveVideoDecoder::LiveVideoDecoder() = default;

LiveVideoDecoder::~LiveVideoDecoder()
{
    close();
}

qint64 LiveVideoDecoder::frameDurationMs() const
{
    if (m_fps > 0.5 && m_fps < 240.0)
        return qMax<qint64>(1, qRound(1000.0 / m_fps));
    return 33;
}

void LiveVideoDecoder::setTempFileToDelete(const QString &path)
{
    m_tempVideo = path;
}

bool LiveVideoDecoder::open(const QString &videoPath, QString *error)
{
    close();
    const QFileInfo fi(videoPath);
    if (!fi.isFile() || fi.size() <= 0) {
        if (error)
            *error = QStringLiteral("视频文件不存在或为空");
        return false;
    }
    m_path = videoPath;
    m_currentMs = 0;
    m_durationMs = 0;
    m_frameSize = QSize();
    m_fps = 25.0;

    QString mfError;
    if (openMf(videoPath, &mfError)) {
        m_backend = Backend::MediaFoundation;
        return true;
    }
    releaseMf();

    QString ffError;
    if (openFfmpeg(videoPath, &ffError)) {
        m_backend = Backend::Ffmpeg;
        if (error) {
            *error = QStringLiteral("系统视频解码不可用，已用 ffmpeg 兜底（播放可能不流畅）");
        }
        return true;
    }

    m_backend = Backend::None;
    if (error) {
        *error = QStringLiteral("无法解码这段实况视频：%1。"
                                "常见原因是系统缺少 HEVC 视频解码扩展；"
                                "可改用右键「导出动态视频…」拿到原始视频文件。")
                     .arg(mfError.isEmpty() ? ffError : mfError);
    }
    return false;
}

void LiveVideoDecoder::close()
{
    stopFfmpeg();
    releaseMf();
    m_backend = Backend::None;
    m_frameSize = QSize();
    m_durationMs = 0;
    m_currentMs = 0;

    // 自己产生的临时视频文件必须在这里删掉：窗口关掉之后原图片要能立即被
    // 删除 / 重命名，留着占用句柄会让资源管理器报「文件正在使用」。
    if (!m_tempVideo.isEmpty()) {
        QFile::remove(m_tempVideo);
        m_tempVideo.clear();
    }
}

void LiveVideoDecoder::releaseMf()
{
#ifdef Q_OS_WIN
    if (!m_mf)
        return;
    if (m_mf->reader) {
        m_mf->reader->Release();
        m_mf->reader = nullptr;
    }
    if (m_mf->mfStarted) {
        MFShutdown();
        m_mf->mfStarted = false;
    }
    if (m_mf->comInited) {
        CoUninitialize();
        m_mf->comInited = false;
    }
#endif
    delete m_mf;
    m_mf = nullptr;
}

bool LiveVideoDecoder::openMf(const QString &path, QString *error)
{
#ifdef Q_OS_WIN
    m_mf = new MfState;
    const auto fail = [this, error](const QString &message) {
        releaseMf();
        if (error)
            *error = message;
        return false;
    };

    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(hr)) {
        m_mf->comInited = true;
    } else if (hr != RPC_E_CHANGED_MODE) {
        return fail(QStringLiteral("COM 初始化失败（%1）").arg(hresultText(quint32(hr))));
    }
    hr = MFStartup(MF_VERSION);
    if (FAILED(hr))
        return fail(QStringLiteral("Media Foundation 启动失败（%1）").arg(hresultText(quint32(hr))));
    m_mf->mfStarted = true;

    // 两次尝试：
    //  A) 不带视频处理 MFT：IMFSourceReader::SetCurrentPosition 才真的生效，逐帧
    //     步进与时间轴拖拽依赖它（实测开着 VIDEO_PROCESSING 时 seek 返回 S_OK 却
    //     静默不生效，样本仍从原位继续吐）。
    //  B) 带 MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING：少数只输出 NV12/P010 的解码器
    //     要靠它转 RGB32；代价是 seek 失效 —— 这种情况改走「重开读取器 + 前滚」。
    QString lastError;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const bool processing = attempt == 1;
        IMFAttributes *attrs = nullptr;
        hr = MFCreateAttributes(&attrs, processing ? 1 : 0);
        if (FAILED(hr) || !attrs) {
            lastError = QStringLiteral("无法创建解码属性（%1）").arg(hresultText(quint32(hr)));
            break;
        }
        if (processing)
            attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);

        IMFSourceReader *reader = nullptr;
        const std::wstring url = QDir::toNativeSeparators(path).toStdWString();
        hr = MFCreateSourceReaderFromURL(url.c_str(), attrs, &reader);
        attrs->Release();
        if (FAILED(hr) || !reader) {
            lastError = QStringLiteral("系统无法打开这段视频（%1），可能缺少对应的解码扩展")
                            .arg(hresultText(quint32(hr)));
            continue;
        }

        // 原生类型：先取真实画面尺寸与帧率（输出类型要按它配）。
        IMFMediaType *native = nullptr;
        hr = reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, &native);
        if (FAILED(hr) || !native) {
            reader->Release();
            lastError = QStringLiteral("视频里没有可用的图像轨道（%1）")
                            .arg(hresultText(quint32(hr)));
            continue;
        }
        UINT32 nativeW = 0;
        UINT32 nativeH = 0;
        MFGetAttributeSize(native, MF_MT_FRAME_SIZE, &nativeW, &nativeH);
        UINT32 frNum = 0;
        UINT32 frDen = 0;
        MFGetAttributeRatio(native, MF_MT_FRAME_RATE, &frNum, &frDen);
        UINT32 rotation = 0;
        native->GetUINT32(MF_MT_VIDEO_ROTATION, &rotation);
        native->Release();
        if (nativeW == 0 || nativeH == 0) {
            reader->Release();
            lastError = QStringLiteral("视频尺寸无效");
            continue;
        }

        IMFMediaType *out = nullptr;
        hr = MFCreateMediaType(&out);
        if (FAILED(hr) || !out) {
            reader->Release();
            lastError = QStringLiteral("无法创建输出类型（%1）").arg(hresultText(quint32(hr)));
            continue;
        }
        out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
        MFSetAttributeSize(out, MF_MT_FRAME_SIZE, nativeW, nativeH);
        MFSetAttributeRatio(out, MF_MT_FRAME_RATE, frNum ? frNum : 25, frDen ? frDen : 1);
        MFSetAttributeRatio(out, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        hr = reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, out);
        out->Release();
        if (FAILED(hr)) {
            reader->Release();
            lastError = QStringLiteral("无法把视频转成 RGB32（%1），常见原因是缺少解码器")
                            .arg(hresultText(quint32(hr)));
            continue;
        }

        m_mf->reader = reader;
        // 带视频处理 MFT 时 seek 不可靠：标记出来，改走重开 + 前滚。
        m_mf->reopenSeek = processing;

        IMFMediaType *actual = nullptr;
        UINT32 w = nativeW;
        UINT32 h = nativeH;
        if (SUCCEEDED(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &actual))
            && actual) {
            MFGetAttributeSize(actual, MF_MT_FRAME_SIZE, &w, &h);
            actual->Release();
        }
        if (w == 0 || h == 0 || quint64(w) * h > 4096ULL * 4096) {
            reader->Release();
            m_mf->reader = nullptr;
            lastError = QStringLiteral("视频输出尺寸无效");
            continue;
        }
        if (frNum > 0 && frDen > 0)
            m_fps = double(frNum) / double(frDen);
        m_mf->rawSize = QSize(int(w), int(h));
        m_mf->rotation = (w == nativeW && h == nativeH
                          && (rotation == 90 || rotation == 180 || rotation == 270))
                             ? int(rotation) : 0;
        m_frameSize = m_mf->rotation % 180 ? m_mf->rawSize.transposed() : m_mf->rawSize;

        PROPVARIANT var;
        PropVariantInit(&var);
        if (SUCCEEDED(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE,
                                                       MF_PD_DURATION, &var))
            && var.vt == VT_UI8) {
            m_durationMs = qint64(var.uhVal.QuadPart / 10000);
        }
        PropVariantClear(&var);
        return true;
    }
    return fail(lastError.isEmpty() ? QStringLiteral("无法打开这段视频") : lastError);
#else
    Q_UNUSED(path);
    if (error)
        *error = QStringLiteral("当前系统不支持 Media Foundation");
    return false;
#endif
}

QImage LiveVideoDecoder::readMf(qint64 seekMs, bool doSeek, QString *error, bool *atEnd)
{
#ifdef Q_OS_WIN
    if (!m_mf || !m_mf->reader) {
        if (error)
            *error = QStringLiteral("解码器已关闭");
        return QImage();
    }
    if (doSeek) {
#ifdef Q_OS_WIN
        if (m_mf->reopenSeek)
            return seekByReopen(seekMs, error);
#endif
        PROPVARIANT var;
        PropVariantInit(&var);
        var.vt = VT_I8;
        var.hVal.QuadPart = LONGLONG(qMax<qint64>(0, seekMs)) * 10000;
        m_mf->reader->SetCurrentPosition(GUID_NULL, var);
        PropVariantClear(&var);
    }
    qint64 ts = 0;
    const QImage frame = readMfSample(&ts, atEnd, error);
    if (frame.isNull())
        return frame;
    m_currentMs = ts;
    return frame;
#else
    Q_UNUSED(seekMs);
    Q_UNUSED(doSeek);
    Q_UNUSED(atEnd);
    if (error)
        *error = QStringLiteral("当前系统不支持 Media Foundation");
    return QImage();
#endif
}

QImage LiveVideoDecoder::readMfSample(qint64 *tsOut, bool *atEnd, QString *error)
{
#ifdef Q_OS_WIN
    if (!m_mf || !m_mf->reader) {
        if (error)
            *error = QStringLiteral("解码器已关闭");
        return QImage();
    }
    IMFSourceReader *reader = m_mf->reader;

    DWORD streamIndex = 0;
    DWORD flags = 0;
    LONGLONG ts = 0;
    IMFSample *sample = nullptr;
    const HRESULT hr = reader->ReadSample(MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0,
                                          &streamIndex, &flags, &ts, &sample);
    if (FAILED(hr)) {
        if (error)
            *error = QStringLiteral("读取视频帧失败（%1）").arg(hresultText(quint32(hr)));
        if (sample)
            sample->Release();
        return QImage();
    }
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
        if (atEnd)
            *atEnd = true;
        if (sample)
            sample->Release();
        return QImage();
    }
    if (!sample) {
        if (error)
            *error = QStringLiteral("视频帧为空");
        return QImage();
    }
    if (tsOut)
        *tsOut = qint64(ts / 10000);

    const int w = m_mf->rawSize.width();
    const int h = m_mf->rawSize.height();
    const int expect = w * 4;
    // 首帧解码后 MF 会重协商缓冲区，例如 1080×1080 变为 1088×1088。
    // 画面仍取原始可见尺寸。行距从新类型读取，不能用总字节数除以可见高度。
    if (!m_mf->stride || (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED)) {
        IMFMediaType *actual = nullptr;
        UINT32 pitch = 0, width = 0, height = 0;
        if (SUCCEEDED(reader->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &actual))
            && actual) {
            actual->GetUINT32(MF_MT_DEFAULT_STRIDE, &pitch);
            MFGetAttributeSize(actual, MF_MT_FRAME_SIZE, &width, &height);
            actual->Release();
        }
        m_mf->stride = pitch ? qint64(qint32(pitch)) : qint64(width) * 4;
        if (width < UINT32(w) || height < UINT32(h) || qAbs(m_mf->stride) < expect) {
            sample->Release();
            if (error)
                *error = QStringLiteral("视频帧行距异常，无法转换为图像");
            return {};
        }
    }
    QImage out(w, h, QImage::Format_RGB32);
    if (out.isNull()) {
        sample->Release();
        if (error)
            *error = QStringLiteral("视频帧尺寸无效");
        return {};
    }

    IMFMediaBuffer *buffer = nullptr;
    HRESULT bhr = sample->ConvertToContiguousBuffer(&buffer);
    if (FAILED(bhr) || !buffer) {
        sample->Release();
        if (error)
            *error = QStringLiteral("无法读取视频帧缓冲（%1）").arg(hresultText(quint32(bhr)));
        return QImage();
    }

    auto copyRows = [&](const BYTE *first, qint64 step) {
        for (int y = 0; y < h; ++y)
            std::memcpy(out.scanLine(y), first + y * step, size_t(expect));
    };
    bool filled = false;
    IMF2DBuffer *buffer2d = nullptr;
    if (SUCCEEDED(buffer->QueryInterface(IID_PPV_ARGS(&buffer2d))) && buffer2d) {
        BYTE *scan = nullptr;
        LONG stride = 0;
        if (SUCCEEDED(buffer2d->Lock2D(&scan, &stride))) {
            if (scan && qAbs(qint64(stride)) >= expect) {
                copyRows(scan, stride);
                filled = true;
            }
            buffer2d->Unlock2D();
        }
        buffer2d->Release();
    }
    if (!filled) {
        BYTE *data = nullptr;
        DWORD maxLen = 0;
        DWORD curLen = 0;
        if (SUCCEEDED(buffer->Lock(&data, &maxLen, &curLen))) {
            const qint64 stride = m_mf->stride;
            const qint64 last = qAbs(stride) * (h - 1);
            if (data && last + expect <= curLen) {
                copyRows(stride < 0 ? data + last : data, stride);
                filled = true;
            }
            buffer->Unlock();
        }
    }
    buffer->Release();
    sample->Release();

    if (!filled) {
        if (error)
            *error = QStringLiteral("视频帧行距异常，无法转换为图像");
        return QImage();
    }
    // 手机视频常把竖拍方向留在轨道元数据里，MF 的 RGB32 样本仍是编码方向。
    return m_mf->rotation ? out.transformed(QTransform().rotate(m_mf->rotation)) : out;
#else
    Q_UNUSED(tsOut);
    Q_UNUSED(atEnd);
    if (error)
        *error = QStringLiteral("当前系统不支持 Media Foundation");
    return QImage();
#endif
}

// 视频处理 MFT 让 seek 失效时的兜底定位：重开读取器从头前滚到目标时间戳。
// 实况片段都很短（1–3 秒），滚动成本远低于 seek 静默失效带来的「拖了不动」。
QImage LiveVideoDecoder::seekByReopen(qint64 targetMs, QString *error)
{
#ifdef Q_OS_WIN
    releaseMf();
    QString reopenError;
    if (!openMf(m_path, &reopenError)) {
        if (error)
            *error = reopenError;
        return QImage();
    }
    if (!m_mf) {
        if (error)
            *error = QStringLiteral("解码器已关闭");
        return QImage();
    }
    if (!m_mf->reopenSeek) {
        // 重开后退回了可 seek 的读取器（例如换了媒体类型）：直接用原生 seek。
        return readMf(targetMs, true, error, nullptr);
    }
    qint64 ts = 0;
    bool end = false;
    for (int i = 0; i < 1200; ++i) {
        const QImage img = readMfSample(&ts, &end, error);
        if (img.isNull())
            return QImage();
        if (ts >= targetMs) {
            m_currentMs = ts;
            return img;
        }
    }
    if (error)
        *error = QStringLiteral("定位超时（视频帧数超出预期）");
    return QImage();
#else
    Q_UNUSED(targetMs);
    if (error)
        *error = QStringLiteral("当前系统不支持 Media Foundation");
    return QImage();
#endif
}

QImage LiveVideoDecoder::nextFrame(bool *atEnd, QString *error)
{
    if (atEnd)
        *atEnd = false;
    if (m_backend == Backend::MediaFoundation)
        return readMf(0, false, error, atEnd);
    if (m_backend == Backend::Ffmpeg)
        return readFfmpeg(-1, error, atEnd);
    if (error)
        *error = QStringLiteral("解码器未打开");
    return QImage();
}

QImage LiveVideoDecoder::frameAtMs(qint64 ms, QString *error)
{
    if (m_backend == Backend::MediaFoundation)
        return readMf(ms, true, error, nullptr);
    if (m_backend == Backend::Ffmpeg)
        return readFfmpeg(ms, error);
    if (error)
        *error = QStringLiteral("解码器未打开");
    return QImage();
}

QImage LiveVideoDecoder::stepFrame(int delta, QString *error)
{
    const qint64 fd = frameDurationMs();
    const qint64 maxMs = m_durationMs > 0 ? m_durationMs - 1 : 0;
    const qint64 target = qBound<qint64>(0, m_currentMs + qint64(delta) * fd,
                                         qMax<qint64>(0, maxMs));

    if (m_backend == Backend::Ffmpeg)
        return frameAtMs(target, error);
    if (m_backend != Backend::MediaFoundation) {
        if (error)
            *error = QStringLiteral("解码器未打开");
        return QImage();
    }

#ifdef Q_OS_WIN
    if (m_mf && m_mf->reopenSeek)
        return readMf(target, true, error, nullptr);
    // MF 的 SetCurrentPosition 只保证落到「不晚于目标」的样本，短 GOP 下直接
    // seek 再读一帧会原地打转（实测 seek 300ms 回来还是 200ms 那帧）。逐帧步进
    // 改成：从目标前 4 帧处顺序读，按时间戳挑严格早于 / 晚于当前帧的相邻一帧。
    const qint64 base = m_currentMs;
    const qint64 from = qMax<qint64>(0, target - 4 * fd);
    PROPVARIANT var;
    PropVariantInit(&var);
    var.vt = VT_I8;
    var.hVal.QuadPart = LONGLONG(from) * 10000;
    // seek 失败不致命：下面按时间戳顺序读结果找相邻帧，找不到再退一次普通定位。
    m_mf->reader->SetCurrentPosition(GUID_NULL, var);
    PropVariantClear(&var);

    QString readError;
    bool end = false;
    qint64 ts = 0;
    QImage img = readMfSample(&ts, &end, &readError);
    QImage best;
    qint64 bestTs = -1;
    for (int i = 0; i < 64 && !img.isNull(); ++i) {
        if (delta < 0) {
            if (ts < base) {
                best = img;
                bestTs = ts;
            } else if (bestTs >= 0) {
                break;   // 越过当前帧就不再往后找
            }
        } else if (ts > base) {
            best = img;
            bestTs = ts;
            break;
        }
        ts = 0;
        img = readMfSample(&ts, &end, &readError);
    }
    if (!best.isNull()) {
        m_currentMs = bestTs;
        return best;
    }
    // 已在首帧 / 尾帧：按目标位置钳住后重新读一帧（画面不动，但位置与 UI 一致）。
    return readMf(target, true, error, nullptr);
#else
    if (error)
        *error = QStringLiteral("当前系统不支持 Media Foundation");
    return QImage();
#endif
}

bool LiveVideoDecoder::openFfmpeg(const QString &path, QString *error)
{
    m_ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
    if (m_ffmpeg.isEmpty()) {
        if (error)
            *error = QStringLiteral("未找到 ffmpeg.exe");
        return false;
    }
    // 只读探测：ffmpeg 对「只给 -i 不给输出」会以非 0 退出，但 stderr 里带着
    // 时长 / 分辨率 / 帧率这三项我们需要的信息。
    QProcess probe;
    probe.start(m_ffmpeg, { QStringLiteral("-hide_banner"), QStringLiteral("-i"), path });
    if (!probe.waitForFinished(15000)) {
        probe.kill();
        probe.waitForFinished(2000);
        if (error)
            *error = QStringLiteral("ffmpeg 探测超时");
        return false;
    }
    const QString text = QString::fromUtf8(probe.readAllStandardError());

    const QRegularExpression durRe(
        QStringLiteral("Duration:\\s*(\\d+):(\\d+):(\\d+(?:\\.\\d+)?)"));
    const QRegularExpressionMatch dm = durRe.match(text);
    if (dm.hasMatch()) {
        const qint64 hours = dm.captured(1).toLongLong();
        const qint64 minutes = dm.captured(2).toLongLong();
        const double seconds = dm.captured(3).toDouble();
        m_durationMs = qint64((hours * 3600 + minutes * 60) * 1000.0 + seconds * 1000.0);
    }

    const int videoAt = text.indexOf(QStringLiteral("Video:"));
    const QString videoLine = videoAt >= 0 ? text.mid(videoAt, text.indexOf('\n', videoAt) - videoAt)
                                           : QString();
    const QRegularExpression sizeRe(QStringLiteral("(\\d{2,5})x(\\d{2,5})"));
    const QRegularExpressionMatch sm = sizeRe.match(videoLine);
    if (!sm.hasMatch()) {
        if (error)
            *error = QStringLiteral("ffmpeg 读不出视频分辨率");
        return false;
    }
    m_frameSize = QSize(sm.captured(1).toInt(), sm.captured(2).toInt());

    const QRegularExpression fpsRe(QStringLiteral("([\\d.]+)\\s*fps"));
    const QRegularExpressionMatch fm = fpsRe.match(videoLine);
    if (fm.hasMatch()) {
        const double fps = fm.captured(1).toDouble();
        if (fps > 0.5 && fps < 240.0)
            m_fps = fps;
    }
    if (m_frameSize.width() <= 0 || m_frameSize.height() <= 0) {
        if (error)
            *error = QStringLiteral("ffmpeg 返回的视频尺寸无效");
        return false;
    }
    return true;
}

void LiveVideoDecoder::stopFfmpeg()
{
    if (!m_ffStream)
        return;
    if (m_ffStream->state() != QProcess::NotRunning) {
        m_ffStream->kill();
        m_ffStream->waitForFinished(2000);
    }
    m_ffStream.reset();
}

// 顺序播放只启动一次进程。BMP 自带帧长和实际画幅，能处理 MOV 中的裁边、
// 旋转和多路视频；只取第一条视频轨，不会把深度图误当照片。
QImage LiveVideoDecoder::readFfmpeg(qint64 ms, QString *error, bool *atEnd)
{
    if (!m_ffStream || ms >= 0) {
        stopFfmpeg();
        m_ffStart = qMax<qint64>(0, ms);
        m_ffIndex = 0;
        m_ffStream = std::make_unique<QProcess>();
        const auto sec = QString::number(m_ffStart / 1000.0, 'f', 3);
        m_ffStream->start(m_ffmpeg, {
            QStringLiteral("-nostdin"), QStringLiteral("-v"), QStringLiteral("error"),
            QStringLiteral("-ss"), sec, QStringLiteral("-i"), m_path,
            QStringLiteral("-map"), QStringLiteral("0:v:0"),
            QStringLiteral("-vsync"), QStringLiteral("0"),
            QStringLiteral("-pix_fmt"), QStringLiteral("bgra"),
            QStringLiteral("-c:v"), QStringLiteral("bmp"),
            QStringLiteral("-f"), QStringLiteral("image2pipe"), QStringLiteral("pipe:1")
        }, QIODevice::ReadOnly);
    }

    QElapsedTimer elapsed;
    elapsed.start();
    auto readBytes = [&](qsizetype count) {
        QByteArray bytes(count, Qt::Uninitialized);
        qsizetype done = 0;
        while (done < count) {
            const qint64 n = m_ffStream->read(bytes.data() + done, count - done);
            if (n > 0) {
                done += n;
                continue;
            }
            const int left = 15000 - int(elapsed.elapsed());
            if (n < 0 || left <= 0 || !m_ffStream->waitForReadyRead(left))
                break;
        }
        bytes.truncate(done);
        return bytes;
    };
    const QByteArray header = readBytes(14);
    if (header.isEmpty() && atEnd && m_ffIndex > 0
        && m_ffStream->state() == QProcess::NotRunning
        && m_ffStream->exitStatus() == QProcess::NormalExit && m_ffStream->exitCode() == 0) {
        *atEnd = true;
        return {};
    }
    const quint32 len = header.size() == 14 && header.startsWith("BM")
                            ? qFromLittleEndian<quint32>(header.constData() + 2) : 0;
    if (len >= 54 && len <= 4096u * 4096u * 4u + 4096u) {
        const auto payload = readBytes(len - 14);
        if (payload.size() == len - 14) {
            const auto frame = QImage::fromData(header + payload, "BMP");
            if (!frame.isNull()) {
                m_currentMs = m_ffStart + qRound64(m_ffIndex++ * 1000.0 / m_fps);
                m_frameSize = frame.size();
                return frame;
            }
        }
    }
    if (error)
        *error = QStringLiteral("ffmpeg 未能解出这一帧");
    return {};
}
