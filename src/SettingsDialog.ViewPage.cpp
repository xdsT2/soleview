#include "SettingsDialog.h"
#include "PillToggle.h"
#include "SettingsMetrics.h"

#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QUrl>

void SettingsDialog::buildViewPage(QWidget *page)
{
    registerPageKey(QStringLiteral("bookmark/max_bookmarks"));
    registerPageKey(QStringLiteral("etc/photo_folder_1"));
    registerPageKey(QStringLiteral("etc/photo_folder_2"));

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
        (*edit)->setFixedHeight(SettingsMetrics::kGenCtrlH);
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
        m_maxBookmarks->setFixedHeight(SettingsMetrics::kComboH);
        m_maxBookmarks->setFixedWidth(110);
        m_maxBookmarks->setAccessibleName(tr("最大书签数"));
        parts.controls->addWidget(m_maxBookmarks, 0, Qt::AlignVCenter);
    }
    addHint(sec, tr("文件移动或重命名后原条目失效；书签只存本机配置，不随安装包或账户同步。"));
    // 批次05 页内状态行：翻页效果切换后说明「下一次换页就按新档位走」。
    m_viewLiveNote = addLiveNote(page);
    applyPageRhythm(page);
}
