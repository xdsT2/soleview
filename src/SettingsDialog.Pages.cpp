// SettingsDialog 的页面构建实现（第3刀上：通用/浏览/主题与材质/画面信息）。
// 纯移动；共享匿名助手通过 SettingsDialog::page* 薄包装调用。

#include "PopupComboBox.h"
#include "SettingsDialog.h"
#include "SettingsDialogWidgets.h"

#include "AppMenuPreview.h"
#include "Chrome.h"
#include "CommandCatalog.h"
#include "DecodeService.h"
#include "DockLayout.h"
#include "DirectoryLoader.h"
#include "LanguageRuntime.h"
#include "PanoExtension.h"
#include "LivePhotoExtension.h"
#include "PerfBudget.h"
#include "TileStore.h"

#include "sole_config_keys.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QFileInfo>
#include <QTextStream>
#include <QToolTip>
#include <QCursor>
#include <QDateTime>
#include <QTime>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QElapsedTimer>

#include <cstdio>
#include <functional>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QMessageBox>
#include <QMouseEvent>
#include <QDrag>
#include <QMimeData>
#include <QToolButton>
#include <QPalette>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QSet>
#include <QSizePolicy>
#include <QIcon>
#include <QShowEvent>
#include <QSpinBox>
#include <QSlider>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QAbstractItemView>
#include <QFont>
#include <QStyle>
#include <QStyleHints>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>
#include <QVBoxLayout>
#include <QWidget>
#include <QWheelEvent>
#include <functional>
#include <algorithm>
#include <memory>
#include <cmath>
#include <shobjidl.h>
#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

#include "Config.h"
#include "MainWindow.h"
#include "MenuCatalog.h"
#include "MenuIcons.h"
#include "PillToggle.h"
#include "Theme.h"
#include "UpdateChecker.h"
#include "UiStyle.h"
#include "AppIcon.h"

#include <QOperatingSystemVersion>

constexpr int kInputH = 28;   // #110 原型 .ap-input 28 高
constexpr int kGenCtlW = 190;
constexpr int kGenComboW = 190;

QList<QPair<QString, QString>> lastFileOptions()
{
    return {
        { QStringLiteral("first"), QObject::tr("转到首个文件") },
        { QStringLiteral("stop"),  QObject::tr("停止") },
        { QStringLiteral("ask"),   QObject::tr("询问") },
    };
}

void SettingsDialog::buildGeneralPage(QWidget *page)
{
    // 九页重组（2026-11-21）：只改页面归属，不改配置键、默认值、正反开关语义与
    // 生效时机。原「一般」页保留窗口与应用级行为，吸收杂项页的「按图调窗 /
    // 禁用屏保」、语言整页与设置备份。
    // 页级「恢复本页默认」：这几项是页专属控件，不在绑定表里，单独登记。
    registerPageKey(QStringLiteral("language"));
    registerPageKey(QStringLiteral("bookmark/max_bookmarks"));
    registerPageKey(QStringLiteral("etc/photo_folder_1"));
    registerPageKey(QStringLiteral("etc/photo_folder_2"));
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

    // 图像编辑器：原杂项页「常用路径」组里唯一仍留在这里的路径项——它是
    // 「编辑」动作的目标程序，属应用级设置；两个图片文件夹归「浏览」。
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("图像编辑器程序路径"), tr("留空时使用系统默认程序"));
        m_editorPath = new QLineEdit(parts.row);
        m_editorPath->setFixedHeight(kInputH);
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
    // 手动检查不受频控；自动检查默认开（2026-11-12 用户定稿），启动 5s 静默查一次、24h 限频。
    sec = beginSection(page, tr("检查更新"));
    {
        const QString ver = QCoreApplication::applicationVersion();
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("手动检查更新"),
            ver.isEmpty() ? tr("点击按钮联网检查一次，不受频率限制")
                          : tr("当前版本 v%1；点击按钮联网检查一次").arg(ver));
        m_checkUpdateBtn = addButton(parts.row, tr("检查更新"));
        parts.controls->addWidget(m_checkUpdateBtn, 0, Qt::AlignVCenter);
    }
    addSwitchRow(sec, tr("启动时检查更新"), tr("重启后生效；每 24 小时最多检查一次"),
                 "check_updates", false, true);
    sec->setToolTip(tr("手动检查不受频率限制；检查更新会联网访问发布源，"
                       "失败时提示「检查失败，请检查网络」。"));
    connect(m_checkUpdateBtn, &QPushButton::clicked, this, [this]() {
        m_checkUpdateBtn->setEnabled(false);
        m_checkUpdateBtn->setText(tr("检查中…"));
        if (!UpdateChecker::instance().check(UpdateChecker::Mode::Manual)) {
            // 已有请求在飞（比如刚触发的自动检查）→ 立即恢复，不排队、不重试。
            m_checkUpdateBtn->setEnabled(true);
            m_checkUpdateBtn->setText(tr("检查更新"));
        }
    });
    connect(&UpdateChecker::instance(), &UpdateChecker::finished, this,
            [this](bool manual) {
                if (manual)
                    m_checkUpdateBtn->setEnabled(true);
                m_checkUpdateBtn->setText(tr("检查更新"));
            });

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
        pagePopulateLanguageCombo(m_language);
        m_language->setCursor(Qt::PointingHandCursor);
        m_language->setFixedHeight(pageComboH());
        m_language->setFixedWidth(kGenCtlW);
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
    m_checkUpdateBtn->setFixedHeight(pageGenCtrlH());
    m_checkUpdateBtn->setProperty("fluent", QStringLiteral("v2"));
    for (QCheckBox *cb : page->findChildren<QCheckBox *>())
        cb->setProperty("fluent", QStringLiteral("v2"));
    const char *marks[] = { "setGroup", "rowLine", "settingRow", "rowLabel",
                            "rowDesc", "sectionTitle", "setNote" };
    for (const char *name : marks) {
        for (QWidget *w : page->findChildren<QWidget *>(QLatin1String(name)))
            w->setProperty("fluent", QStringLiteral("v2"));
    }
    applyPageRhythm(page, pageGenFirstGap(), pageGenGroupGap(), pageGenRowH(), kGenCtlW);
    // 统一节奏把每行控件列都固定到 160；编辑器路径这一行按自身 sizeHint 放宽，
    // 避免英文「Browse… / Preset」被截断（其余行不受影响）。
    if (editorControls)
        editorControls->setFixedWidth(qMax(editorControls->sizeHint().width(), kGenCtlW));
}

void SettingsDialog::buildViewPage(QWidget *page)
{
    // 九页重组（2026-11-21）：翻页 / 缩放与记忆 / 图片文件夹 / 书签四组。
    // 原「浏览」页的视觉类开关（侧边箭头、浮层、帧号、缩放浮标、悬浮提示、
    // EXIF 字号）已移到「外观与显示」；这里只留翻页与定位行为。
    QWidget *sec = beginSection(page, tr("翻页"));
    // #110：三档互斥值 → 分段控制器（原型 .ap-seg）；「询问」仍在边界弹确认。
    auto *edge = addSegRow(sec, tr("到达首尾图片时执行"),
                           tr("单图目录直接停住，不弹框"),
                           "edge_action", QStringLiteral("first"),
                           { { QStringLiteral("first"), tr("转到首个") },
                             { QStringLiteral("stop"), tr("停止") },
                             { QStringLiteral("ask"), tr("询问") } });
    pageDescToRowTip(edge, tr("「询问」在翻到边界时弹确认；单图目录直接停住，不弹框"));
    sec->setToolTip(tr("「转到首个文件」在末尾继续时回绕到首个；「停止」停在当前图片；"
                       "「询问」弹确认框，确认后从另一端继续，取消留在当前图片。"));
    // 翻页效果（原「图像处理」页）：「无 / 淡入淡出 / Alpha 滑动 / 滑动」四档不变。
    // 批次05 #30：注册为即时项——下一张换页当场按新档位过渡（首图、旋转、滑块
    // 跟手预览都不算换页，见 showImage 的 pageTurn 判定）。
    auto *pageFx = addComboRow(sec, tr("翻页效果"),
                tr("仅在切换到另一张图或幻灯片切页时触发过渡"),
                "imageproc/pageturn_fx", QStringLiteral("0"),
                { { "0", tr("无") }, { "1", tr("淡入淡出") },
                  { "2", tr("Alpha 滑动") }, { "3", tr("滑动") } });
    pageDescToRowTip(pageFx, tr("只对「换到另一张图」生效：翻到下一张、缩略图跳转、幻灯片切页"));
    m_liveCombos.append({ pageFx, QStringLiteral("imageproc/pageturn_fx"),
                          tr("翻页效果"), QString() });
    // 翻页音效（原「杂项」页）：键与默认值不变，消费点仍在每次翻页。
    // 2026-11-21：行名收成「翻页音效」，让搜索「翻页音效」直接命中本页。
    auto *pageturnWav = addSwitchRow(sec, tr("翻页音效"),
                                     tr("翻页时播放音效；关闭后静音"),
                                     "etc/pageturn_wav", false, false);
    pageDescToRowTip(pageturnWav, tr("翻页音效仅在单张翻页与幻灯片切页时播放"));
    // 批次21 #81：即时项——切换即下发运行态（打开时当场播一次）并写盘，
    // 关闭设置后保留（不属「取消即回滚」的浏览页四项）。
    m_liveChecks.append({ pageturnWav, "etc/pageturn_wav", false, false });
    // 状态行：批次05 起统一由本函数末尾的 addLiveNote(page) 贴在页首
    // （批次21 原来的「贴在本组底部」标签已并入同一条，避免一页两条）。

    sec = beginSection(page, tr("缩放与记忆"));
    auto *saveZoom = addSwitchRow(sec, tr("记住缩放状态"),
                                  tr("下次打开这张图时恢复；当前画面不变"),
                                  "view/save_zoom_state", false, false);
    // 大图对齐（原「图像处理 · 渲染」）：显示位置属浏览行为，随本页走。
    // 批次04 #23：改为即时项——切换点当场按新值滚到顶 / 垂直居中。
    auto *alignTop = addSwitchRow(sec, tr("图片大于窗口时显示图片顶部"),
                                  tr("适配宽度／实际大小下、图片高于窗口时生效"),
                                  "imageproc/align_top_when_large", false, true);
    m_liveChecks.append({ alignTop, "imageproc/align_top_when_large", false, false });
    auto *remember = addSwitchRow(sec, tr("不保存浏览过的文件夹路径"), QString(),
                                  "remember_browsed_folders", true, true);
    m_liveChecks.append({ saveZoom, "view/save_zoom_state", false, false });
    m_liveChecks.append({ remember, "remember_browsed_folders", true, false });

    // 图片文件夹（原「杂项 · 常用路径」）：两个快捷入口路径。
    sec = beginSection(page, tr("图片文件夹"));
    auto makeFolderRow = [this, sec](const QString &label, const QString &cfgKey,
                                     QLineEdit **edit, bool live) {
        SettingsDialog::SettingRowParts parts = addSettingRow(sec, label, tr("留空表示不使用该文件夹"));
        *edit = new QLineEdit(parts.row);
        (*edit)->setFixedHeight(kInputH);
        (*edit)->setFixedWidth(210);
        (*edit)->setAccessibleName(label);
        parts.controls->addWidget(*edit, 0, Qt::AlignVCenter);
        auto *btnBrowse = addButton(nullptr, tr("浏览…"));
        auto *btnOpen = addButton(nullptr, tr("打开"));
        parts.controls->addWidget(btnBrowse, 0, Qt::AlignVCenter);
        parts.controls->addWidget(btnOpen, 0, Qt::AlignVCenter);
        if (live) {
            // 生效时机写进 tooltip，替换「选择后还要保存」的旧口径。
            (*edit)->setToolTip(tr("输入或选择文件夹后立即生效，无需保存；留空表示不使用该文件夹"));
            btnBrowse->setToolTip(tr("选好文件夹后立即生效，并马上用于本页「打开」与菜单动作"));
            btnOpen->setToolTip(tr("用当前已生效的路径打开所在文件夹"));
            m_photoFolder1Status = addHint(
                sec, tr("未设置：复制到 / 移动到「图片文件夹 1」的动作不会执行。"));
        }
        connect(btnBrowse, &QPushButton::clicked, this, [this, edit, cfgKey, live]() {
            const QString d = QFileDialog::getExistingDirectory(
                this, tr("选择一个文件夹."), (*edit)->text());
            if (d.isEmpty()) {
                if (live && m_photoFolder1Status)
                    m_photoFolder1Status->setText(
                        tr("已取消选择，路径没有改动：%1")
                            .arg((*edit)->text().trimmed().isEmpty()
                                     ? tr("（仍为未设置）")
                                     : QDir::toNativeSeparators((*edit)->text().trimmed())));
                return;
            }
            {
                // 回填本身不触发「输入中」中间态，随后一次走完整链路。
                const QSignalBlocker b(*edit);
                (*edit)->setText(d);
            }
            if (live)
                applyPhotoFolderLive(d);
            else
                applyInstantValue(cfgKey, d);
        });
        connect(btnOpen, &QPushButton::clicked, this, [this, edit, live]() {
            if (live) {
                // #74 读「已生效的路径」：先把输入框里的当前值落定，再打开，
                // 保证同一页里选完就能用，不必关页或保存。
                openPhotoFolderFromRow();
                return;
            }
            const QString d = (*edit)->text().trimmed();
            if (d.isEmpty()) {
                QMessageBox::warning(this, tr("打开文件夹"), tr("请先填写文件夹路径。"));
                return;
            }
            if (!QFileInfo::exists(d)) {
                QMessageBox::warning(this, tr("打开文件夹"),
                                     tr("文件夹不存在：\n%1").arg(d));
                return;
            }
            if (!QDesktopServices::openUrl(QUrl::fromLocalFile(d))) {
                QMessageBox::warning(this, tr("打开文件夹"),
                                     tr("无法调用系统文件管理器打开：\n%1").arg(d));
            }
        });
    };
    makeFolderRow(tr("图片文件夹 1"), QStringLiteral("etc/photo_folder_1"), &m_photoFolder1, true);
    makeFolderRow(tr("图片文件夹 2"), QStringLiteral("etc/photo_folder_2"), &m_photoFolder2, false);

    // 书签（原「书签」整页并入）：只在浏览时产生与消费，跟翻页放同一页。
    sec = beginSection(page, tr("书签"));
    addSwitchRow(sec, tr("自动保存当前图片路径为书签"),
                 tr("翻页不追加"),
                 "bookmark/auto_bookmark", false, false);
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("最大书签数"),
            tr("新增书签超过上限时，从最早的书签开始淘汰"));
        m_maxBookmarks = makePopupCombo(parts.row);
        for (int v : { 10, 20, 30, 50, 100 })
            m_maxBookmarks->addItem(QString::number(v), v);
        m_maxBookmarks->setCursor(Qt::PointingHandCursor);
        m_maxBookmarks->setFixedHeight(pageComboH());
        m_maxBookmarks->setFixedWidth(110);
        m_maxBookmarks->setAccessibleName(tr("最大书签数"));
        parts.controls->addWidget(m_maxBookmarks, 0, Qt::AlignVCenter);
    }
    addHint(sec, tr("文件移动或重命名后原条目失效；书签只存本机配置，不随安装包或账户同步。"));
    // 批次05 页内状态行：翻页效果切换后说明「下一次换页就按新档位走」。
    m_viewLiveNote = addLiveNote(page);
    applyPageRhythm(page);
}

void SettingsDialog::buildThemeMaterialPage(QWidget *page)
{
    // 2026-12-10 拆分：原「外观与显示」的主题与材质两组独立成页。
    // 键、默认值与主题即时下发链路（applyThemePreview）全部不变。
    // 页级「恢复本页默认」：主题下拉、磨砂开关、GIF 自定义颜色不在绑定表里。
    registerPageKey(QStringLiteral("theme"));
    registerPageKey(QStringLiteral("ui/blur_material"));
    registerPageKey(QStringLiteral("imageproc/gif_custom_color"));

    // —— 外观（原型「浅色 / 深色 / 跟随系统」三张预览卡）——
    QWidget *sec = beginSection(page, tr("外观"));
    {
        QWidget *card = groupCard(sec);
        auto *cardLay = qobject_cast<QVBoxLayout *>(card->layout());
        auto *cardsHost = new QWidget(card);
        auto *cardsLay = new QHBoxLayout(cardsHost);
        cardsLay->setContentsMargins(16, 16, 16, 16);
        cardsLay->setSpacing(14);

        // 数据孪生下拉（不显示）：绑定表 / 回填 / 恢复默认 / 即时下发仍走原链路。
        m_themeCombo = makePopupCombo(card);
        m_themeCombo->addItem(tr("跟随系统"), QStringLiteral("system"));
        m_themeCombo->addItem(tr("浅色"), QStringLiteral("light"));
        m_themeCombo->addItem(tr("深色"), QStringLiteral("dark"));
        m_themeCombo->setAccessibleName(tr("界面主题"));
        m_themeCombo->hide();

        const QList<QPair<QString, QString>> modes = {
            { QStringLiteral("light"), tr("浅色") },
            { QStringLiteral("dark"), tr("深色") },
            { QStringLiteral("system"), tr("跟随系统") },
        };
        for (const auto &mode : modes) {
            auto *cardPick = new AppleThemeCard(cardsHost);
            cardPick->setObjectName(QStringLiteral("themeCard"));
            cardPick->key = mode.first;
            cardPick->setProperty("themeKey", mode.first);
            cardPick->title = mode.second;
            cardPick->setAccessibleName(mode.second);
            cardPick->onPick = [this](const QString &key) {
                if (!m_themeCombo)
                    return;
                const int idx = m_themeCombo->findData(key);
                if (idx >= 0 && idx != m_themeCombo->currentIndex())
                    m_themeCombo->setCurrentIndex(idx);
            };
            cardsLay->addWidget(cardPick, 1);
        }
        if (cardLay)
            cardLay->addWidget(cardsHost);

        connect(m_themeCombo, &QComboBox::currentIndexChanged, this, [this](int) {
            if (!m_themeApplying)
                applyThemePreview();
        });
    }

    const QString theme = pageSGet("theme", QStringLiteral("dark"));
    syncThemeControls(theme);
    m_themeAppliedSetting = theme;
    m_themeAppliedMode = pageThemeMode(theme);
    updateThemeControlStates();
    addHint(sec, tr("选择「跟随系统」时，界面主题自动随 Windows 深浅色设置实时切换。"));

    // 跟随系统时，Windows 深浅色变化要刷新设置页自身 QSS 与主窗口表面；
    // 字段显示值保持「跟随系统」，不跟着系统色来回跳。
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
            [this](Qt::ColorScheme cs) {
                Q_UNUSED(cs);
                if (m_themeApplying || m_themePendingActive || !m_themeCombo)
                    return;
                if (m_themeCombo->currentData().toString() != QLatin1String("system"))
                    return;
                Theme::currentSetting() = QStringLiteral("system");
                refreshDialogStyle();
                if (auto *host = qobject_cast<MainWindow *>(parentWidget()))
                    host->refreshThemeSurfaces();
            });

    // —— 材质 ——
    sec = beginSection(page, tr("材质"));
    ToggleRow blurRow = addToggleRow(
        sec, tr("磨砂材质（右键菜单与信息浮层）"),
        tr("仅作用于右键菜单与信息浮层；Windows 11 效果最佳"),
        tr("磨砂材质"));
    m_blurMaterial = blurRow.toggle;
    m_blurMaterial->setChecked(pageBGet("ui/blur_material", false));
#if defined(Q_OS_WIN)
    if (QOperatingSystemVersion::current() < QOperatingSystemVersion::Windows11) {
        m_blurMaterial->setEnabled(false);   // 不写回、不落盘，保留用户已有取值
        if (blurRow.desc)
            blurRow.desc->setText(tr("当前系统不支持系统级磨砂，已停用"));
    }
#endif
    addHint(sec, tr("磨砂材质在 Windows 10 上降级为半透明。"));

    applyPageRhythm(page);
}

void SettingsDialog::buildPictureInfoPage(QWidget *page)
{
    // 2026-12-10 拆分：原「外观与显示」的画面信息 + 画布与透明背景独立成页。
    // 键、默认值与即时下发链路（m_liveChecks / m_liveCombos）全部不变。
    QWidget *sec = nullptr;

    // —— 画面信息（原浏览页视觉项整体搬入）——
    sec = beginSection(page, tr("画面信息"));
    auto *sideArrows = addSwitchRow(sec, tr("显示侧边箭头"),
                                    tr("鼠标移近左右边缘时显示翻页箭头"),
                                    "view/show_side_arrow", false, true);
    auto *overlayName = addSwitchRow(sec, tr("显示文件名浮层"),
                                     tr("隐藏顶端菜单时按 Shift+Tab 显隐"),
                                     "view/overlay_filename", false, false);
    auto *animInfo = addSwitchRow(sec, tr("显示动画播放控制"),
                                  tr("GIF / MNG 时显示底部播放控制栏与帧号"),
                                  "view/show_anim_control", false, true);
    pageDescToRowTip(animInfo, tr("GIF / MNG 时显示底部播放控制栏，并在信息行显示「第 n/N 帧」；关闭后两者一并隐藏"));
    auto *zoomInfo = addSwitchRow(sec, tr("显示缩放浮标"),
                                  tr("缩放时在画面角落浮现当前倍率"),
                                  "view/show_zoom_control", false, true);
    auto *tooltip = addSwitchRow(sec, tr("显示鼠标悬浮提示"),
                                 tr("悬停工具按钮时显示功能说明"),
                                 "view/show_tooltip", false, true);
    auto *smallFont = addSwitchRow(sec, tr("用小字体显示 EXIF / 文件信息"),
                                   tr("以更紧凑的字号展示拍摄参数与元数据"),
                                   "view/exif_small_font", false, false);
    m_liveChecks.append({ smallFont, "view/exif_small_font", false, false });
    m_liveChecks.append({ sideArrows, "view/show_side_arrow", false, false });
    m_liveChecks.append({ zoomInfo, "view/show_zoom_control", false, false });
    m_liveChecks.append({ animInfo, "view/show_anim_control", false, false });

    m_liveChecks.append({ overlayName, "view/overlay_filename", false, false });
    m_liveChecks.append({ tooltip, "view/show_tooltip", false, false });

    // —— 画布与透明背景（原「图像处理 · 透明背景」组）——
    sec = beginSection(page, tr("画布与透明背景"));
    // UI-001 §3.8：画布背景只有「棋盘 / 纯色」二选一，颜色自动跟随应用深浅
    // 主题；背景由绘制层铺满整个画布视口，不烘焙进图像。
    // #110：棋盘 / 纯色两档 → 分段控制器（原型 .ap-seg）。
    auto *canvasBgCombo = addSegRow(sec, tr("画布背景"),
                tr("铺满整个画布视口，颜色随深浅主题自动适配"),
                "imageproc/canvas_bg", QStringLiteral("checker"),
                { { "checker", tr("棋盘格") }, { "solid", tr("纯色") } });
    pageDescToRowTip(canvasBgCombo, tr("铺满整个画布视口，颜色随深浅主题自动变化，切换主题即时生效"));
    auto *transparency = addSwitchRow(sec, tr("显示透明区域"),
                 tr("关闭后透明像素直接透出画布背景"),
                 "imageproc/show_transparency", false, true);
    pageDescToRowTip(transparency, tr("棋盘格固定在屏幕坐标，不随图片缩放和平移"));
    addSwitchRow(sec, tr("图片阴影"),
                 tr("在图片边缘增加一圈柔和阴影，浅色背景下也清晰可见边界（仅预览）"),
                 "imageproc/canvas_shadow", false, false);

    // GIF 透明背景（翻页批次 2，2026-11-20 重新暴露 + 自定义取色）：
    // 只影响 GIF 显示铺底，源文件/复制/导出保持原透明信息。旧 0..3 档语义
    // 不变；新增第 5 档「自定义颜色」，选色独立存 imageproc/gif_custom_color。
    m_gifBgCombo = addComboRow(sec, tr("GIF 透明背景"),
                               tr("仅影响 GIF 屏幕铺底，源文件、复制与导出保持原透明信息"),
                               "imageproc/gif_transparent", QStringLiteral("0"),
                               {{QStringLiteral("0"), tr("默认调色板")},
                                {QStringLiteral("1"), tr("白色")},
                                {QStringLiteral("2"), tr("黑色")},
                                {QStringLiteral("3"), tr("中灰背景")},
                                {QStringLiteral("4"), tr("自定义颜色")}},
                               kGenComboW);
    pageDescToRowTip(m_gifBgCombo, tr("只影响 GIF 显示铺底；源文件、复制与导出保持原透明信息"));
    // #110：自定义铺底色改为 22px 圆形色板（原型 .ap-swatch），
    // 隐藏的取色按钮保留「任意取色」能力与既有探针锚点。
    auto gifColorParts = addSettingRow(
        sec, tr("自定义铺底颜色"),
        tr("当上方选择「自定义颜色」时生效"));
    m_gifColorBtn = new QPushButton(gifColorParts.row);
    m_gifColorBtn->setObjectName(QStringLiteral("gifColorBtn"));
    m_gifColorBtn->hide();
    auto *swatchHost = new QWidget(gifColorParts.row);
    swatchHost->setObjectName(QStringLiteral("gifSwatchHost"));
    auto *swatchLay = new QHBoxLayout(swatchHost);
    swatchLay->setContentsMargins(0, 0, 0, 0);
    swatchLay->setSpacing(6);
    static const char *kSwatches[] = { "#2C2C2E", "#FFFFFF", "#000000",
                                      "#8E8E93", "#0A84FF", "#30D158" };
    for (const char *hex : kSwatches) {
        auto *sw = makeAppleSwatch(QString::fromLatin1(hex), false, swatchHost);
        sw->setProperty("colorHex", QString::fromLatin1(hex));
        connect(sw, &QPushButton::clicked, this, [this, hex]() {
            const QString value = QString::fromLatin1(hex);
            applyInstantValue(QStringLiteral("imageproc/gif_custom_color"), value);
            syncGifColorRow();
        });
        swatchLay->addWidget(sw, 0, Qt::AlignVCenter);
    }
    gifColorParts.controls->addWidget(swatchHost, 0, Qt::AlignVCenter);
    pageDescToRowTip(swatchHost, tr("点击色板选择 GIF 透明区域的铺底颜色，选色即时重绘当前 GIF"));
    // 三个控件都即时预览（批次05 #27/#28 复验口径）：写盘与运行态下发统一走
    // applyLiveCombo / applyLiveCheck —— 下拉变更先下发画布，成功才写盘；
    // 失败把选中项退回上次成功值，不留下「配置变了、画面没变」的分叉。
    m_liveCombos.append({ m_gifBgCombo, QStringLiteral("imageproc/gif_transparent"),
                          tr("GIF 透明背景"), QString() });
    m_liveCombos.append({ canvasBgCombo, QStringLiteral("imageproc/canvas_bg"),
                          tr("画布背景"), QString() });
    m_liveChecks.append({ transparency, "imageproc/show_transparency", false, false });
    for (const ChkBind &b : m_chkBinds) {
        if (qstrcmp(b.key, "imageproc/canvas_shadow") != 0)
            continue;
        m_liveChecks.append({ b.cb, "imageproc/canvas_shadow", false, false });
    }
    m_browseLiveNote = addLiveNote(page);

    applyPageRhythm(page);
}

// ===== 第二批：渲染与画质 / 缓存与载入 / 鼠标与滚轮 / 扩展 / 关于 =====

void SettingsDialog::buildRenderQualityPage(QWidget *page)
{
    // 2026-12-10 拆分：原「图像处理」的渲染 / 旋转保存 / 色彩管理独立成「渲染与画质」页。
    // 键、默认值、即时链路保持原样。
    QWidget *sec = beginSection(page, tr("渲染"));
    // 批次05 #29：默认值与运行态对齐——首装无 key 时 Config::interpolation() 是
    // bicubic（"1"），旧 UI 写死 "0"（还标成「最近邻」）等于谎报运行档位。
    // 三档名按运行态口径写：0 = 双线性、1 = 双三次、2 = Lanczos。
    // #110：三档插值 → 分段控制器（原型 .ap-seg）。
    auto *interpCombo = addSegRow(sec, tr("插值算法"),
                tr("缩放重采样策略：双线性最快、双三次为默认、Lanczos 最锐利"),
                "imageproc/interpolate", QStringLiteral("1"),
                { { "0", tr("双线性") }, { "1", tr("双三次") },
                  { "2", tr("Lanczos") } });
    pageDescToRowTip(interpCombo, tr("缩放重采样时使用；双线性最快、双三次为默认，Lanczos 最锐"));
    m_liveCombos.append({ interpCombo, QStringLiteral("imageproc/interpolate"),
                          tr("插值算法"), QString() });
    // 批次04 #20：强锐化即时项，切换当场重采样；与批次05 共用同一控件，只建一次。
    // #110：条件联动（原型 disabled: r.interpolate !== '2'）——仅 Lanczos 档可开，
    // 切到双线性 / 双三次时整行控件灰显不可点，避免出现「勾着却不生效」的假开关。
    ToggleRow sharpRow = addToggleRow(sec, tr("使用强锐化滤镜"),
                                      tr("仅在 Lanczos 且缩小到 100% 以下时生效"),
                                      tr("使用强锐化滤镜"));
    PillToggle *sharp = sharpRow.toggle;
    sharp->setProperty("cfgKey", QStringLiteral("imageproc/strong_sharpen"));
    m_chkBinds.append({ sharp, "imageproc/strong_sharpen", false, false });
    m_liveChecks.append({ sharp, "imageproc/strong_sharpen", false, false });
    const auto syncSharp = [sharpRow, interpCombo]() {
        if (!sharpRow.toggle)
            return;
        const bool lanczos = interpCombo
                             && interpCombo->currentData().toString() == QLatin1String("2");
        sharpRow.toggle->setEnabled(lanczos);
        if (sharpRow.label)
            sharpRow.label->setEnabled(lanczos);
        if (sharpRow.desc)
            sharpRow.desc->setEnabled(lanczos);
        if (sharpRow.row) {
            sharpRow.row->setCursor(lanczos ? Qt::PointingHandCursor : Qt::ArrowCursor);
            sharpRow.row->setToolTip(lanczos
                ? tr("Lanczos 且缩小到 100% 以下时生效")
                : tr("仅在插值算法选择 Lanczos 时可启用"));
        }
    };
    if (interpCombo) {
        connect(interpCombo, &QComboBox::currentIndexChanged, this,
                [syncSharp](int) { syncSharp(); });
    }
    syncSharp();

    // 图片旋转保存方式（#6）：三档下拉，键 config/rotate_save_mode，默认仅预览。
    // 写回只改方向元数据、不重编码压缩数据；旧版「旋转后自动保存」布尔开关已并入本档。
    sec = beginSection(page, tr("旋转保存"));
    // #110：三档旋转保存方式 → 分段控制器（原型 .ap-seg）。
    addSegRow(sec, tr("图片旋转保存方式"),
              tr("仅改预览角度，或将旋转 / 翻转无损写回原文件方向元数据"),
              "rotate_save_mode", QStringLiteral("0"),
              { { "0", tr("仅预览") }, { "1", tr("手动保存") },
                { "2", tr("自动保存") } });

    // —— 色彩管理（随本页：与渲染 / 画质同属显示链路）——
    sec = beginSection(page, tr("色彩管理"));
    auto *iccFile = addSwitchRow(sec, tr("使用图片文件的 ICC 设置"), QString(),
                 "imageproc/image_icc", false, true);
    pageDescToRowTip(iccFile, tr("打开带非 sRGB ICC 的图片时按配置转换上屏"));
    auto *iccMonitor = addSwitchRow(sec, tr("使用监视器的 ICC 设置"),
                                    tr("SDR 验证版：显示出口把 sRGB 转到当前屏幕关联配置；"
                                       "已开 Windows 自动颜色管理的屏幕跳过，跨屏自动重估"),
                                    "imageproc/monitor_icc", false, false);
    pageDescToRowTip(iccMonitor, tr("无有效配置或转换失败时保持 sRGB 显示，原因见临时目录日志"));

    // 本页即时项（插值算法 / 强锐化）的状态行，贴在页首。
    m_imageProcLiveNote = addLiveNote(page);
    applyPageRhythm(page);
}

void SettingsDialog::buildCacheLoadPage(QWidget *page)
{
    // 2026-12-10 拆分：原「图像处理」的缓存与载入 + RAW 图片独立成页。
    // 键、默认值、即时下发链路保持原样。
    // 页级「恢复本页默认」：缓存上限是数值框，不在绑定表里。
    registerPageKey(QStringLiteral("imageproc/cache_size_mb"));
    QWidget *sec = beginSection(page, tr("缓存与载入"));
    // #96：四档性能预算。首次默认「自动」——按本机物理内存落档（<7 / 7~28 / ≥28 GiB）。
    // 切档会同步刷新下方「缓存大小」的建议上限；用户之后手改数值框则以手改值为准。
    {
        const qint64 phys = DecodeService::instance().ledger().totalPhysBytes();
        const double gib = double(phys) / (1024.0 * 1024.0 * 1024.0);
        const PerfBudget::Tier autoTier = PerfBudget::autoTierFor(phys);
        const auto tierName = [](PerfBudget::Tier t) {
            switch (t) {
            case PerfBudget::Tier::Low:       return tr("低档");
            case PerfBudget::Tier::Medium:    return tr("中档");
            case PerfBudget::Tier::High:      return tr("高档");
            case PerfBudget::Tier::Unlimited: return tr("无限制");
            }
            return tr("中档");
        };
        m_perfBudget = addComboRow(sec, tr("性能预算"),
            tr("本机物理内存 %1 GiB，自动档推荐「%2」。决定缓存上限建议值，以及大图冷开"
               "是否整图 1:1 直出（超限一律回落单遍流式，不会报错拒开）")
                .arg(gib, 0, 'f', 1).arg(tierName(autoTier)),
            "imageproc/perf_budget", QStringLiteral("-1"),
            { { QStringLiteral("-1"), tr("自动（推荐）") },
              { QStringLiteral("0"), tr("低档") },
              { QStringLiteral("1"), tr("中档") },
              { QStringLiteral("2"), tr("高档") },
              { QStringLiteral("3"), tr("无限制") } });
    }
    // 批次04 #21：缓存下一张改为即时项——打开即当场预读前后相邻图，关闭即停止发新预读。
    auto *cacheNext = addSwitchRow(sec, tr("缓存下一张图片"),
                                   tr("后台静默预读前后相邻图片，提升连续翻页流畅度"),
                                   "imageproc/cache_image", false, true);
    m_liveChecks.append({ cacheNext, "imageproc/cache_image", false, false });
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(sec, tr("缓存大小"),
                                              tr("全尺寸解码缓存占用上限（64–4096 MB）"));
        // #110：原型 .ap-range 118×4 轨道 + 16px 白色滑块 + 72px 数值框。
        auto *slider = new QSlider(Qt::Horizontal, parts.row);
        slider->setObjectName(QStringLiteral("cacheSizeSlider"));
        slider->setRange(64, 4096);
        slider->setSingleStep(64);
        slider->setPageStep(512);
        slider->setFixedWidth(118);
        slider->setCursor(Qt::PointingHandCursor);
        slider->setAccessibleName(tr("缓存大小滑杆"));
        parts.controls->addWidget(slider, 0, Qt::AlignVCenter);

        m_cacheSize = new QSpinBox(parts.row);
        m_cacheSize->setRange(64, 4096);   // 与 Config::cacheSizeMb() 同一夹取口径（批次04 #22）
        // 键入过程不逐字符下发：只有 Enter / 失焦（或按钮）提交一次，避免
        // 「输入 1→2→0→4→8」把缓存上限来回抖成 64 的中间态。
        m_cacheSize->setKeyboardTracking(false);
        m_cacheSize->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_cacheSize->setFixedHeight(pageComboH());
        m_cacheSize->setFixedWidth(72);
        m_cacheSize->setAlignment(Qt::AlignCenter);
        m_cacheSize->setAccessibleName(tr("缓存大小"));
        parts.controls->addWidget(m_cacheSize, 0, Qt::AlignVCenter);
        auto *mb = new QLabel(tr("MB"), parts.row);
        mb->setObjectName(QStringLiteral("rowUnit"));
        parts.controls->addWidget(mb, 0, Qt::AlignVCenter);

        // 滑杆 ↔ 数值框双向同步：数值框仍是唯一落盘入口（valueChanged →
        // applyCacheSizeLive），回滚 / 性能预算改值时滑杆跟着走。
        connect(slider, &QSlider::valueChanged, this, [this](int v) {
            if (m_cacheSize && m_cacheSize->value() != v)
                m_cacheSize->setValue(v);
        });
        connect(m_cacheSize, &QSpinBox::valueChanged, slider, [slider](int v) {
            const QSignalBlocker b(slider);
            slider->setValue(v);
        });
    }
    // K5：持久开关（默认开）。关掉只影响下一次打开，当前画面继续可用。
    {
        auto *tileSwitch = addSwitchRow(sec, tr("使用大图磁盘瓦片缓存"),
            tr("关闭后下一次打开大图走原有解码路径；当前已打开的图不变"),
            "imageproc/tile_store", false, true);
        m_liveChecks.append({ tileSwitch, "imageproc/tile_store", false, true });
    }
    // K5/C11（A11）：大图缓存占用 + 清除。只清磁盘瓦片，绝不触碰
    // ImageCanvas / ImageCache → 当前画面像素不变；失败只用行内文案，不弹模态框。
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("大图缓存"),
            tr("PNG 磁盘瓦片占用；清除只删缓存文件，不改变当前画面"));
        m_tileUsageLabel = new QLabel(parts.row);
        m_tileUsageLabel->setObjectName(QStringLiteral("rowTag"));
        m_tileUsageLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_tileClearButton = addButton(parts.row, tr("清除"));
        m_tileClearButton->setObjectName(QStringLiteral("tileStoreClear"));
        connect(m_tileClearButton, &QPushButton::clicked, this, [this]() {
            if (m_tileClearBusy) {
                return;   // 重复点击直接忽略，不排队第二次清理
            }
            m_tileClearBusy = true;
            m_tileClearButton->setEnabled(false);
            refreshTileUsage(false);   // 先显示「统计/清理中…」
            auto failed = std::make_shared<int>(0);
            auto *watcher = new QFutureWatcher<int>(this);
            connect(watcher, &QFutureWatcher<int>::finished, this,
                    [this, watcher, failed]() {
                watcher->deleteLater();
                m_tileClearBusy = false;
                if (m_tileClearButton) {
                    m_tileClearButton->setEnabled(true);
                }
                refreshTileUsage(*failed > 0);   // 仅真实删除失败才提示残留
            });
            watcher->setFuture(DecodeService::instance().submit(
                DecodeService::Lane::Background,
                [failed]() { return TileStore::wipeAll(failed.get()); }));
        });
        parts.controls->addWidget(m_tileUsageLabel, 0, Qt::AlignVCenter);
        parts.controls->addWidget(m_tileClearButton, 0, Qt::AlignVCenter);
        refreshTileUsage(false);
    }
    auto *previewMode = addSwitchRow(sec, tr("先显示低品质图片以加速渲染"), QString(),
                                     "imageproc/preview_mode", false, true);
    pageDescToRowTip(previewMode, tr("开启时大图先按视口尺寸出一张快帧，随后替换为清晰全图；"
                                "关闭后直接等全图上屏"));
    // 批次05 #24：注册为即时项——切换即改解码策略（下一次打开大图就能看到
    // 先模糊后清晰 / 直接清晰），失败注入时开关退回、配置不写。
    m_liveChecks.append({ previewMode, "imageproc/preview_mode", false, false });

    // RAW（原「杂项 · RAW 图片」组）：三条开关的消费点都在解码链路。
    sec = beginSection(page, tr("RAW 图片"));
    auto *noRaw = addSwitchRow(sec, tr("不打开 RAW 图片文件"),
                               tr("开启后打开 RAW 只提示「已在设置中禁用 RAW 解码」；"
                                  "已在屏上的图不撤掉"),
                               "etc/no_raw_load", false, false);
    pageDescToRowTip(noRaw, tr("拦的是「打开」这一步：翻到 RAW 时同样给这条提示，不显示也不解码"));
    // 批次21 #82：即时项——切换即下发运行态并写盘，关闭设置后保留。
    m_liveChecks.append({ noRaw, "etc/no_raw_load", false, false });
    auto *skipRaw = addSwitchRow(sec, tr("打开 JPEG 文件时，不打开同名 RAW 文件"),
                                 tr("只影响打开 JPEG 时是否带出同目录同名 RAW；"
                                    "直接打开 RAW 时列表照旧全带"),
                                 "etc/skip_raw_when_jpg", false, true);
    pageDescToRowTip(skipRaw, tr("切换后立即重扫当前文件夹，不用重新打开目录"));
    // 批次21 #83：即时项——切换即重扫当前目录并写盘，关闭设置后保留。
    m_liveChecks.append({ skipRaw, "etc/skip_raw_when_jpg", false, true });
    // #84 RAW 缩略图：批次22 起为即时项，注册进 m_liveChecks 走「下发运行态 →
    // 写盘 → 失败回退」链路；与 #82 noRawLoad() 的 && 短路联动由消费点保留。
    auto *rawThumb = addSwitchRow(sec, tr("打开 RAW 图片文件时，显示已有缩略图"),
                 QString(),
                 "etc/raw_thumbnail", false, true);
    m_liveChecks.append({ rawThumb, "etc/raw_thumbnail", false, false });
    // 本页即时项的状态行：批次05 起统一由 addLiveNote(page) 贴在页首
    // （批次21 原来的「贴在本页中段」标签已并入同一条，避免一页两条）。

    // 本页即时项（缓存下一张 / 瓦片缓存 / 预读快帧 / RAW 三项）的状态行，贴在页首。
    m_cacheLiveNote = addLiveNote(page);
    applyPageRhythm(page);
}

namespace {
QList<QPair<QString, QString>> actionOptions()
{
    return {
        { QStringLiteral("none"),          QObject::tr("无操作") },
        { QStringLiteral("next"),          QObject::tr("翻下一张") },
        { QStringLiteral("prev"),          QObject::tr("翻上一张") },
        { QStringLiteral("next_frame"),    QObject::tr("下一帧") },
        { QStringLiteral("prev_frame"),    QObject::tr("上一帧") },
        { QStringLiteral("zoom_in"),       QObject::tr("放大") },
        { QStringLiteral("zoom_out"),      QObject::tr("缩小") },
        { QStringLiteral("pan"),           QObject::tr("拖拽平移") },
        { QStringLiteral("actual_size"),   QObject::tr("实际大小") },
        { QStringLiteral("fit"),           QObject::tr("适配窗口") },
        { QStringLiteral("slideshow"),     QObject::tr("幻灯片") },
        { QStringLiteral("fullscreen"),    QObject::tr("全屏切换") },
        { QStringLiteral("close"),         QObject::tr("关闭窗口") },
        { QStringLiteral("context_menu"),  QObject::tr("上下文菜单") },
        { QStringLiteral("open"),          QObject::tr("打开") },
        // 兼容旧配置的别名动作名（旧鼠标映射仍可指到它），行为与「打开」同一条入口。
        // 独立 crop 命令已在 4b643ff 退役，不再列为可选动作。
        { QStringLiteral("openfolder"),    QObject::tr("打开（备用键）") },
        { QStringLiteral("favorite"),      QObject::tr("收藏") },
        { QStringLiteral("del"),           QObject::tr("删除") },
    };
}
} // namespace

void SettingsDialog::buildMousePage(QWidget *page)
{
    QWidget *sec = beginSection(page, tr("鼠标设定"));
    // 两项均已接线：双击最大化/还原走 ImageCanvas::doubleClickRequested →
    // MainWindow 切换窗口；两侧单击翻页走 edgeTurnRequested，且老配置默认值
    // 做过一次性迁移（main.cpp 的 etc/migrated_side_click）。
    addSwitchRow(sec, tr("双击最大化 / 还原"), QString(),
                 "mouse/dblclick_maximize", false, true);
    addSwitchRow(sec, tr("单击屏幕两侧时翻页"), QString(),
                 "mouse/click_side_pageturn", false, false);

    sec = beginSection(page, tr("按键映射"));

    // 翻页批次 2（2026-11-20）：按键与手势独立映射。中键拆成「单击 / 拖动」
    // 两行，滚轮上下各自一行、单向「无」只停用该方向。左/右/X/Y 键由
    // ImageCanvas 判定后发 mouseActionRequested → MainWindow::onMouseAction
    // 派发；中键单击与滚轮翻页走同一派发器；none 保留内置行为（左键拖拽、
    // 右键菜单等）。支持矩阵外的档位灰显并说明原因，不做假开关。
    struct BtnDef { const char *key; const char *label; const char *def; bool configurable; };
    static const BtnDef btns[] = {
        { "mouse/btn_left",         QT_TR_NOOP("鼠标左键"),   "none",       true },
        { "mouse/btn_middle_click", QT_TR_NOOP("中键单击"),   "fullscreen", true },
        { "mouse/btn_middle_drag",  QT_TR_NOOP("中键拖动"),   "pan",        true },
        { "mouse/btn_right",        QT_TR_NOOP("鼠标右键"),   "none",       true },
        { "mouse/btn_x",            QT_TR_NOOP("X 键"),       "none",       true },
        { "mouse/btn_y",            QT_TR_NOOP("Y 键"),       "none",       true },
        { "mouse/wheel_up",         QT_TR_NOOP("滚轮向上"),   "zoom_in",    true },
        { "mouse/wheel_down",       QT_TR_NOOP("滚轮向下"),   "zoom_out",   true },
    };

    const auto opts = actionOptions();
    for (int i = 0; i < 8; ++i) {
        const BtnDef &b = btns[i];
        SettingsDialog::SettingRowParts parts = addSettingRow(sec, tr(b.label), QString());
        auto *combo = makePopupCombo(parts.row);
        for (const auto &opt : opts)
            combo->addItem(opt.second, opt.first);
        const QString key = QString::fromUtf8(b.key);
        // 支持矩阵（2026-12-13 扩容）：动作表里除「拖拽平移」外，其余动作在
        // 8 个键位上全部可选可用。平移是持续手势，只在带拖动阶段的入口有意义：
        //   左键——拖动已内置平移，再选 pan 等于无操作，灰显；
        //   中键单击 / 滚轮——没有拖动阶段，灰显。
        // 右键 / X / Y 的 pan 走画布「按住拖动平移」；中键拖动选非 pan 档时
        // 在松手且确实拖动过之后触发一次动作（见 ImageCanvas 鼠标事件实现）。
        QString denyPanTip;
        if (key == QLatin1String("mouse/btn_left")) {
            denyPanTip = tr("左键拖动已内置平移，无需再映射「拖拽平移」");
        } else if (key == QLatin1String("mouse/btn_middle_click")) {
            denyPanTip = tr("单击手势没有拖动阶段；平移请用「中键拖动」设置");
        } else if (key == QLatin1String("mouse/wheel_up")
                   || key == QLatin1String("mouse/wheel_down")) {
            denyPanTip = tr("滚轮没有拖动阶段；平移请用鼠标拖动");
        }
        if (!denyPanTip.isEmpty()) {
            for (int j = 0; j < opts.size(); ++j) {
                if (opts[j].first != QLatin1String("pan"))
                    continue;
                if (auto *model = qobject_cast<QStandardItemModel *>(combo->model())) {
                    if (auto *item = model->item(j)) {
                        item->setEnabled(false);
                        item->setToolTip(denyPanTip);
                        item->setData(denyPanTip, Qt::UserRole + 1);
                    }
                }
            }
        }
        // 2026-11-17：与分组页脚同一句话，不再在每个下拉上重复一遍。
        combo->setCursor(Qt::PointingHandCursor);
        combo->setFixedHeight(pageComboH());
        combo->setProperty("reqW", 170);
        combo->setFixedWidth(170);
        parts.controls->addWidget(combo, 0, Qt::AlignVCenter);

        if (!b.configurable)
            markUnavailable(parts.row);   // 整行（行标签 + 下拉）一起灰

        m_mouseRows.append({ combo, QString::fromUtf8(b.key), QString::fromUtf8(b.def) });
    }

    addHint(sec, tr("「无」保留内置行为：左键拖拽平移、边缘单击翻页、右键菜单。"
                    "中键单击与拖动分别设置（默认单击全屏、拖动平移）；滚轮上下独立生效，"
                    "单向选「无」只停用该方向。右键 / X / Y 选「拖拽平移」后按住拖动即可平移；"
                    "中键拖动选其它动作时在松手后触发一次。映射在下次触发该按键时生效。"));
    applyPageRhythm(page);
}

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

// ===========================================================================
// 关于页（派单 2026-11-22）
// ===========================================================================
// 原侧栏底部的「关于 SoleView」弹窗入口改成设置内的普通页面，层级沿用参考图：
// 页标题「关于」→ SoleView 产品信息卡片 → 链接卡片。卡片 / 行高 / 字号 / 令牌
// 全部复用 v2 母版，不另造样式；版本号取 QCoreApplication::applicationVersion()
// （CMakeLists.txt 的 project(VERSION) 单一来源），界面里不写版本字面量。
// 本页只有只读内容：不登记待保存项、不参与「恢复默认」、不会让页脚出现待保存提示。
void SettingsDialog::buildAboutPage(QWidget *page)
{
    const QString version = QCoreApplication::applicationVersion();

    // —— 产品 Hero 卡（原型 .ap-about-hero：64px 圆角图标 + 19px 名称 + 12px 元信息）——
    {
        QWidget *secHero = beginSection(page, QString());
        QWidget *heroCard = groupCard(secHero);
        auto *heroLay = qobject_cast<QVBoxLayout *>(heroCard->layout());
        auto *hero = new QWidget(heroCard);
        auto *hv = new QVBoxLayout(hero);
        hv->setContentsMargins(20, 24, 20, 20);
        hv->setSpacing(8);
        hv->setAlignment(Qt::AlignHCenter);

        auto *icon = new QLabel(hero);
        icon->setObjectName(QStringLiteral("aboutHeroIcon"));
        icon->setFixedSize(64, 64);
        icon->setAlignment(Qt::AlignCenter);
        icon->setPixmap(QIcon(QStringLiteral(":/soleview.ico")).pixmap(
            QSize(64, 64), hero->devicePixelRatioF()));
        hv->addWidget(icon, 0, Qt::AlignHCenter);

        auto *name = new QLabel(QStringLiteral("SoleView"), hero);
        name->setObjectName(QStringLiteral("aboutHeroName"));
        name->setAlignment(Qt::AlignCenter);
        name->setMinimumHeight(28);
        hv->addWidget(name, 0, Qt::AlignHCenter);

        auto *ver = new QLabel(
            tr("版本 %1 · MIT 开源许可 · C++ & Qt 6 构建").arg(version.isEmpty() ? tr("未知") : version),
            hero);
        ver->setObjectName(QStringLiteral("aboutHeroVer"));
        ver->setAlignment(Qt::AlignCenter);
        ver->setMinimumHeight(20);
        hv->addWidget(ver, 0, Qt::AlignHCenter);

        auto *tagline = new QLabel(
            tr("专注速度与纯粹观感的开源 Windows 图片查看器，不收集任何使用数据，"
               "不含任何广告与推广内容。"), hero);
        tagline->setWordWrap(true);
        tagline->setAlignment(Qt::AlignCenter);
        tagline->setMaximumWidth(440);
        tagline->setMinimumWidth(360);
        tagline->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
        tagline->setObjectName(QStringLiteral("aboutHeroTagline"));
        hv->addWidget(tagline, 0, Qt::AlignHCenter);

        if (heroLay)
            heroLay->addWidget(hero);
    }

    // —— 链接：官网、GitHub 与 QQ 交流群 ——
    QWidget *secLinks = beginSection(page, tr("链接与社区"));
    const auto addLinkRow = [this, secLinks](
                                const QString &label,
                                const QString &desc,
                                const QString &text,
                                const QString &tip,
                                const QString &objName,
                                const QString &accName,
                                std::function<void(QPushButton *)> onClick) {
        SettingsDialog::SettingRowParts parts = addSettingRow(secLinks, label, desc);
        auto *link = new QPushButton(text, parts.row);
        link->setObjectName(objName);
        link->setCursor(Qt::PointingHandCursor);
        link->setAccessibleName(accName);
        link->setToolTip(tip);
        link->setFocusPolicy(Qt::TabFocus);   // 指针点击不抢焦点，环只随键盘来
        link->setProperty("settingsLink", true);
        parts.controls->addWidget(link, 0, Qt::AlignVCenter);
        connect(link, &QPushButton::clicked, this, [link, cb = std::move(onClick)]() {
            cb(link);
        });
        return link;
    };

    const auto openExternalUrl = [this](const QString &title, const QString &url) {
        // 外部网页：与语言页同一口径，只报告系统是否接受了打开请求，
        // 网络可达性不在应用内验证。
        if (!QDesktopServices::openUrl(QUrl(url))) {
            QMessageBox::warning(this, title,
                                 tr("无法打开浏览器。请手动访问：\n%1").arg(url));
        }
    };

    const QString websiteUrl = QStringLiteral("https://xdst2.github.io/soleview/");
    addLinkRow(tr("官方网站"), tr("项目主页与更新日志"),
               QStringLiteral("xdst2.github.io/soleview"), websiteUrl,
               QStringLiteral("websiteLinkBtn"), tr("打开 SoleView 官网"),
               [openExternalUrl, this, websiteUrl](QPushButton *) {
                   openExternalUrl(tr("官网"), websiteUrl);
               });

    const QString repoUrl = QStringLiteral("https://github.com/xdsT2/soleview");
    addLinkRow(tr("GitHub 仓库"), tr("源代码、Issue 反馈与 Release 下载"),
               QStringLiteral("github.com/xdsT2/soleview"), repoUrl,
               QStringLiteral("linkBtn"), tr("打开 SoleView GitHub 仓库"),
               [openExternalUrl, this, repoUrl](QPushButton *) {
                   openExternalUrl(tr("GitHub"), repoUrl);
               });

    const QString qqGroup = QStringLiteral("1134122173");
    auto qqCopyGen = std::make_shared<quint64>(0);
    addLinkRow(tr("QQ 交流群"), tr("点击群号可直接复制到剪贴板"), qqGroup,
               tr("点击复制 QQ 群号：%1").arg(qqGroup),
               QStringLiteral("qqGroupBtn"), tr("复制 SoleView QQ 交流群号"),
               [qqGroup, qqCopyGen](QPushButton *btn) {
                   if (QClipboard *cb = QApplication::clipboard()) {
                       cb->setText(qqGroup);
                   }
                   const quint64 gen = ++(*qqCopyGen);
                   btn->setText(tr("%1（已复制）").arg(qqGroup));
                   QPointer<QPushButton> safeBtn(btn);
                   QTimer::singleShot(2000, btn, [safeBtn, qqGroup, qqCopyGen, gen]() {
                       if (safeBtn && *qqCopyGen == gen) {
                           safeBtn->setText(qqGroup);
                       }
                   });
               });

    addHint(secLinks, tr("官网与 GitHub 在默认浏览器中打开；点击 QQ 交流群号可复制到剪贴板。"));

    applyPageRhythm(page);
}

