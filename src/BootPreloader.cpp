#include "BootPreloader.h"

#include "ArchiveStore.h"
#include "Config.h"
#include "DecodeLimits.h"
#include "PathNormalize.h"
#include "RegionProvider.h"
#include "DecodeService.h"
#include "DisplayFrame.h"
#include "ExtraImageLoader.h"
#include "LoadError.h"
#include "ImageSourceStamp.h"
#include "PsdLoader.h"
#include "RawImageLoader.h"
#include "SvgLoader.h"
#include "TileRowPump.h"
#include "UltraHdrLoader.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>
#include <QThread>
#include <QWaitCondition>
#include <utility>

namespace BootPreloader {

namespace {

struct Slot
{
    QString path;
    QString matchKey;  // 分隔符/大小写归一后的比较键（Windows 大小写不敏感）
    ImageSourceStamp source;
    Options opt;
    QImage image;
    bool started = false;   // 本槽已认领一个目标（即使还没解完）
    bool finished = false;  // worker 已落地（成功 or 失败），用于唤醒 waiter
};

QMutex g_mutex;
QWaitCondition g_done;
Slot g_slot;
quint64 g_token = 0;

// 必须在持锁状态下调用。作废当前任务和结果，旧 worker 回来按 token 自弃。
void clearLocked()
{
    ++g_token;
    g_slot = Slot();
    g_done.wakeAll();
}

// 启动参数与 MainWindow::openFile 的唯一归一化口径：本地文件还原 8.3 短名并
// 取绝对长路径；包内条目原样返回。UNC 只统一分隔符、不做 cleanPath 以外的
// 任何 I/O（#53：GUI 线程绝不因路径字符串去碰网络）。
QString canonicalBootPath(const QString &path)
{
    if (path.isEmpty() || ArchiveStore::isEntryPath(path)) {
        return path;
    }
    if (PathNormalize::isUncPath(path)) {
        return QDir::cleanPath(QDir::fromNativeSeparators(path));
    }
    return PathNormalize::toLongPath(QFileInfo(path).absoluteFilePath());
}

// 字面比较键：统一 '/'，Windows 下再折叠大小写（盘符大小写也算同一路径）。
QString bootMatchKey(const QString &path)
{
    QString key = path;
    key.replace(QLatin1Char('\\'), QLatin1Char('/'));
#ifdef Q_OS_WIN
    key = key.toLower();
#endif
    return key;
}

// 快路径不碰文件系统；仅当字面写法不一致时才回退到归一化比较，兼容命令行
// 传来的反斜杠 / 相对路径 / 8.3 短名与前台长路径之间的失配。
bool slotMatchesPath(const Slot &slot, const QString &path)
{
    if (slot.path == path || slot.matchKey == bootMatchKey(path)) {
        return true;
    }
    if (path.isEmpty() || slot.matchKey.isEmpty()) {
        return false;
    }
    return slot.matchKey == bootMatchKey(canonicalBootPath(path));
}

bool sameOptions(const Options &a, const Options &b)
{
    return a.imageIcc == b.imageIcc && a.hdrTonemap == b.hdrTonemap
           && qFuzzyCompare(a.hdrEv + 1.0f, b.hdrEv + 1.0f) && a.noRaw == b.noRaw;
}

// 这些 extra 格式的解码尺寸取决于视口提示，而启动时还不知道视口；
// 复用会造成「预解码尺寸 != 前台全量尺寸」，直接跳过交给原路径。
bool isViewportSizedExtra(const QString &suffix)
{
    static const QSet<QString> kSkip = {
        QStringLiteral("wmf"), QStringLiteral("emf")
    };
    return kSkip.contains(suffix);
}

// #25 O-1 / O-2：这张图的前台打开路径是否由瓦片接管（不再消费整图预解码）。
// 瓦片命中/流式建层只需要 overview.png 或按带解码，BootPreloader 在这里预先
// 整图解码只会：① 和 Heavy 车道的 overview 读抢 CPU/磁盘（重开 ov_ms 300+ms）；
// ② 把几百 MB 整图（无 overview 的 JPEG/BMP/538 MiB TIFF）留在内存里，
// 前台却从不 take()，白白制造峰值。仅当瓦片开关打开且本地路径时判定。
bool tileOpenOwnsPath(const QString &path, const QString &suffix, const Options &opt)
{
    // P2-1：TIFF 不能一律跳过。PyramidEngine 只接管「分块且达阈值」或「条带且
    // stripTileEligible」的文件；多页 / 16bit / CMYK / 非白名单压缩等都会回落
    // requestFull（ImageCache 会消费预解码），小图也走整图路径。这里用
    // TileRowPump 的头/IFD 探测（libtiff 只读 TAG，不解像素）拿尺寸与资格：
    // 仅当达到全览门限且确实会由金字塔/流式瓦片接管时才跳过整图预解码。
    if (suffix == QLatin1String("tif") || suffix == QLatin1String("tiff")) {
        const TileRowPump::SourceInfo info = TileRowPump::probe(path, opt.imageIcc);
        if (!info.valid || !RegionProvider::wantsOverview(info.size(), QSize())) {
            return false;   // 未知/小图：保留预解码
        }
        // tiff-tiled 交后台 PyramidEngine 判定是否接管；多页/回退类不跳过。
        return info.eligible
               || (info.reason == QLatin1String("tiff-tiled") && !info.multiPage);
    }
    // 与 MainWindow 的分派门限同口径：白名单格式 + 达到全览门限才走瓦片。
    // probe 只读文件头（PNG 到首个 IDAT / JPEG 头 / BMP 头），不解像素。
    const TileRowPump::SourceInfo info = TileRowPump::probe(path, opt.imageIcc);
    if (!info.valid || !info.eligible) {
        return false;
    }
    return RegionProvider::wantsOverview(info.size(), QSize());
}

// 与前台同一条生产链路：解码 → DisplayFrame::prepare（ICC / tone map）。
// 走的是 ImageCache 全图分支同一批入口，保证复用结果的像素与常规加载一致。
QImage decodeAndPrepare(const QString &path, const Options &opt)
{
    // 预解码槽只存 SDR。增益图必须交给带屏幕策略的主解码，否则首张会丢失高光。
    if (UltraHdrLoader::hasGainMapHint(path))
        return {};
    // 测试注入的慢解码：仅用于确定性地覆盖 takeBlocking 超时路径，
    // 正式运行没有这个环境变量（值为空/0）。
    const QByteArray delay = qgetenv("SOLEVIEW_BOOT_PRELOAD_DELAY_MS");
    if (!delay.isEmpty()) {
        const int ms = delay.toInt();
        if (ms > 0 && ms < 60000) {
            QThread::msleep(static_cast<unsigned long>(ms));
        }
    }

    QString err;
    LoadErrorCategory cat = LoadErrorCategory::None;
    QImage img;
    // #37 同源风险：任何整图解码入口在 read() 之前都要过同一道门限。
    // 门限外返回空图（不申请内存），前台会按原拒绝路径报 TooLarge。
    // #73：PNG 用轻量头解析拿尺寸，绕开 QImageReader 的构造开销（152 MB 的图
    // 上构造 + setAutoTransform 实测要 3 秒）。
    QImageReader reader;
    const QSize pngSize = RegionProvider::supportsOverview(path)
                              ? RegionProvider::probeSize(path) : QSize();
    if (pngSize.isEmpty())
        reader.setFileName(path);
    const QSize srcSize = pngSize.isEmpty() ? reader.size() : pngSize;
    if (DecodeLimits::exceeds(srcSize)) {
        return QImage();
    }
    // #73：预解码阶段对大图也走全览降采样。否则这里全量解 6 s，前台 worker
    // 等 3 s 超时后再自己解一遍——同一张图解两次，首屏直接翻倍。
    if (!pngSize.isEmpty() && RegionProvider::wantsOverview(srcSize, QSize())) {
        img = RegionProvider::readOverview(path, QSize(), &err);
    }
    if (img.isNull()) {
        if (ExtraImageLoader::isExtraPath(path)) {
            img = ExtraImageLoader::load(path, QSize(), &err, &cat, opt.hdrTonemap, opt.hdrEv);
        } else {
            if (!pngSize.isEmpty())
                reader.setFileName(path);
            reader.setAutoTransform(true);
            img = reader.read();
        }
    }
    if (img.isNull()) {
        return QImage();
    }
    // 带源路径：无内嵌 ICC 时按 EXIF 声明补色彩空间（#51），与前台同一口径。
    return DisplayFrame::prepare(path, img, DisplayFrame::PrepareOptions{opt.imageIcc, opt.hdrTonemap});
}

// 只有匹配本次请求的消费者能取走结果。先释放锁，再做文件系统检查。
bool consume(Slot slot, const Options &expected, QImage *out)
{
    if (slot.image.isNull() || !sameOptions(slot.opt, expected))
        return false;
    if (!slot.source.matches(ImageSourceStamp::read(QFileInfo(slot.path))))
        return false;
    if (out)
        *out = std::move(slot.image);
    return true;
}

Slot takeSlotLocked()
{
    Slot result = std::move(g_slot);
    clearLocked();
    return result;
}

} // namespace

Options optionsFromConfig()
{
    Options o;
    o.imageIcc = Config::instance().imageIcc();
    o.hdrTonemap = Config::instance().hdrTonemap();
    // 曝光补偿只在本会话内有效（主程序不再从配置恢复），预加载同样从 0 EV 起步。
    o.hdrEv = 0.0f;
    o.noRaw = Config::instance().noRawLoad();
    return o;
}

void start(const QString &path)
{
    // 先按字面排除 UNC，不能为一次预加载在建窗前同步访问网络共享。
    if (path.isEmpty() || PathNormalize::isUncPath(path) || ArchiveStore::isEntryPath(path))
        return;
    const QFileInfo fi(path);
    if (!fi.isFile()) {
        return;
    }
    // 命令行路径可能是反斜杠 / 相对路径 / 8.3 短名；与 MainWindow::openFile
    // 同口径归一化后再探测和解码，否则前台拿到的长路径永远取不到这份结果。
    const QString canonical = PathNormalize::toLongPath(fi.absoluteFilePath());
    const QString suffix = fi.suffix().toLower();
    // RAW / PSD / SVG / 视口相关矢量走各自 loader，QImageReader 的结果不等价。
    if (isRawFilePath(path) || PsdLoader::isPsdPath(path) || SvgLoader::isSvgPath(path)
        || isViewportSizedExtra(suffix) || suffix == QLatin1String("hdr")
        || suffix == QLatin1String("pic") || suffix == QLatin1String("exr")) {
        return;
    }
    // 主线程只做一次本地文件快照和配置读取。文件头、瓦片资格与像素门限
    // 在同一后台任务里判定，避免窗口出现前和解码前重复建 QImageReader。
    const bool tileStore = Config::instance().tileStore();
    Slot slot;
    slot.path = canonical;
    slot.matchKey = bootMatchKey(canonical);
    slot.source = ImageSourceStamp::read(fi);
    slot.opt = optionsFromConfig();
    slot.started = true;

    quint64 token;
    {
        QMutexLocker lock(&g_mutex);
        token = ++g_token;
        g_slot = slot;
        g_done.wakeAll();   // 被替换的等待者应立即退出，不能取走新任务
    }
    DecodeService::instance().submit(DecodeService::Lane::InteractiveFast,
                                     [slot, suffix, tileStore, token]() {
        QImage image;
        if (!tileStore || !tileOpenOwnsPath(slot.path, suffix, slot.opt))
            image = decodeAndPrepare(slot.path, slot.opt);
        QMutexLocker lock(&g_mutex);
        if (token != g_token)
            return;
        g_slot.image = std::move(image);
        g_slot.finished = true;
        g_done.wakeAll();
    });
}

bool take(const QString &path, QImage *out)
{
    Slot slot;
    {
        QMutexLocker lock(&g_mutex);
        if (!g_slot.started)
            return false;
        if (!slotMatchesPath(g_slot, path)) {
            clearLocked();   // GUI 已换图
            return false;
        }
        if (!g_slot.finished)
            return false;   // 留给 worker 的 takeBlocking 合流
        slot = takeSlotLocked();
    }
    return consume(std::move(slot), optionsFromConfig(), out);
}

bool takeBlocking(const QString &path, QImage *out, int timeoutMs,
                  const Options &expected)
{
    Slot slot;
    {
        QMutexLocker lock(&g_mutex);
        if (!g_slot.started || !slotMatchesPath(g_slot, path))
            return false;   // 旧 worker 无权取消其它图片的预加载
        const quint64 token = g_token;
        const QDeadlineTimer deadline(qMax(0, timeoutMs));
        while (token == g_token && !g_slot.finished && !deadline.hasExpired())
            g_done.wait(&g_mutex, deadline);
        if (token != g_token)
            return false;   // 期间被替换或消费，即使文件同名也不能清掉新槽
        slot = takeSlotLocked();   // 未完成则为超时，晚到的帧自动作废
    }
    return consume(std::move(slot), expected, out);
}

bool takeBlocking(const QString &path, QImage *out, int timeoutMs)
{
    return takeBlocking(path, out, timeoutMs, optionsFromConfig());
}

void forget(const QString &path)
{
    QMutexLocker lock(&g_mutex);
    if (!g_slot.started) {
        return;   // 未启动场景：零文件系统调用
    }
    if (slotMatchesPath(g_slot, path)) {
        clearLocked();
    }
}

void reset()
{
    QMutexLocker lock(&g_mutex);
    clearLocked();
}

} // namespace BootPreloader
