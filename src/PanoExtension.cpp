#include "PanoExtension.h"

#include <QCoreApplication>
#include <QProcess>

namespace {

constexpr ExtPackage::Component kComponent{
    {"SOLEVIEW_PANO_SOURCE", "QUIKVIEW_PANO_SOURCE", "config/ext/pano_source", "soleview-pano"},
    "soleview-pano.exe", "pano-version.txt"
};

} // namespace

PanoExt::Manager &PanoExt::Manager::instance()
{
    static Manager m;
    return m;
}

PanoExt::Manager::Manager(QObject *parent)
    : ExtPackage::Installer(kComponent, parent)
{
}

QString PanoExt::Manager::exePath()
{
    return kComponent.exePath();
}

QString PanoExt::Manager::versionFilePath()
{
    return kComponent.versionFilePath();
}

QString PanoExt::Manager::message(Message id) const
{
    switch (id) {
    case Message::Timeout: return tr("组件下载超时，请检查网络后重试");
    case Message::MissingSource:
        return tr("组件下载源未配置。请运行安装包并勾选「360° 全景查看器」，"
                  "或在 config.ini 里配置 config/ext/pano_source 后重试。");
    case Message::NetworkShare: return tr("不支持 UNC 网络共享路径作为组件下载源");
    case Message::RequireHttps: return tr("组件下载源仅支持 HTTPS 地址");
    case Message::DownloadTooLarge: return tr("组件包超出预期大小，已取消安装");
    case Message::ConnectionHint:
        return tr("连不上下载源，检查网络或 config/ext/pano_source 里的地址");
    case Message::TimeoutHint: return tr("下载源无响应，检查网络或稍后重试");
    case Message::NotFoundHint: return tr("下载源上找不到组件包，检查文件名或目录");
    case Message::DownloadFailed: return tr("无法获取组件包：%1");
    case Message::DownloadFailedWithHint: return tr("无法获取组件包：%1（%2）");
    case Message::InvalidDownload: return tr("组件包为空或超出预期大小");
    case Message::MissingChecksum: return tr("组件包缺少校验摘要，已拒绝安装");
    case Message::CannotReadPackage: return tr("无法读取本地组件包：%1");
    case Message::InvalidPackage: return tr("本地组件包为空或超出预期大小");
    case Message::InvalidChecksum: return tr("组件包缺少可用的 SHA-256 摘要，已拒绝安装");
    case Message::ChecksumMismatch: return tr("组件包校验失败（摘要不一致），已保留原有状态");
    case Message::TempWrite: return tr("无法写入临时文件");
    case Message::TempRead: return tr("无法读取临时文件");
    case Message::InvalidZip: return tr("组件包不是有效的 zip：%1");
    case Message::MissingFiles:
        return tr("组件包内容不完整（缺少 soleview-pano.exe 或 pano-version.txt）");
    case Message::ExtractFailed: return tr("组件包解压失败：%1");
    case Message::InvalidExecutable:
        return tr("组件包里的 soleview-pano.exe 不是有效的可执行文件");
    case Message::VersionMismatch:
        return tr("组件版本 %1 与当前 SoleView %2 不兼容，已拒绝安装");
    case Message::DirectoryNotWritable:
        return tr("安装目录不可写（%1）。请把 SoleView 装到有写权限的目录，"
                  "或在安装向导里勾选该组件。");
    case Message::WriteFailed: return tr("组件写入失败（磁盘空间或权限不足）");
    case Message::ReplaceBusy: return tr("旧组件正在运行或被占用，已保留原有状态，请关闭全景窗口后重试");
    case Message::RemoveBusy: return tr("旧组件正在运行或被占用，请先关闭全景窗口再重试");
    case Message::RenameFailed: return tr("组件文件改名失败，已保留原有状态");
    case Message::UninstallBusy: return tr("组件正在运行或被占用：请先关闭所有 360° 全景窗口再卸载");
    }
    Q_UNREACHABLE();
}

bool PanoExt::Manager::launch(const QString &imagePath, const Pano::Info &view, QString *error)
{
    const Status s = status();
    if (s.state != State::Installed) {
        if (error)
            *error = tr("360° 全景查看器尚未安装");
        return false;
    }
    if (!s.compatible) {
        if (error)
            *error = tr("已安装的组件版本 %1 与当前 QuikView 不兼容，请在「设置 → 扩展」重新安装")
                         .arg(s.version);
        return false;
    }
    // 分参数传递：不带引号拼接，路径里的空格与中文由 argv 原样送达。
    const QStringList args{
        QStringLiteral("--image"), imagePath,
        QStringLiteral("--heading"), QString::number(view.heading, 'f', 3),
        QStringLiteral("--pitch"), QString::number(view.pitch, 'f', 3),
        QStringLiteral("--fov"), QString::number(view.fov, 'f', 3),
        // H1-8：曝光与主程序顶栏 HDR 浮层同一语义（平面/全景方向一致）。
        // 曝光补偿不再跨会话持久化：全景组件同样从自动曝光（0 EV）起步。
        QStringLiteral("--ev"), QString::number(0.0, 'f', 2),
    };
    if (!QProcess::startDetached(s.path, args, QCoreApplication::applicationDirPath())) {
        if (error)
            *error = tr("无法启动 360° 全景查看器（组件文件可能已被删除或阻止运行）");
        return false;
    }
    return true;
}
