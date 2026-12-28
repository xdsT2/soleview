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
    // 扩展页（派单 2026-11-20）：首版只有「360° 全景查看器」一个可选组件。
    // 左侧组件名与用途，右侧状态 + 当前可用操作；组件状态只认文件事实
    // （与安装向导勾选安装共用），因此两条安装路径不会各说各话。
    QWidget *sec = beginSection(page, tr("可选组件"));
    SettingsDialog::SettingRowParts row = addSettingRow(
        sec, tr("360° 全景查看器"),
        tr("将等距柱状全景图渲染为可拖动的球形视图，独立运行。"));
    m_extRow = row.row;

    // 状态与进度竖排成一列，动作按钮单独一列：整页控件列宽度按 sizeHint 统一，
    // 横排三个控件会把文字列压成窄条（实测 503px 控件列 vs 91px 文字列）。
    auto *statusBox = new QWidget(row.row);
    statusBox->setObjectName(QStringLiteral("extStatusBox"));
    // 进度条平时隐藏，但控件列宽是建页时按 sizeHint 定死的：这里留最小宽度，
    // 保证「安装中」进度条出现时不会把文字列再挤一次（布局不跳）。
    statusBox->setMinimumWidth(100);
    auto *sv = new QVBoxLayout(statusBox);
    sv->setContentsMargins(0, 0, 0, 0);
    sv->setSpacing(4);

    m_extStatus = new QLabel(statusBox);
    m_extStatus->setObjectName(QStringLiteral("rowTag"));
    m_extStatus->setWordWrap(false);
    m_extStatus->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    sv->addWidget(m_extStatus, 0, Qt::AlignRight);

    m_extProgress = new QProgressBar(statusBox);
    m_extProgress->setRange(0, 100);
    m_extProgress->setValue(0);
    m_extProgress->setTextVisible(false);
    m_extProgress->setFixedWidth(96);
    m_extProgress->setFixedHeight(6);
    m_extProgress->setAccessibleName(tr("组件下载进度"));
    sv->addWidget(m_extProgress, 0, Qt::AlignRight);

    row.controls->addWidget(statusBox, 0, Qt::AlignVCenter);

    m_extAction = addButton(row.row, tr("安装"));
    m_extAction->setAccessibleName(tr("360° 全景查看器：安装"));
    row.controls->addWidget(m_extAction, 0, Qt::AlignVCenter);
    connect(m_extAction, &QPushButton::clicked, this, &SettingsDialog::onExtensionsAction);

    row.row->setToolTip(tr("支持本地 360°×180° 等距柱状 JPG。带 GPano 标记时可从主窗口进入；"
                           "2:1 图片还可通过右键菜单尝试打开。"));

    // —— 第二张卡片：实况照片扩展（B1 / Issue #12）——
    // 与上一张同构：左侧名称与用途，右侧状态 + 进度竖排、动作按钮单列；
    // 两个组件的状态都只认文件事实，卡片之间互不影响（可以只装其中一个）。
    SettingsDialog::SettingRowParts liveRow = addSettingRow(
        sec, tr("实况照片扩展（Live / Motion Photo）"),
        tr("播放 iPhone / Android 实况动态片段，支持逐帧选存和无损导出。"));
    m_liveExtRow = liveRow.row;

    auto *liveStatusBox = new QWidget(liveRow.row);
    liveStatusBox->setObjectName(QStringLiteral("extStatusBox"));
    liveStatusBox->setMinimumWidth(100);
    auto *lsv = new QVBoxLayout(liveStatusBox);
    lsv->setContentsMargins(0, 0, 0, 0);
    lsv->setSpacing(4);

    m_liveExtStatus = new QLabel(liveStatusBox);
    m_liveExtStatus->setObjectName(QStringLiteral("rowTag"));
    m_liveExtStatus->setWordWrap(false);
    m_liveExtStatus->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    lsv->addWidget(m_liveExtStatus, 0, Qt::AlignRight);

    m_liveExtProgress = new QProgressBar(liveStatusBox);
    m_liveExtProgress->setRange(0, 100);
    m_liveExtProgress->setValue(0);
    m_liveExtProgress->setTextVisible(false);
    m_liveExtProgress->setFixedWidth(96);
    m_liveExtProgress->setFixedHeight(6);
    m_liveExtProgress->setAccessibleName(tr("实况组件下载进度"));
    lsv->addWidget(m_liveExtProgress, 0, Qt::AlignRight);

    liveRow.controls->addWidget(liveStatusBox, 0, Qt::AlignVCenter);

    m_liveExtAction = addButton(liveRow.row, tr("安装"));
    m_liveExtAction->setAccessibleName(tr("实况照片扩展：安装"));
    liveRow.controls->addWidget(m_liveExtAction, 0, Qt::AlignVCenter);
    connect(m_liveExtAction, &QPushButton::clicked, this,
            &SettingsDialog::onLiveExtensionsAction);

    liveRow.row->setToolTip(tr("支持 Android Motion Photo 和 Apple 实况照片。"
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

    refreshExtensionsPage();
    refreshLiveExtensionRow();

    // 安装/取消/卸载/失败都从组件管理器广播，页面开着时即时刷新。
    auto &mgr = PanoExt::Manager::instance();
    connect(&mgr, &PanoExt::Manager::changed, this,
            [this]() { refreshExtensionsPage(); });
    connect(&mgr, &PanoExt::Manager::progressChanged, this,
            [this](int) { refreshExtensionsPage(); });

    auto &liveMgr = LivePhotoExt::Manager::instance();
    connect(&liveMgr, &LivePhotoExt::Manager::changed, this,
            [this]() { refreshLiveExtensionRow(); });
    connect(&liveMgr, &LivePhotoExt::Manager::progressChanged, this,
            [this](int) { refreshLiveExtensionRow(); });

    applyPageRhythm(page);
}

void SettingsDialog::refreshExtensionsPage()
{
    if (!m_extStatus || !m_extAction || !m_extProgress) {
        return;   // 页面还没建（懒构建）
    }
    const PanoExt::Status st = PanoExt::Manager::instance().status();
    QString stateText;
    const char *color = UiStyle::fluent::desc();
    QString actionText = tr("安装");
    bool actionEnabled = true;

    switch (st.state) {
    case PanoExt::State::Installing:
        // 还没收到第一段数据（percent=0）时说的是「连接中」，不是「安装中 0%」——
        // 后者看着像卡住了。
        stateText = st.percent > 0 ? tr("安装中 %1%").arg(st.percent)
                                   : tr("正在连接下载源");
        actionText = tr("取消");
        color = UiStyle::fluent::statusWarn();
        m_extProgress->setVisible(true);
        m_extProgress->setValue(st.percent);
        break;
    case PanoExt::State::Installed:
        stateText = st.compatible ? tr("已安装 %1").arg(st.version)
                                  : tr("已安装 %1（版本不兼容）").arg(st.version);
        actionText = tr("卸载");
        color = st.compatible ? UiStyle::fluent::statusOk() : UiStyle::fluent::statusWarn();
        m_extProgress->setVisible(false);
        break;
    case PanoExt::State::Failed:
        stateText = tr("安装失败");
        actionText = tr("重试");
        color = UiStyle::Danger;
        actionEnabled = true;
        m_extProgress->setVisible(false);
        break;
    case PanoExt::State::NotInstalled:
    default:
        stateText = tr("未安装");
        actionText = tr("安装");
        color = UiStyle::fluent::desc();
        m_extProgress->setVisible(false);
        break;
    }

    if (!m_extProgress->isVisible() && st.state == PanoExt::State::Installing)
        m_extProgress->setVisible(true);   // 兜底：安装中必须看得到进度

    m_extStatus->setText(QStringLiteral("\u25CF  ") + stateText);
    m_extStatus->setStyleSheet(
        QStringLiteral("color:%1;font-size:12px;font-weight:500;")
            .arg(QLatin1String(color)));
    m_extStatus->setToolTip(st.state == PanoExt::State::Failed ? st.error : stateText);
    m_extAction->setText(actionText);
    m_extAction->setEnabled(actionEnabled);
    m_extLastStatusText = stateText;

    m_extAction->setProperty("extensionUninstall", st.state == PanoExt::State::Installed);
    m_extAction->setProperty("extensionInstall", st.state == PanoExt::State::NotInstalled);
    m_extAction->style()->unpolish(m_extAction);
    m_extAction->style()->polish(m_extAction);
    if (st.state == PanoExt::State::Failed)
        m_extRow->setToolTip(st.error);
}

// 实况卡片刷新：与全景卡片同一套状态语义（只认文件事实），但文案与操作各自独立。
void SettingsDialog::refreshLiveExtensionRow()
{
    if (!m_liveExtStatus || !m_liveExtAction || !m_liveExtProgress) {
        return;   // 页面还没建（懒构建）
    }
    const LivePhotoExt::Status st = LivePhotoExt::Manager::instance().status();
    QString stateText;
    const char *color = UiStyle::fluent::desc();
    QString actionText = tr("安装");

    switch (st.state) {
    case LivePhotoExt::State::Installing:
        stateText = st.percent > 0 ? tr("安装中 %1%").arg(st.percent)
                                   : tr("正在连接下载源");
        actionText = tr("取消");
        color = UiStyle::fluent::statusWarn();
        m_liveExtProgress->setVisible(true);
        m_liveExtProgress->setValue(st.percent);
        break;
    case LivePhotoExt::State::Installed:
        stateText = st.compatible ? tr("已安装 %1").arg(st.version)
                                  : tr("已安装 %1（版本不兼容）").arg(st.version);
        actionText = tr("卸载");
        color = st.compatible ? UiStyle::fluent::statusOk() : UiStyle::fluent::statusWarn();
        m_liveExtProgress->setVisible(false);
        break;
    case LivePhotoExt::State::Failed:
        stateText = tr("安装失败");
        actionText = tr("重试");
        color = UiStyle::Danger;
        m_liveExtProgress->setVisible(false);
        break;
    case LivePhotoExt::State::NotInstalled:
    default:
        stateText = tr("未安装");
        actionText = tr("安装");
        color = UiStyle::fluent::desc();
        m_liveExtProgress->setVisible(false);
        break;
    }
    if (!m_liveExtProgress->isVisible() && st.state == LivePhotoExt::State::Installing)
        m_liveExtProgress->setVisible(true);

    m_liveExtStatus->setText(QStringLiteral("\u25CF  ") + stateText);
    m_liveExtStatus->setStyleSheet(
        QStringLiteral("color:%1;font-size:12px;font-weight:500;")
            .arg(QLatin1String(color)));
    m_liveExtStatus->setToolTip(st.state == LivePhotoExt::State::Failed ? st.error : stateText);
    m_liveExtAction->setText(actionText);
    m_liveExtAction->setEnabled(true);
    m_liveExtLastStatusText = stateText;

    m_liveExtAction->setProperty("extensionUninstall", st.state == LivePhotoExt::State::Installed);
    m_liveExtAction->setProperty("extensionInstall", st.state == LivePhotoExt::State::NotInstalled);
    m_liveExtAction->style()->unpolish(m_liveExtAction);
    m_liveExtAction->style()->polish(m_liveExtAction);
    if (st.state == LivePhotoExt::State::Failed)
        m_liveExtRow->setToolTip(st.error);
}

void SettingsDialog::onLiveExtensionsAction()
{
    auto &mgr = LivePhotoExt::Manager::instance();
    const LivePhotoExt::Status st = mgr.status();
    switch (st.state) {
    case LivePhotoExt::State::Installing:
        mgr.cancelInstall();
        return;
    case LivePhotoExt::State::Installed: {
        QString error;
        if (!mgr.uninstall(&error))
            showSettingsToast(error, false);
        else
            showSettingsToast(tr("已卸载实况照片扩展"), true);
        return;
    }
    case LivePhotoExt::State::Failed:
    case LivePhotoExt::State::NotInstalled:
    default:
        mgr.startInstall();
        refreshLiveExtensionRow();
        return;
    }
}

void SettingsDialog::onExtensionsAction()
{    auto &mgr = PanoExt::Manager::instance();
    const PanoExt::Status st = mgr.status();
    switch (st.state) {
    case PanoExt::State::Installing:
        mgr.cancelInstall();
        return;
    case PanoExt::State::Installed: {
        QString error;
        if (!mgr.uninstall(&error))
            showSettingsToast(error, false);
        else
            showSettingsToast(tr("已卸载 360° 全景查看器"), true);
        return;
    }
    case PanoExt::State::Failed:
    case PanoExt::State::NotInstalled:
    default:
        mgr.startInstall();
        refreshExtensionsPage();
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
    QWidget *focusRow = (panoMissing || !liveMissing) ? m_extRow : m_liveExtRow;
    QPushButton *focusAction = (panoMissing || !liveMissing) ? m_extAction : m_liveExtAction;
    if (!focusRow) {
        focusRow = m_extRow;
        focusAction = m_extAction;
    }
    if (focusRow) {
        focusRow->setFocusPolicy(Qt::StrongFocus);
        if (auto *scroll = qobject_cast<QScrollArea *>(m_pages.at(idx)->parentWidget()))
            scroll->ensureWidgetVisible(focusRow, 0, 24);
        focusRow->setFocus(Qt::OtherFocusReason);
    }
    if (focusAction)
        focusAction->setFocus(Qt::OtherFocusReason);
    if (panoMissing)
        showSettingsToast(tr("360° 全景查看器尚未安装：点右侧「安装」后即可用原图打开"), false);
    else if (liveMissing)
        showSettingsToast(tr("实况照片扩展尚未安装：点右侧「安装」后即可播放与逐帧选存"), false);
}
