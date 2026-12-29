#include "SettingsDialog.h"
#include "LanguageRuntime.h"
#include "PillToggle.h"
#include "UpdateChecker.h"
#include "SettingsMetrics.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace {
void populateLanguageCombo(QComboBox *combo)
{
    combo->addItem(QObject::tr("跟随系统"), QStringLiteral("system"));
    combo->addItem(QStringLiteral("中文(简体)"), QStringLiteral("zh_CN"));
    combo->addItem(QStringLiteral("中文(繁體)"), QStringLiteral("zh_TW"));
    combo->addItem(QStringLiteral("English"), QStringLiteral("en_US"));
    combo->addItem(QStringLiteral("日本語"), QStringLiteral("ja_JP"));
    combo->addItem(QStringLiteral("한국어"), QStringLiteral("ko_KR"));
    combo->addItem(QStringLiteral("Français"), QStringLiteral("fr_FR"));
    combo->addItem(QStringLiteral("Deutsch"), QStringLiteral("de_DE"));
    combo->addItem(QStringLiteral("Español"), QStringLiteral("es_ES"));
    combo->addItem(QStringLiteral("Русский"), QStringLiteral("ru_RU"));
    // 批次23 验收钩子：SOLEVIEW_TEST_LANG_EXTRA=1（兼容 QUIKVIEW_TEST_LANG_EXTRA=1）
    if (!qEnvironmentVariableIsEmpty("SOLEVIEW_TEST_LANG_EXTRA")
        || !qEnvironmentVariableIsEmpty("QUIKVIEW_TEST_LANG_EXTRA"))
        combo->addItem(QStringLiteral("Italiano"), QStringLiteral("it_IT"));
}

} // namespace

void SettingsDialog::buildGeneralPage(QWidget *page)
{
    // 九页重组（2026-11-21）：只改页面归属，不改配置键、默认值、正反开关语义与
    // 生效时机。原「一般」页保留窗口与应用级行为，吸收杂项页的「按图调窗 /
    // 禁用屏保」、语言整页与设置备份。
    // 页级「恢复本页默认」：这几项是页专属控件，不在绑定表里，单独登记。
    registerPageKey(QStringLiteral("language"));
    registerPageKey(QStringLiteral("etc/image_editor"));
    QWidget *sec = beginSection(page, tr("窗口行为"));
    // 「图像编辑器」一行的控件列要单独放宽：输入框 + 浏览… + 预设 三个控件
    // 在 154/160 的统一控件列里放不下（英文下按钮文字会被截成 "owse"）。
    QWidget *editorControls = nullptr;
    addSwitchRow(sec, tr("不允许多个实例"), tr("重启 SoleView 后生效"),
                 "allow_multiple_instances", true, true);
    auto *alwaysOnTop = addSwitchRow(sec, tr("总在最前 (Ctrl+A)"),
                                     tr("始终将看图窗口浮于其他应用之上"),
                                     "always_on_top", false, false);
    m_liveChecks.append({ alwaysOnTop, "always_on_top", false, false });
    auto *fitWin = addSwitchRow(sec, tr("根据图片大小调节窗口大小"),
                                tr("切换不同尺寸图片时自动贴合画面比例"),
                                "etc/fit_window_to_image", false, false);
    m_liveChecks.append({ fitWin, "etc/fit_window_to_image", false, false });
    auto *noSaver = addSwitchRow(sec, tr("运行 SoleView 时禁用 Windows 屏幕保护程序"),
                                 tr("退出 SoleView 后恢复系统屏保设置"),
                                 "etc/disable_screensaver", false, false);
    m_liveChecks.append({ noSaver, "etc/disable_screensaver", false, false });

    // —— 启动（2026-11-21 启动恢复单）——
    // 无文件参数启动时是否打开上次查看的图片。默认关闭：全新配置与缺少此键的
    // 旧配置都按关闭处理，无参启动进欢迎页。与「记住浏览过的文件夹」
    // （remember_browsed_folders，记目录）和窗口几何（config/win_*）各自独立，
    // 互不推导；切换即写盘，下次无参启动按本次取值执行。
    sec = beginSection(page, tr("启动"));
    addSwitchRow(sec, tr("启动时恢复上次查看的图片"),
                 tr("通过文件直接启动时，以选中的文件为准；下次启动生效"),
                 "restore_last_file", false, false);

    sec = beginSection(page, tr("操作反馈与外部工具"));
    auto *deleteConfirm = addSwitchRow(sec, tr("删除文件时确认"), QString(),
                                       "delete_confirm", false, true);
    auto *notifyCorner = addSwitchRow(sec, tr("在边角显示通知信息，而非中心"), QString(),
                                      "notify_corner", false, true);
    // 通知位置有可下发的运行态（Toast 的角位）：切换点立刻换位并弹一条示例，
    // 会话内可见；另外两项同样是消费即读，一起登记保证「切换即写盘」。
    m_liveChecks.append({ deleteConfirm, "delete_confirm", false, false });
    m_liveChecks.append({ notifyCorner, "notify_corner", false, false });
    addSwitchRow(sec, tr("灰度打印"), tr("仅影响打印输出，预览保持彩色"),
                 "print/grayscale", false, false);

    // 图像编辑器：原杂项页「常用路径」组里唯一仍留在这里的路径项——它是
    // 「编辑」动作的目标程序，属应用级设置；两个图片文件夹归「浏览」。
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("图像编辑器程序路径"), tr("留空时使用系统默认程序"));
        m_editorPath = new QLineEdit(parts.row);
        m_editorPath->setFixedHeight(SettingsMetrics::kGenCtrlH);
        m_editorPath->setFixedWidth(200);
        m_editorPath->setAccessibleName(tr("图像编辑器程序路径"));
        parts.controls->addWidget(m_editorPath, 0, Qt::AlignVCenter);
        editorControls =
            parts.row->findChild<QWidget *>(QStringLiteral("rowControls"));
        auto *btnBrowse = addButton(nullptr, tr("浏览…"));
        auto *btnPreset = addButton(nullptr, tr("预设"));
        parts.controls->addWidget(btnBrowse, 0, Qt::AlignVCenter);
        parts.controls->addWidget(btnPreset, 0, Qt::AlignVCenter);
        connect(btnBrowse, &QPushButton::clicked, this, [this]() {
            const QString f = QFileDialog::getOpenFileName(
                this, tr("选择图像编辑器"), m_editorPath->text(),
                tr("程序 (*.exe);;所有文件 (*)"));
            if (!f.isEmpty()) {
                m_editorPath->setText(f);
                applyInstantValue(QStringLiteral("etc/image_editor"), f);
            }
        });
        connect(btnPreset, &QPushButton::clicked, this, [this]() {
            const QString preset = QStringLiteral("C:/Windows/System32/mspaint.exe");
            m_editorPath->setText(preset);
            applyInstantValue(QStringLiteral("etc/image_editor"), preset);
        });
    }

    // —— 检查更新 ——
    // 手动检查不受频控，自动检查默认开，启动 5s 后按上次结果判断。
    sec = beginSection(page, tr("检查更新"));
    {
        const QString ver = QCoreApplication::applicationVersion();
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("手动检查更新"),
            ver.isEmpty() ? tr("立即连接发布源检查更新") : tr("当前版本 v%1").arg(ver));
        m_checkUpdateBtn = addButton(parts.row, tr("检查更新"));
        m_checkUpdateBtn->setObjectName(QStringLiteral("checkUpdates"));
        parts.controls->addWidget(m_checkUpdateBtn, 0, Qt::AlignVCenter);
    }
    addSwitchRow(sec, tr("启动时检查更新"), tr("检查成功后间隔 24 小时，失败后间隔 1 小时"),
                 "check_updates", false, true);
    addSwitchRow(sec, tr("接收预发布更新"), tr("开启后只检查预发布版，测试功能可能不稳定"),
                 "prerelease_updates", false, false);
    addUpdateList(sec);

    // —— 界面语言（原「语言」整页并入）——
    // 批次23 #87：改前下拉只更新待保存计数、写盘在 onAccepted()，界面要重启才变
    // （SET-01 台账记的「写配置通、加载断」假开关）。改后选择即装载 .qm、全窗口
    // 重译并立刻写 config/language，行内状态行给出「已切换 / 缺 .qm 已回退」。
    sec = beginSection(page, tr("界面语言"));
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("界面语言"),
            tr("选择后立即切换界面语言并写入配置"));
        pageDescToRowTip(parts.row,
                     tr("选择后立即生效，无需保存；缺少对应 .qm 时保持当前语言并当场说明"));
        m_language = makePopupCombo(parts.row);
        populateLanguageCombo(m_language);
        m_language->setCursor(Qt::PointingHandCursor);
        m_language->setFixedHeight(SettingsMetrics::kComboH);
        m_language->setFixedWidth(SettingsMetrics::kPageCtlW);
        m_language->setAccessibleName(tr("界面语言"));
        parts.controls->addWidget(m_language, 0, Qt::AlignVCenter);
        // 「通用」页在构造函数里直接 build（不走 ensurePageBuilt 的 connectPageWidgets），
        // 所以语言下拉必须在这里就地连接，否则选中事件根本没人接（改前「假开关」）。
        connect(m_language, &QComboBox::currentIndexChanged, this, [this]() {
            applyLanguageSelection();
        });
        m_langStatus = addHint(sec, QString());
    }
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("打开语言文件夹"), tr("从 translations 目录加载 .qm 语言文件"));
        pageDescToRowTip(parts.row, tr("从 translations 目录加载 .qm 语言文件"));
        auto *btn = addButton(nullptr, tr("打开文件夹"));
        btn->setObjectName(QStringLiteral("langFolderBtn"));
        parts.controls->addWidget(btn, 0, Qt::AlignVCenter);
        m_langFolderStatus =
            addHint(sec, tr("点击后先创建程序目录下的 translations，再交给系统文件管理器打开。"));
        connect(btn, &QPushButton::clicked, this, [this, btn]() {
            btn->setEnabled(false);
            if (m_langFolderStatus) {
                m_langFolderStatus->setText(
                    tr("正在创建目录并请求系统打开：%1…")
                        .arg(QDir::toNativeSeparators(LangRuntime::translationsDir())));
            }
            // openUrl / mkpath 都是同步调用：先让「进行中」一帧真的画出来，
            // 再走真实调用与成功 / 失败 / 已存在三态。
            QTimer::singleShot(0, this, [this, btn]() { openLanguageFolderNow(btn); });
        });
    }
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("下载更多语言"),
            tr("在默认浏览器打开 SoleView 发布页获取最新语言包"));
        auto *btn = addButton(nullptr, tr("下载更多语言"));
        btn->setObjectName(QStringLiteral("langDownloadBtn"));
        parts.controls->addWidget(btn, 0, Qt::AlignVCenter);
        m_langDownloadStatus = addHint(
            sec, tr("点击后在系统浏览器打开 SoleView 发布页；应用内只报告系统是否接受打开请求。"));
        connect(btn, &QPushButton::clicked, this, [this, btn]() {
            btn->setEnabled(false);
            if (m_langDownloadStatus) {
                m_langDownloadStatus->setText(
                    tr("正在请求系统打开：%1…").arg(QLatin1String(pageLanguagePageUrl())));
            }
            QTimer::singleShot(0, this, [this, btn]() { openDownloadPageNow(btn); });
        });
    }
    addHint(sec, tr("两个入口都会离开 SoleView，应用内只报告系统是否接受打开请求。"));
    refreshLanguageStatus();

    // —— 设置导出 / 导入（需求池 H1-3）——
    sec = beginSection(page, pageSetioTr("设置备份"));
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, pageSetioTr("导出设置"),
            pageSetioTr("把当前设置写入 .ini，便于备份或换机"));
        m_btnExportSettings = addButton(nullptr, pageSetioTr("导出设置"));
        parts.controls->addWidget(m_btnExportSettings, 0, Qt::AlignVCenter);
        connect(m_btnExportSettings, &QPushButton::clicked,
                this, &SettingsDialog::onExportSettings);
    }
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, pageSetioTr("导入设置"),
            pageSetioTr("从 .ini 文件恢复设置，重启 SoleView 后生效"));
        m_btnImportSettings = addButton(nullptr, pageSetioTr("导入设置"));
        parts.controls->addWidget(m_btnImportSettings, 0, Qt::AlignVCenter);
        connect(m_btnImportSettings, &QPushButton::clicked,
                this, &SettingsDialog::onImportSettings);
    }

    // —— v2 母版：只改视觉，不动任何业务 ——
    m_checkUpdateBtn->setFixedHeight(SettingsMetrics::kGenCtrlH);
    m_checkUpdateBtn->setProperty("fluent", QStringLiteral("v2"));
    for (QCheckBox *cb : page->findChildren<QCheckBox *>())
        cb->setProperty("fluent", QStringLiteral("v2"));
    const char *marks[] = { "setGroup", "rowLine", "settingRow", "rowLabel",
                            "rowDesc", "sectionTitle", "setNote" };
    for (const char *name : marks) {
        for (QWidget *w : page->findChildren<QWidget *>(QLatin1String(name)))
            w->setProperty("fluent", QStringLiteral("v2"));
    }
    applyPageRhythm(page, SettingsMetrics::kGenFirstGap, SettingsMetrics::kGenGroupGap, SettingsMetrics::kGenRowH, SettingsMetrics::kPageCtlW);
    // 统一节奏把每行控件列都固定到 160；编辑器路径这一行按自身 sizeHint 放宽，
    // 避免英文「Browse… / Preset」被截断（其余行不受影响）。
    if (editorControls)
        editorControls->setFixedWidth(qMax(editorControls->sizeHint().width(), SettingsMetrics::kPageCtlW));
}

void SettingsDialog::addUpdateList(QWidget *section)
{
    auto &checker = UpdateChecker::instance();
    const QString placeholder = tr("选择版本号可查看发布说明");
    const auto row = addSettingRow(section, tr("近期正式版"), placeholder);
    auto *list = addButton(row.row, tr("查看列表"));
    list->setObjectName(QStringLiteral("listUpdates"));
    list->setFixedHeight(SettingsMetrics::kGenCtrlH);
    list->setProperty("fluent", QStringLiteral("v2"));
    row.controls->addWidget(list, 0, Qt::AlignVCenter);
    row.desc->setProperty("releaseList", true);
    row.desc->setTextFormat(Qt::RichText);
    row.desc->setTextInteractionFlags(Qt::TextBrowserInteraction);
    row.desc->setOpenExternalLinks(true);
    addHint(section, tr("关闭预发布更新后只检查正式版，不会自动降级。要回退，请先备份设置，再手动安装正式版。"));

    const auto resetList = [this, row, list, placeholder](bool prerelease) {
        row.label->setText(prerelease ? tr("近期预发布版") : tr("近期正式版"));
        row.desc->setText(placeholder);
        list->setText(tr("查看列表"));
    };
    resetList(checker.isPrerelease());
    connect(&checker, &UpdateChecker::channelChanged, this, resetList);
    connect(m_checkUpdateBtn, &QPushButton::clicked, this, [&checker]() {
        checker.check(UpdateChecker::Mode::Manual);
    });
    connect(list, &QPushButton::clicked, this, [&checker]() {
        checker.check(UpdateChecker::Mode::List);
    });
    // 自动检查在途时仍允许手动接管。查看发布说明与更新通知互相独立。
    list->setEnabled(!checker.isChecking());
    connect(&checker, &UpdateChecker::started, this, [this, list, row](UpdateChecker::Mode mode) {
        list->setEnabled(false);
        m_checkUpdateBtn->setEnabled(mode == UpdateChecker::Mode::Automatic);
        if (mode == UpdateChecker::Mode::List) {
            row.desc->setText(tr("正在获取版本列表…"));
        } else if (mode == UpdateChecker::Mode::Manual) {
            m_checkUpdateBtn->setText(tr("检查中…"));
        }
    });
    connect(&checker, &UpdateChecker::finished, this, [this, list]() {
        m_checkUpdateBtn->setEnabled(true);
        m_checkUpdateBtn->setText(tr("检查更新"));
        list->setEnabled(true);
    });
    connect(&checker, &UpdateChecker::listReady, this, [this, row, list](const UpdateSource::ReleaseList &result) {
        list->setText(tr("刷新列表"));
        if (!result.valid) {
            row.desc->setText(tr("暂时无法获取版本列表，请稍后重试"));
            return;
        }
        QStringList links;
        for (const auto &release : result.items) {
            const auto tag = release.tag.toHtmlEscaped();
            links << (release.page.isEmpty() ? tag : QStringLiteral("<a href=\"%1\">%2</a>")
                      .arg(release.page.toHtmlEscaped(), tag));
            if (links.size() == 6)
                break;
        }
        row.desc->setText(links.isEmpty() ? tr("此通道暂无已发布的版本")
                                         : links.join(QStringLiteral(" &nbsp; ")));
    });
}
