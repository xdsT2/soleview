#include "SettingsDialog.h"
#include "LivePhotoExtension.h"
#include "PanoExtension.h"
#include "UiStyle.h"

#include <QDir>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

void SettingsDialog::buildExtensionsPage(QWidget *page)
{
    QWidget *sec = beginSection(page, tr("可选组件"));
    const auto pano = addSettingRow(
        sec, tr("360° 全景查看器"),
        tr("将等距柱状全景图渲染为可拖动的球形视图，独立运行。"));
    bindExtension(m_panoExtension, pano, PanoExt::Manager::instance(),
                  tr("组件下载进度"), tr("360° 全景查看器：安装"),
                  QT_TR_NOOP("已卸载 360° 全景查看器"));
    pano.row->setToolTip(tr("支持本地 360°×180° 等距柱状 JPG。带 GPano 标记时可从主窗口进入；"
                            "2:1 图片还可通过右键菜单尝试打开。"));

    const auto live = addSettingRow(
        sec, tr("实况照片扩展（Live / Motion Photo）"),
        tr("播放 iPhone / Android 实况动态片段，支持逐帧选存和无损导出。"));
    bindExtension(m_liveExtension, live, LivePhotoExt::Manager::instance(),
                  tr("实况组件下载进度"), tr("实况照片扩展：安装"),
                  QT_TR_NOOP("已卸载实况照片扩展"));
    live.row->setToolTip(tr("支持 Android Motion Photo 和 Apple 实况照片。"
                            "缺少系统解码支持时仍可导出原始动态视频。"));
    addHint(sec, tr("下载包均附带 .sha256 摘要校验。卸载仅移除组件文件，主程序和设置会保留。"));

    QWidget *info = beginSection(page, tr("组件信息与下载源"));
    const auto addLocation = [this, info](const QString &title, const QString &path) {
        const auto parts = addSettingRow(info, title, path);
        auto *readOnly = new QLabel(tr("只读"), parts.row);
        readOnly->setObjectName(QStringLiteral("rowUnit"));
        parts.controls->addWidget(readOnly, 0, Qt::AlignVCenter);
        parts.row->setToolTip(path);
    };
    addLocation(tr("全景组件位置"), QDir::toNativeSeparators(PanoExt::Manager::exePath()));
    addLocation(tr("实况组件位置"), QDir::toNativeSeparators(LivePhotoExt::Manager::exePath()));

    const QString panoSource = PanoExt::Manager::instance().sourceUrl();
    const QString liveSource = LivePhotoExt::Manager::instance().sourceUrl();
    const auto source = addSettingRow(info, tr("组件包下载源"), tr("受控发布源（支持本地文件与内网镜像）"));
    source.row->setToolTip(tr("全景：%1\n实况：%2")
        .arg(panoSource.isEmpty() ? tr("未配置") : panoSource,
             liveSource.isEmpty() ? tr("未配置") : liveSource));
    auto *sourceStatus = new QLabel(panoSource.isEmpty() && liveSource.isEmpty()
        ? tr("未配置") : tr("已配置"), source.row);
    sourceStatus->setObjectName(QStringLiteral("rowUnit"));
    source.controls->addWidget(sourceStatus, 0, Qt::AlignVCenter);

    refreshExtension(m_panoExtension);
    refreshExtension(m_liveExtension);
    applyPageRhythm(page);
}

void SettingsDialog::bindExtension(ExtensionRow &item, const SettingRowParts &parts,
                                   ExtPackage::Installer &installer, const QString &progressName,
                                   const QString &actionName, const char *uninstalled)
{
    item.row = parts.row;
    item.installer = &installer;

    // 状态与进度竖排成一列，动作按钮单独一列：整页控件列宽度按 sizeHint 统一，
    // 横排三个控件会把文字列压成窄条（实测 503px 控件列 vs 91px 文字列）。
    auto *statusBox = new QWidget(parts.row);
    statusBox->setObjectName(QStringLiteral("extStatusBox"));
    // 进度条平时隐藏，但控件列宽是建页时按 sizeHint 定死的：这里留最小宽度，
    // 保证「安装中」进度条出现时不会把文字列再挤一次（布局不跳）。
    statusBox->setMinimumWidth(100);
    auto *sv = new QVBoxLayout(statusBox);
    sv->setContentsMargins(0, 0, 0, 0);
    sv->setSpacing(4);

    item.status = new QLabel(statusBox);
    item.status->setObjectName(QStringLiteral("rowTag"));
    item.status->setWordWrap(false);
    item.status->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    sv->addWidget(item.status, 0, Qt::AlignRight);

    item.progress = new QProgressBar(statusBox);
    item.progress->setRange(0, 100);
    item.progress->setValue(0);
    item.progress->setTextVisible(false);
    item.progress->setFixedSize(96, 6);
    item.progress->setAccessibleName(progressName);
    sv->addWidget(item.progress, 0, Qt::AlignRight);

    parts.controls->addWidget(statusBox, 0, Qt::AlignVCenter);

    item.action = addButton(parts.row, tr("安装"));
    item.action->setAccessibleName(actionName);
    parts.controls->addWidget(item.action, 0, Qt::AlignVCenter);

    // item 是对话框成员，信号以行控件为接收上下文，行销毁时自动断开。
    const auto refresh = [this, &item]() { refreshExtension(item); };
    connect(&installer, &ExtPackage::Installer::changed, item.row, refresh);
    connect(&installer, &ExtPackage::Installer::progressChanged, item.row, refresh);
    connect(item.action, &QPushButton::clicked, item.row,
            [this, &item, uninstalled]() { runExtensionAction(item, uninstalled); });
}

void SettingsDialog::refreshExtension(const ExtensionRow &item)
{
    const auto st = item.installer->status();
    QString stateText;
    const char *color = UiStyle::fluent::desc();
    QString actionText = tr("安装");

    item.progress->setVisible(st.state == ExtPackage::State::Installing);
    switch (st.state) {
    case ExtPackage::State::Installing:
        // 首段数据到达前，显示连接状态。
        stateText = st.percent > 0 ? tr("安装中 %1%").arg(st.percent)
                                   : tr("正在连接下载源");
        actionText = tr("取消");
        color = UiStyle::fluent::statusWarn();
        item.progress->setValue(st.percent);
        break;
    case ExtPackage::State::Installed:
        stateText = st.compatible ? tr("已安装 %1").arg(st.version)
                                  : tr("已安装 %1（版本不兼容）").arg(st.version);
        actionText = tr("卸载");
        color = st.compatible ? UiStyle::fluent::statusOk() : UiStyle::fluent::statusWarn();
        break;
    case ExtPackage::State::Failed:
        stateText = tr("安装失败");
        actionText = tr("重试");
        color = UiStyle::Danger;
        break;
    case ExtPackage::State::NotInstalled:
    default:
        stateText = tr("未安装");
        break;
    }

    item.status->setText(QStringLiteral("\u25CF  ") + stateText);
    item.status->setStyleSheet(
        QStringLiteral("color:%1;font-size:12px;font-weight:500;")
            .arg(QLatin1String(color)));
    item.status->setToolTip(st.state == ExtPackage::State::Failed ? st.error : stateText);
    item.action->setText(actionText);
    item.action->setEnabled(true);

    item.action->setProperty("extensionUninstall", st.state == ExtPackage::State::Installed);
    item.action->setProperty("extensionInstall", st.state == ExtPackage::State::NotInstalled);
    item.action->style()->unpolish(item.action);
    item.action->style()->polish(item.action);
    if (st.state == ExtPackage::State::Failed)
        item.row->setToolTip(st.error);
}

void SettingsDialog::runExtensionAction(const ExtensionRow &item, const char *uninstalled)
{
    auto &installer = *item.installer;
    switch (installer.status().state) {
    case ExtPackage::State::Installing:
        installer.cancelInstall();
        return;
    case ExtPackage::State::Installed: {
        QString error;
        if (!installer.uninstall(&error))
            showSettingsToast(error, false);
        else
            showSettingsToast(tr(uninstalled), true);
        return;
    }
    case ExtPackage::State::Failed:
    case ExtPackage::State::NotInstalled:
        installer.startInstall();
        refreshExtension(item);
        return;
    }
}

void SettingsDialog::focusExtensionsPage()
{
    // 扩展页下标在构造期登记：2026-11-22 起「关于」排在它后面，不能再用末页。
    const int idx = m_extPageIndex;
    if (idx < 0 || idx >= m_pages.size())
        return;
    selectPage(idx);
    // 两张卡片：全景在上、实况在下。谁没装就把视口与焦点落在谁那一行，
    // 否则用户从实况入口跳过来会停在不相干的全景卡片上。
    const bool panoMissing =
        PanoExt::Manager::instance().status().state == PanoExt::State::NotInstalled;
    const bool liveMissing =
        LivePhotoExt::Manager::instance().status().state == LivePhotoExt::State::NotInstalled;
    const ExtensionRow &target = (!panoMissing && liveMissing && m_liveExtension.row)
        ? m_liveExtension : m_panoExtension;
    QWidget *focusRow = target.row;
    if (focusRow) {
        focusRow->setFocusPolicy(Qt::StrongFocus);
        if (auto *scroll = qobject_cast<QScrollArea *>(m_pages.at(idx)->parentWidget()))
            scroll->ensureWidgetVisible(focusRow, 0, 24);
        focusRow->setFocus(Qt::OtherFocusReason);
    }
    if (target.action)
        target.action->setFocus(Qt::OtherFocusReason);
    if (panoMissing)
        showSettingsToast(tr("360° 全景查看器尚未安装：点右侧「安装」后即可用原图打开"), false);
    else if (liveMissing)
        showSettingsToast(tr("实况照片扩展尚未安装：点右侧「安装」后即可播放与逐帧选存"), false);
}
