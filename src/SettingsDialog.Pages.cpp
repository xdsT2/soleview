// SettingsDialog 的页面构建实现（第3刀上：通用/浏览/主题与材质/画面信息）。
// 纯移动；共享匿名助手通过 SettingsDialog::page* 薄包装调用。

#include "PopupComboBox.h"
#include "SettingsDialog.h"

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
#include <QShowEvent>
#include <QSpinBox>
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

constexpr int kInputH = 30;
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
    QWidget *sec = beginSection(page, tr("窗口行为"));
    // 「图像编辑器」一行的控件列要单独放宽：输入框 + 浏览… + 预设 三个控件
    // 在 154/160 的统一控件列里放不下（英文下按钮文字会被截成 "owse"）。
    QWidget *editorControls = nullptr;
    addSwitchRow(sec, tr("不允许多个实例"), tr("重启 SoleView 后生效"),
                 "allow_multiple_instances", true, true);
    auto *alwaysOnTop = addSwitchRow(sec, tr("总在最前 (Ctrl+A)"), QString(),
                                     "always_on_top", false, false);
    m_liveChecks.append({ alwaysOnTop, "always_on_top", false, false });
    auto *fitWin = addSwitchRow(sec, tr("根据图片大小调节窗口大小"), QString(),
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

    sec = beginSection(page, tr("操作反馈"));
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
        m_editorPath->setFixedWidth(210);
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
    QHBoxLayout *updateRow = addRow(sec, tr("手动检查"), QString());
    m_checkUpdateBtn = addButton(updateRow->parentWidget(), tr("检查更新"));
    updateRow->addWidget(m_checkUpdateBtn, 0, Qt::AlignVCenter);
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
        SettingsDialog::SettingRowParts parts = addSettingRow(sec, tr("打开语言文件夹"), QString());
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
        SettingsDialog::SettingRowParts parts = addSettingRow(sec, tr("下载更多语言"), QString());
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
    const auto opts = lastFileOptions();
    auto *edge = addComboRow(sec, tr("到达首尾图片时执行"), QString(),
                             "edge_action", QStringLiteral("first"), opts, kGenComboW);
    pageDescToRowTip(edge, tr("「询问」在翻到边界时弹确认；单图目录直接停住，不弹框"));
    sec->setToolTip(tr("「转到首个文件」在末尾继续时回绕到首个；「停止」停在当前图片；"
                       "「询问」弹确认框，确认后从另一端继续，取消留在当前图片。"));
    // 翻页效果（原「图像处理」页）：「无 / 淡入淡出 / Alpha 滑动 / 滑动」四档不变。
    // 批次05 #30：注册为即时项——下一张换页当场按新档位过渡（首图、旋转、滑块
    // 跟手预览都不算换页，见 showImage 的 pageTurn 判定）。
    auto *pageFx = addComboRow(sec, tr("翻页效果"), QString(),
                "imageproc/pageturn_fx", QStringLiteral("1"),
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

    // —— 主题 ——
    QWidget *sec = beginSection(page, tr("主题"));
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("界面主题"),
            tr("跟随系统时由 Windows 深浅色设置决定"));
        m_themeCombo = makePopupCombo(parts.row);
        m_themeCombo->addItem(tr("跟随系统"), QStringLiteral("system"));
        m_themeCombo->addItem(tr("浅色"), QStringLiteral("light"));
        m_themeCombo->addItem(tr("深色"), QStringLiteral("dark"));
        m_themeCombo->setAccessibleName(tr("界面主题"));
        m_themeCombo->setFixedWidth(kGenComboW);
        parts.controls->addWidget(m_themeCombo, 0, Qt::AlignVCenter);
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
    auto *sideArrows = addSwitchRow(sec, tr("显示侧边箭头"), QString(),
                                    "view/show_side_arrow", false, true);
    auto *overlayName = addSwitchRow(sec, tr("显示文件名浮层"),
                                     tr("隐藏顶端菜单时按 Shift+Tab 显隐"),
                                     "view/overlay_filename", false, false);
    auto *animInfo = addSwitchRow(sec, tr("显示动画播放控制"), QString(),
                                  "view/show_anim_control", false, true);
    pageDescToRowTip(animInfo, tr("GIF / MNG 时显示底部播放控制栏，并在信息行显示「第 n/N 帧」；关闭后两者一并隐藏"));
    auto *zoomInfo = addSwitchRow(sec, tr("显示缩放浮标"), QString(),
                                  "view/show_zoom_control", false, true);
    auto *tooltip = addSwitchRow(sec, tr("显示鼠标悬浮提示"), QString(),
                                 "view/show_tooltip", false, true);
    auto *smallFont = addSwitchRow(sec, tr("用小字体显示 EXIF / 文件信息"), QString(),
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
    auto *canvasBgCombo = addComboRow(sec, tr("画布背景"), QString(),
                "imageproc/canvas_bg", QStringLiteral("checker"),
                { { "checker", tr("棋盘") }, { "solid", tr("纯色") } }, kGenComboW);
    pageDescToRowTip(canvasBgCombo, tr("铺满整个画布视口，颜色随深浅主题自动变化，切换主题即时生效"));
    auto *transparency = addSwitchRow(sec, tr("显示透明区域"),
                 tr("关闭后透明像素直接透出画布背景"),
                 "imageproc/show_transparency", false, true);
    pageDescToRowTip(transparency, tr("棋盘格固定在屏幕坐标，不随图片缩放和平移"));
    addSwitchRow(sec, tr("图片阴影"),
                 tr("在图片边缘加一圈阴影，浅色背景下的浅色图片也能看清边界；"
                    "仅屏幕预览，不进入复制、打印、批量转换与另存为"),
                 "imageproc/canvas_shadow", false, false);

    // GIF 透明背景（翻页批次 2，2026-11-20 重新暴露 + 自定义取色）：
    // 只影响 GIF 显示铺底，源文件/复制/导出保持原透明信息。旧 0..3 档语义
    // 不变；新增第 5 档「自定义颜色」，选色独立存 imageproc/gif_custom_color。
    m_gifBgCombo = addComboRow(sec, tr("GIF 透明背景"), QString(),
                               "imageproc/gif_transparent", QStringLiteral("0"),
                               {{QStringLiteral("0"), tr("默认调色板")},
                                {QStringLiteral("1"), tr("白色")},
                                {QStringLiteral("2"), tr("黑色")},
                                {QStringLiteral("3"), tr("中灰背景")},
                                {QStringLiteral("4"), tr("自定义颜色")}},
                               kGenComboW);
    pageDescToRowTip(m_gifBgCombo, tr("只影响 GIF 显示铺底；源文件、复制与导出保持原透明信息"));
    auto gifColorParts = addSettingRow(sec, tr("自定义颜色"), QString());
    m_gifColorBtn = new QPushButton(gifColorParts.row);
    m_gifColorBtn->setFixedSize(56, 26);
    m_gifColorBtn->setCursor(Qt::PointingHandCursor);
    gifColorParts.controls->addWidget(m_gifColorBtn, 0, Qt::AlignVCenter);
    pageDescToRowTip(m_gifColorBtn, tr("点击选择 GIF 透明区域的铺底颜色，选色即时重绘当前 GIF"));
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
