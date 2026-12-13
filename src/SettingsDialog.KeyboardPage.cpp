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
        escSec->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        auto *escExit = addSwitchRow(escSec, tr("按 ESC 退出"), QString(),
                                     "esc_exit", false, true);
        m_liveChecks.append({ escExit, "esc_exit", false, false });
    }

    // 页首说明：默认态 / 录入态两种文案（规格 §焦点与键盘状态）。冲突时由
    // 红条顶替，不叠两条提示（设计图 06）。
    m_keyHint = new QLabel(page);
    m_keyHint->setObjectName(QStringLiteral("pageHint"));
    m_keyHint->setWordWrap(true);
    // 退出行为组与热键说明之间留一段呼吸：说明属于整张键盘表，不是上一组的尾部。
    m_keyHint->setContentsMargins(pageGenRowPadX(), 16, pageGenRowPadX(), 6);
    m_keyHint->setText(tr("双击热键录入，Esc 清空。勾选即时生效，改绑需保存。"));
    pageLay->addWidget(m_keyHint);

    // 冲突红条：指出涉及的动作与键位，修正后自动消失（可被辅助技术读到）。
    m_keyBanner = new QWidget(page);
    m_keyBanner->setObjectName(QStringLiteral("keyBanner"));
    m_keyBanner->setAttribute(Qt::WA_StyledBackground, true);
    auto *bannerLay = new QHBoxLayout(m_keyBanner);
    bannerLay->setContentsMargins(10, 7, 10, 7);
    bannerLay->setSpacing(8);
    auto *bannerIcon = new QLabel(QStringLiteral("!"), m_keyBanner);
    bannerIcon->setObjectName(QStringLiteral("keyBannerIcon"));
    bannerIcon->setAlignment(Qt::AlignCenter);
    bannerIcon->setFixedSize(16, 16);
    bannerLay->addWidget(bannerIcon, 0, Qt::AlignVCenter);
    m_keyBannerText = new QLabel(m_keyBanner);
    m_keyBannerText->setObjectName(QStringLiteral("keyBannerText"));
    m_keyBannerText->setWordWrap(true);
    m_keyBannerText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bannerLay->addWidget(m_keyBannerText, 1);
    m_keyBanner->hide();
    pageLay->addWidget(m_keyBanner);

    auto *table = new QFrame(page);
    table->setObjectName(QStringLiteral("keyTable"));
    auto *tl = new QVBoxLayout(table);
    tl->setContentsMargins(0, 0, 0, 0);
    tl->setSpacing(0);

    // 表头 30px：操作 / 热键 / 启用（规格 §布局与文字）。
    auto *head = new QWidget(table);
    head->setObjectName(QStringLiteral("keyHead"));
    head->setFixedHeight(30);
    auto *hl = new QHBoxLayout(head);
    hl->setContentsMargins(0, 0, 0, 0);
    hl->setSpacing(0);
    auto makeHeadCell = [head](const QString &text, int width, int leftPad = 8) {
        auto *lab = new QLabel(text, head);
        lab->setObjectName(QStringLiteral("keyHeadCell"));
        lab->setContentsMargins(leftPad, 0, 8, 0);
        if (width > 0)
            lab->setFixedWidth(width);
        return lab;
    };
    hl->addWidget(makeHeadCell(tr("操作"), 0, pageGenRowPadX()), 1);
    hl->addWidget(makeHeadCell(tr("热键"), 160, 0));
    hl->addWidget(makeHeadCell(tr("启用"), 52, 0));
    hl->addSpacing(8);
    tl->addWidget(head);

    // 单一滚动区：表头固定，分组头与行一起滚（窄窗 900×660 用同一支）。
    auto *rowsArea = new KeyRowsArea(table);
    rowsArea->setObjectName(QStringLiteral("keyRowsArea"));
    auto *rowsBox = new QWidget;
    rowsBox->setObjectName(QStringLiteral("keyRowsBox"));
    auto *rl0 = new QVBoxLayout(rowsBox);
    rl0->setContentsMargins(0, 0, 0, 6);
    rl0->setSpacing(0);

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

    QString currentGroup;
    int groupCount = 0;
    int groupHeadTotal = 0;   // 交给行区：分组头也占纵向空间
    constexpr int kKeyRowH = 36;
    constexpr int kKeyGroupHeadH = 22;

    for (int i = 0; i < int(sizeof(defs) / sizeof(defs[0])); ++i) {
        const KeyDef &def = defs[i];
        const QString groupId = QString::fromLatin1(def.group);
        if (groupId != currentGroup) {
            currentGroup = groupId;
            auto *gh = new QWidget(table);
            gh->setObjectName(QStringLiteral("keyGroupHead"));
            gh->setAttribute(Qt::WA_StyledBackground, true);
            gh->setFixedHeight(kKeyGroupHeadH);
            auto *gl = new QHBoxLayout(gh);
            gl->setContentsMargins(pageGenRowPadX(), 0, 8, 0);
            auto *gt = new QLabel(gh);
            gt->setObjectName(QStringLiteral("keyGroupTitle"));
            for (const auto &g : groups) {
                if (groupId == QLatin1String(g.id)) {
                    gt->setText(tr(g.title));
                    break;
                }
            }
            gl->addWidget(gt);
            gl->addStretch(1);
            rl0->addWidget(gh);
            groupHeadTotal += kKeyGroupHeadH;
            ++groupCount;
        } else {
            auto *line = new QFrame(table);
            line->setObjectName(QStringLiteral("keyRowLine"));
            line->setFixedHeight(1);
            rl0->addWidget(line);
        }

        auto *row = new QWidget(table);
        row->setObjectName(QStringLiteral("keyRow"));
        row->setFixedHeight(kKeyRowH - 1);
        row->setAttribute(Qt::WA_StyledBackground, true);
        row->setAttribute(Qt::WA_Hover, true);
        auto *rl = new QHBoxLayout(row);
        rl->setContentsMargins(0, 0, 0, 0);
        rl->setSpacing(0);

        auto *actionLab = new QLabel(tr(def.label), row);
        actionLab->setObjectName(QStringLiteral("keyAction"));
        actionLab->setContentsMargins(pageGenRowPadX(), 0, 8, 0);
        rl->addWidget(actionLab, 1);

        // 热键列：键帽固定 88 宽、左对齐；右侧留出行内状态文字
        // （「正在录入」/「冲突」），不挤压键帽本身。
        auto *editHost = new QWidget(row);
        editHost->setFixedWidth(160);
        auto *el = new QHBoxLayout(editHost);
        el->setContentsMargins(0, 0, 0, 0);
        el->setSpacing(6);
        auto *edit = new QKeySequenceEdit(editHost);
        edit->setFixedSize(88, 26);
        new KeySeqPlaceholderFixer(edit);
        new KeySeqEscClearFilter(edit);
        new KeySeqStateFilter(edit, [this]() { refreshKeyEditingState(); });
        el->addWidget(edit, 0, Qt::AlignVCenter);
        auto *stateLab = new QLabel(editHost);
        stateLab->setObjectName(QStringLiteral("keyRowState"));
        stateLab->hide();
        el->addWidget(stateLab, 0, Qt::AlignVCenter);
        el->addStretch(1);
        rl->addWidget(editHost);

        auto *chkHost = new QWidget(row);
        chkHost->setFixedWidth(52);
        auto *cl2 = new QHBoxLayout(chkHost);
        cl2->setContentsMargins(0, 0, 0, 0);
        // 启用列统一用 checkbox（表格内逐项启用），不再是 mini switch。
        auto *chk = new V2CheckBox(chkHost);
        chk->setObjectName(QStringLiteral("keyEnable"));
        chk->setAccessibleName(tr("%1 启用").arg(tr(def.label)));
        cl2->addWidget(chk, 0, Qt::AlignCenter);
        rl->addWidget(chkHost);
        rl->addSpacing(8);

        // 任一字段改动即重算冲突：红条、行内标记与保存按钮一起变。
        connect(chk, &QCheckBox::toggled, this, [this]() { refreshKeyConflictBanner(); });
        connect(edit, &QKeySequenceEdit::keySequenceChanged, this,
                [this]() { refreshKeyConflictBanner(); });

        KeyRow kr;
        kr.cb = chk;
        kr.edit = edit;
        kr.actionLab = actionLab;
        kr.row = row;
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
        rl0->addWidget(row);
    }

    // 视口高于表格内容时，把多余空间留在最后一行下方。
    rl0->addStretch(1);
    rowsArea->setWidget(rowsBox);
    // 单一表格滚动区（规格 §审图索引）：表格吃满页面剩余高度，表头在滚动区
    // 之外固定，分组头与 13 行一起滚；900×660 与 1068×822 用同一支布局，
    // 只由可用高度决定露出多少行。不再做整行吸附——设计图 08 本身就允许
    // 末行被视口边缘自然截断。
    tl->addWidget(rowsArea, 1);
    table->ensurePolished();
    table->setMaximumHeight(head->height() + rowsBox->sizeHint().height()
                            + 2 * table->frameWidth());
    pageLay->addWidget(table, 1);
    pageLay->addStretch();

    applyPageRhythm(page);
}


