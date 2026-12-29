#include "ImageCache.h"

#include "ArchiveStore.h"
#include "Config.h"
#include "PathNormalize.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>

namespace {

bool checkLocalSource(const QString &path)
{
    // 网络共享在 GUI 线程不能同步查文件，归档条目也没有独立的修改时间。
    // 两者由目录监听和显式失效通知更新。
    return !PathNormalize::isUncPath(path) && !ArchiveStore::isEntryPath(path);
}

} // namespace

void ImageCache::setFullCacheLimit(int mb)
{
    // 与 Config::cacheSizeMb() 同一夹取口径（64..4096）：设置页数值框、命令行
    // 与验收探针都走这里，越界值按边界生效，运行态不会出现第三套范围（批次04 #22）。
    m_limitMb = qBound(64, mb, 4096);
    m_fullCache.setMaxCost(qint64(m_limitMb) * 1024 * 1024);
    // #78：setMaxCost 会在内部静默淘汰条目（缩小上限时尤其明显），必须回填，
    // 否则账本停在旧高位、下一次 reserve 误判预算不足。
    syncLedgerCacheBytes();
    probeLog(QStringLiteral("cache_limit mb=%1 used=%2 limit_bytes=%3")
                 .arg(m_limitMb)
                 .arg(m_fullCache.totalCost())
                 .arg(qint64(m_limitMb) * 1024 * 1024));
}

void ImageCache::probeLog(const QString &line) const
{
    if (!qEnvironmentVariableIsSet("SOLEVIEW_IMAGEPROC_PROBE")
        && !qEnvironmentVariableIsSet("QUIKVIEW_IMAGEPROC_PROBE")) {
        return;
    }
    QFile f(QStringLiteral("Temp/imageproc-live-probe.txt"));
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        return;
    }
    f.write(QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss.zzz"))
                .toUtf8());
    f.write(" ");
    f.write(line.toUtf8());
    f.write("\n");
}

// #78：主帧缓存字节的唯一回填点。集中到一处，避免「清空但忘了回填」再次发生
// （clear()/clearFull() 曾长期漏回填，账本停在旧高位，见 #78）。
void ImageCache::syncLedgerCacheBytes()
{
    DecodeService::instance().ledger().setMainCacheBytes(m_fullCache.totalCost());
}

QImage ImageCache::cachedFull(const QString &path, HdrFrame *hdr) const
{
    if (hdr)
        *hdr = {};
    const auto *frame = m_fullCache.object(path);
    if (!frame || frame->imageIcc != Config::instance().imageIcc()
        || frame->hdrTonemap != Config::instance().hdrTonemap())
        return {};
    if (checkLocalSource(path)
        && !frame->source.matches(ImageSourceStamp::read(QFileInfo(path))))
        return {};
    if (hdr)
        *hdr = frame->hdr;
    return frame->image;
}

bool ImageCache::cacheFresh(const QString &path) const
{
    return !cachedFull(path).isNull();
}

void ImageCache::insertFull(const QString &path, const QImage &img, const HdrFrame &hdr)
{
    const auto source = checkLocalSource(path) ? ImageSourceStamp::read(QFileInfo(path))
                                               : ImageSourceStamp{};
    const auto &config = Config::instance();
    auto *entry = new CachedFrame{img, source, config.imageIcc(), config.hdrTonemap(), hdr};
    const qint64 cost = img.sizeInBytes() + hdr.linear.sizeInBytes() + hdr.sample.pixels.sizeInBytes();
    m_fullCache.insert(path, entry, cost);
    syncLedgerCacheBytes();
    probeLog(QStringLiteral("cache_insert file=%1 bytes=%2 used=%3 limit_mb=%4")
                 .arg(QFileInfo(path).fileName())
                 .arg(cost)
                 .arg(m_fullCache.totalCost())
                 .arg(m_limitMb));
}

void ImageCache::removeFullEntry(const QString &path)
{
    m_fullCache.remove(path);
    syncLedgerCacheBytes();
}

qint64 ImageCache::evictForBudget(qint64 needBytes)
{
    if (needBytes <= 0)
        return 0;
    const qint64 before = m_fullCache.totalCost();
    const auto keys = m_fullCache.keys();
    for (const auto &key : keys) {
        if (before - m_fullCache.totalCost() >= needBytes)
            break;
        if (key != m_lastRequestedPath)
            m_fullCache.remove(key);
    }
    const qint64 freed = before - m_fullCache.totalCost();
    if (freed > 0) {
        syncLedgerCacheBytes();
        probeLog(QStringLiteral("budget_evict freed=%1 used=%2")
                     .arg(freed).arg(m_fullCache.totalCost()));
    }
    return freed;
}
