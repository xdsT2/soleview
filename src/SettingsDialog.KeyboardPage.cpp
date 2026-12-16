// 设置页「键盘页面」（从 SettingsDialog.cpp 原样搬出）。
#include "SettingsDialog.h"
#include "SettingsDialogWidgets.h"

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

void SettingsDialog::buildKeyboardPage(QWidget *page)
{
    auto *pageLay = qobject_cast<QVBoxLayout *>(page->layout());
    if (!pageLay)
        return;

    // 退出行为（2026-11-21 九页重组）：原「一般」页的 Esc 退出挪到键盘页，
    // 与热键表同处一页；键名、默认值、即时下发链路均不变。
    {
        QWidget *escSec = beginSection(page, tr("退出行为"));
        auto *escExit = addSwitchRow(escSec, tr("按 ESC 退出"),
                                     tr("查看器主窗口下按 Esc 直接关闭程序"),
                                     "esc_exit", false, true);
        m_liveChecks.append({ escExit, "esc_exit", false, false });
    }

    // 页首说明：默认态 / 录入态两种文案（规格 §焦点与键盘状态）。冲突时由
    // 红条顶替，不叠两条提示（原型同页只留一条）。
    m_keyHint = new QLabel(page);
    m_keyHint->setObjectName(QStringLiteral("pageHint"));
    m_keyHint->setWordWrap(true);
    m_keyHint->setContentsMargins(12, 12, 12, 2);
    m_keyHint->setText(tr("点击右侧键帽即可按下新快捷键录入（按 Esc 清空）。"
                          "启用开关即时生效，改绑后点击底栏「保存更改」落盘。"));
    pageLay->addWidget(m_keyHint);

    // 冲突红条：原型 .ap-banner-err（红底淡染 + 32% 红描边 + 18px 感叹号圆点）。
    m_keyBanner = new QWidget(page);
    m_keyBanner->setObjectName(QStringLiteral("keyBanner"));
    m_keyBanner->setAttribute(Qt::WA_StyledBackground, true);
    auto *bannerLay = new QHBoxLayout(m_keyBanner);
    bannerLay->setContentsMargins(13, 10, 13, 10);
    bannerLay->setSpacing(9);
    auto *bannerIcon = new QLabel(QStringLiteral("!"), m_keyBanner);
    bannerIcon->setObjectName(QStringLiteral("keyBannerIcon"));
    bannerIcon->setAlignment(Qt::AlignCenter);
    bannerIcon->setFixedSize(18, 18);
    bannerLay->addWidget(bannerIcon, 0, Qt::AlignVCenter);
    m_keyBannerText = new QLabel(m_keyBanner);
    m_keyBannerText->setObjectName(QStringLiteral("keyBannerText"));
    m_keyBannerText->setWordWrap(true);
    m_keyBannerText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bannerLay->addWidget(m_keyBannerText, 1);
    m_keyBanner->hide();
    pageLay->addWidget(m_keyBanner);

    // 默认键位 = MainWindow 出厂硬编码值（PortableText；幻灯片出厂无单键）。
    // 四个分组按文件、浏览、显示与缩放、编辑与其他排列（规格 §焦点与键盘状态）。
    struct KeyDef {
        const char *group;
        const char *action;
        const char *hotkey;
        const char *label;
    };
    static const KeyDef defs[] = {
        { "file", "open",        "Ctrl+O",     QT_TR_NOOP("打开") },
        // 「打开文件夹」并入统一「打开」后，F 仍是可用键位：本行是 open 的第二键位槽
        // （槽位 id 沿用 openfolder，旧配置的键位/启用态继续生效，不会变成死键）。
        { "file", "openfolder",  "F",          QT_TR_NOOP("打开（备用键）") },
        { "nav",  "next",        "Right",      QT_TR_NOOP("翻下一张") },
        { "nav",  "prev",        "Left",       QT_TR_NOOP("翻上一张") },
        { "nav",  "next_frame",  "Ctrl+Right", QT_TR_NOOP("下一帧") },
        { "nav",  "prev_frame",  "Ctrl+Left",  QT_TR_NOOP("上一帧") },
        { "nav",  "slideshow",   "",           QT_TR_NOOP("幻灯片") },
        { "view", "zoom_in",     "Ctrl++",     QT_TR_NOOP("放大") },
        { "view", "zoom_out",    "Ctrl+-",     QT_TR_NOOP("缩小") },
        { "view", "actual_size", "0",          QT_TR_NOOP("实际大小") },
        { "view", "fit",         "9",          QT_TR_NOOP("适配窗口") },
        { "edit", "favorite",    "B",          QT_TR_NOOP("收藏") },
        { "edit", "del",         "Del",        QT_TR_NOOP("删除") },
    };
    static const struct { const char *id; const char *title; } groups[] = {
        { "file", QT_TR_NOOP("文件") },
        { "nav",  QT_TR_NOOP("浏览") },
        { "view", QT_TR_NOOP("显示与缩放") },
        { "edit", QT_TR_NOOP("编辑与其他") },
    };

    // #110：原型是「分组标题 + 卡片 + 行（名称 / 冲突标 / 键帽 / 开关）」，
    // 不再用带表头的老表格；每行仍是 settingRow，行高与控件列由 applyPageRhythm 统一。
    for (const auto &g : groups) {
        QWidget *sec = beginSection(page, tr(g.title));
        for (int i = 0; i < int(sizeof(defs) / sizeof(defs[0])); ++i) {
            const KeyDef &def = defs[i];
            if (qstrcmp(def.group, g.id) != 0)
                continue;

            SettingsDialog::SettingRowParts parts = addSettingRow(sec, tr(def.label), QString());
            // 冲突标记：固定 34px 槽位常驻，红字出现/消失时键帽不会横向跳动。
            auto *tagHost = new QWidget(parts.row);
            tagHost->setFixedWidth(34);
            auto *tagLay = new QHBoxLayout(tagHost);
            tagLay->setContentsMargins(0, 0, 0, 0);
            tagLay->setSpacing(0);
            auto *stateLab = new QLabel(tagHost);
            stateLab->setObjectName(QStringLiteral("keyRowState"));
            stateLab->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            stateLab->hide();
            tagLay->addWidget(stateLab);
            parts.controls->addWidget(tagHost, 0, Qt::AlignVCenter);

            // 键帽：原型 .ap-kbd-cap（26 高、最小 96 宽、等宽字体、文字居中）。
            auto *edit = new QKeySequenceEdit(parts.row);
            edit->setObjectName(QStringLiteral("keyCap"));
            edit->setFixedHeight(26);
            edit->setMinimumWidth(96);
            edit->setMaximumWidth(112);
            new KeySeqPlaceholderFixer(edit);
            new KeySeqEscClearFilter(edit);
            new KeySeqStateFilter(edit, [this]() { refreshKeyEditingState(); });
            if (auto *le = edit->findChild<QLineEdit *>()) {
                le->setAlignment(Qt::AlignCenter);
                QFont mono(QStringLiteral("Consolas"));
                mono.setPixelSize(12);
                mono.setWeight(QFont::Medium);
                le->setFont(mono);
            }
            parts.controls->addWidget(edit, 0, Qt::AlignVCenter);

            auto *chk = new PillToggle(parts.row);
            chk->setObjectName(QStringLiteral("keyEnable"));
            chk->setAccessibleName(tr("%1 启用").arg(tr(def.label)));
            parts.controls->addWidget(chk, 0, Qt::AlignVCenter);

            // 任一字段改动即重算冲突：红条、行内标记与保存按钮一起变。
            connect(chk, &QCheckBox::toggled, this, [this]() { refreshKeyConflictBanner(); });
            connect(edit, &QKeySequenceEdit::keySequenceChanged, this,
                    [this]() { refreshKeyConflictBanner(); });

            KeyRow kr;
            kr.cb = chk;
            kr.edit = edit;
            kr.actionLab = parts.label;
            kr.row = parts.row;
            kr.action = QString::fromUtf8(def.action);
            // 旧槽位名 → 命令 ID（CommandCatalog 的 legacy 列）。键盘页从此按命令
            // 读写键位；找不到映射时留空，读写退回旧键行为。
            if (const CommandCatalog::Entry *ce =
                    CommandCatalog::findLegacy(kr.action)) {
                kr.cmd = QString::fromLatin1(ce->id);
            }
            kr.defHotkey = QString::fromUtf8(def.hotkey);
            kr.label = tr(def.label);
            kr.stateLab = stateLab;
            m_keyRows.append(kr);

            // 批次13：行建好即按当前配置判定「启用」可用性（出厂空键的动作在没有任何
            // 热键时灰显，避免出现勾了却永远按不动的假开关）。
            refreshKeyRowAvail(m_keyRows.size() - 1);
        }
    }

    pageLay->addStretch();
    applyPageRhythm(page);
}
