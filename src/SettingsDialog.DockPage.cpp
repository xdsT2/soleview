// 设置页「底栏与工具栏页面」（从 SettingsDialog.cpp 原样搬出）。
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

void SettingsDialog::buildDockToolbarPage(QWidget *page)
{
    // 2026-12-10 拆分：原「外观与显示」的底栏与工具栏两组独立成页。
    // 键与即时下发链路全部不变；dock/style 仍是 m_liveCombos 链路。
    // —— DOCK-2 底栏自定义：三张预览卡（两套悬浮 + 一套贴底）——
    // 即时预览：点卡即改运行态并写盘，取消/关闭由 rollbackImgProcBaseline
    // 回到进入设置时的值；重启按已保存的选择构建。隐藏下拉是数据孪生，
    // 卡片只负责可视化选中态与点击，链路与既有 LiveCombo 完全共用。
    QWidget *dockSec = beginSection(page, tr("底栏自定义"));
    QWidget *dockCardHost = groupCard(dockSec);
    auto *dockCardRows = qobject_cast<QVBoxLayout *>(dockCardHost->layout());
    auto *cardsRow = new QWidget(dockCardHost);
    auto *dockCardLay = new QHBoxLayout(cardsRow);
    dockCardLay->setContentsMargins(pageGenRowPadX(), pageRowPadY(), pageGenRowPadX(), pageRowPadY());
    dockCardLay->setSpacing(10);
    if (dockCardRows)
        dockCardRows->addWidget(cardsRow);

    m_dockStyleCombo = makePopupCombo(dockCardHost);
    m_dockStyleCombo->addItem(tr("悬浮控制岛"), QStringLiteral("floating"));
    m_dockStyleCombo->addItem(tr("长胶囊"), QStringLiteral("capsule"));
    m_dockStyleCombo->addItem(tr("贴底工具条"), QStringLiteral("edge"));
    m_dockStyleCombo->hide();
    m_liveCombos.append({ m_dockStyleCombo, QStringLiteral("dock/style"),
                          tr("底栏样式"), QString() });
    // 同时进普通绑定表：恢复默认 / loadFromConfig 按配置回填下拉项（卡片高亮
    // 由 refreshDockStyleCards 跟随）；即时下发仍只走 m_liveCombos 链路。
    m_comboBinds.append({ m_dockStyleCombo, "dock/style", QStringLiteral("floating") });

    struct DockOption { QString key; QString title; QString desc; };
    const QList<DockOption> dockOpts = {
        { QStringLiteral("floating"), tr("悬浮控制岛"), tr("圆角短岛，浮在画布下缘") },
        { QStringLiteral("capsule"), tr("长胶囊"), tr("全圆角长胶囊，长轨道与大滑块") },
        { QStringLiteral("edge"),    tr("贴底工具条"), tr("扁平贴住窗口下沿，滑条更长") },
    };
    for (const DockOption &opt : dockOpts) {
        auto *card = new DockStyleCard(dockCardHost);
        card->key = opt.key;
        card->title = opt.title;
        card->desc = opt.desc;
        card->setAccessibleName(opt.title);
        card->onClick = [this, opt]() {
            if (!m_dockStyleCombo)
                return;
            const int idx = m_dockStyleCombo->findData(opt.key);
            if (idx >= 0)
                m_dockStyleCombo->setCurrentIndex(idx);
        };
        m_dockCards.append(card);
        dockCardLay->addWidget(card);
    }
    {
        // 初始选中态按已保存配置回填（未知值 Config 已回落 floating）。
        const QString dockInit = pageSGet("dock/style", QStringLiteral("floating"));
        const int idx = m_dockStyleCombo->findData(dockInit);
        const QSignalBlocker b(m_dockStyleCombo);
        m_dockStyleCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    }
    refreshDockStyleCards();
    connect(m_dockStyleCombo, &QComboBox::currentIndexChanged, this,
            [this]() { refreshDockStyleCards(); });

    // —— #9 / #69 工具栏按钮：上方横向预览，下方可用区 ——
    // #69 定稿：可用区只列「尚未在当前布局中」的动作；分隔线是独立布局元素，
    // 用竖线形态单独摆放、可反复添加。每次布局变化（拖入 / 拖回 / 双击 / 恢复默认）
    // 都重建下方列表，保证上下不再出现同一项。
    {
        QWidget *toolSec = beginSection(page, tr("工具栏按钮"));
        QWidget *toolCard = groupCard(toolSec);
        auto *toolLay = qobject_cast<QVBoxLayout *>(toolCard->layout());
        auto *toolHost = new QWidget(toolCard);
        auto *toolHostLay = new QVBoxLayout(toolHost);
        toolHostLay->setContentsMargins(pageGenRowPadX(), 10, pageGenRowPadX(), 10);
        toolHostLay->setSpacing(8);

        auto *previewScroll = new QScrollArea(toolHost);
        previewScroll->setFrameShape(QFrame::NoFrame);
        previewScroll->setWidgetResizable(true);
        previewScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        previewScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        previewScroll->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        previewScroll->setFocusPolicy(Qt::NoFocus);
        auto *preview = new DockPreviewBar(previewScroll);
        preview->scrollHost = previewScroll;
        previewScroll->setWidget(preview);
        previewScroll->setFixedHeight(preview->sizeHint().height());
        auto *bar = previewScroll->horizontalScrollBar();
        connect(bar, &QScrollBar::rangeChanged, previewScroll,
                [previewScroll, preview, bar](int minimum, int maximum) {
            previewScroll->setFixedHeight(preview->sizeHint().height()
                + (maximum > minimum ? bar->sizeHint().height() : 0));
        });
        m_dockPreview = preview;
        toolHostLay->addWidget(previewScroll);

        auto *hintRow = new QHBoxLayout;
        hintRow->setContentsMargins(0, 0, 0, 0);
        hintRow->setSpacing(8);
        auto *hint = new QLabel(tr("点工具栏上的按钮可查看名称；拖回下方可用区即移除。"), toolHost);
        hint->setObjectName(QStringLiteral("setNote"));
        hint->setWordWrap(true);
        hintRow->addWidget(hint, 1);
        auto *reset = new QPushButton(tr("恢复默认"), toolHost);
        reset->setObjectName(QStringLiteral("genNeutral"));
        reset->setCursor(Qt::PointingHandCursor);
        reset->setFixedHeight(pageGenCtrlH());
        hintRow->addWidget(reset, 0, Qt::AlignVCenter);
        toolHostLay->addLayout(hintRow);
        // 固定控件/条件动作的三点提示：避免把「不在可用区」误判为缺失。
        auto *tip = new QLabel(tr("双击下方按钮也可添加；翻页与滑条、底栏锁为固定控件；无损保存仅在旋转后条件显示。"), toolHost);
        tip->setObjectName(QStringLiteral("setNote"));
        tip->setWordWrap(true);
        toolHostLay->addWidget(tip);
        if (toolLay)
            toolLay->addWidget(toolHost);

        // 可用按钮区并入同一张「工具栏按钮」卡（2026-12-10 拆页后本页保持两个
        // section：底栏自定义 + 工具栏按钮），预览条在上、可用区在下，语义不变。
        auto *grid = new DockPaletteGrid(toolCard);
        grid->preview = static_cast<DockPreviewBar *>(m_dockPreview);
        auto *gridRootLay = new QVBoxLayout(grid);
        gridRootLay->setContentsMargins(pageGenRowPadX(), 8, pageGenRowPadX(), 10);
        gridRootLay->setSpacing(6);
        auto makePaletteButton = [this, grid](const QString &key) {
            auto *btn = new DockPaletteButton(grid);
            btn->key = key;
            btn->setText(dockKeyLabel(key));
            if (key == QLatin1String(DockLayout::Key::ZoomValue))
                btn->setIconSize(QSize(56, 20));
            btn->onDragStart = [this](const QString &k) {
                const QColor iconInk(QString::fromLatin1(UiStyle::pick("#d7d9dc", "#26282a")));
                auto *drag = new QDrag(this);
                auto *mime = new QMimeData;
                mime->setData(QLatin1String(kDockMime), DockLayout::makeDragPayload(k).toUtf8());
                drag->setMimeData(mime);
                if (k == QLatin1String(DockLayout::Key::Separator)) {
                    drag->setPixmap(dockSeparatorPixmap(iconInk));
                } else if (k == QLatin1String(DockLayout::Key::ZoomValue)) {
                    drag->setPixmap(dockZoomCapsulePixmap(dockKeyLabel(k)));
                } else {
                    drag->setPixmap(AppIcon::pixmap(DockLayout::iconId(k), 18, iconInk,
                                                    AppIcon::Style::Regular, 2.0));
                }
                drag->exec(Qt::CopyAction, Qt::CopyAction);
            };
            btn->onActivate = [this](const QString &k) {
                QStringList next = m_dockPreview ? static_cast<DockPreviewBar *>(m_dockPreview)->keys : DockLayout::defaultOrder();
                if (k == QLatin1String(DockLayout::Key::Separator)) {
                    // 分隔线只能落在两颗按钮之间：从末尾往左找最近的合法槽，
                    // 找不到就不改布局（不能插到会被 sanitize 删掉的首尾/相邻位置）。
                    const int slot = DockLayout::separatorSlot(next, next.size() - 1);
                    if (slot < 0)
                        return;
                    next = DockLayout::insertAt(next, k, slot);
                } else {
                    // 双击 / 单击加到末尾（普通动作由 sanitize 去重）。
                    next.insert(qMax(0, next.size() - 1), k);   // 锁固定在末尾
                }
                applyDockLayout(next, true);
            };
            return btn;
        };

        // 分隔线独立位：普通功能按钮网格之外的单独一行，竖线形态、始终可添加。
        auto *sepRow = new QHBoxLayout;
        sepRow->setContentsMargins(0, 0, 0, 0);
        sepRow->setSpacing(8);
        auto *sepBtn = makePaletteButton(QString::fromLatin1(DockLayout::Key::Separator));
        sepBtn->setMinimumWidth(56);
        sepRow->addWidget(sepBtn);
        sepRow->addStretch(1);
        gridRootLay->addLayout(sepRow);

        auto *gridLay = new QGridLayout;
        gridLay->setContentsMargins(0, 0, 0, 0);
        gridLay->setHorizontalSpacing(4);
        gridLay->setVerticalSpacing(4);
        gridRootLay->addLayout(gridLay);

        // 按钮按语义键复用：放置事件可能发生在 QDrag::exec 或双击处理期间。
        QVector<DockPaletteButton *> paletteButtons;
        for (const QString &key : DockLayout::availablePalette({}))
            paletteButtons.append(makePaletteButton(key));

        auto rebuildPalette = [this, gridLay, paletteButtons, sepBtn, lastInk = QColor()]() mutable {
            const QColor ink(QString::fromLatin1(UiStyle::pick("#d7d9dc", "#26282a")));
            const bool themeChanged = ink != lastInk;
            if (themeChanged) {
                lastInk = ink;
                sepBtn->setIcon(QIcon(dockSeparatorPixmap(ink)));
            }
            const QStringList available = DockLayout::availablePalette(m_dockKeys);
            int index = 0;
            for (DockPaletteButton *btn : paletteButtons) {
                if (themeChanged) {
                    if (btn->key == QLatin1String(DockLayout::Key::ZoomValue))
                        btn->setIcon(QIcon(dockZoomCapsulePixmap(btn->text())));
                    else
                        btn->setIcon(AppIcon::icon(DockLayout::iconId(btn->key), ink, 20));
                }
                gridLay->removeWidget(btn);
                const bool visible = available.contains(btn->key);
                btn->setVisible(visible);
                if (visible) {
                    gridLay->addWidget(btn, index / 4, index % 4);
                    ++index;
                }
            }
        };
        m_rebuildDockPalette = std::move(rebuildPalette);
        if (toolLay)
            toolLay->addWidget(grid);

        static_cast<DockPreviewBar *>(m_dockPreview)->onChanged = [this](const QStringList &keys) {
            applyDockLayout(keys, true);
        };
        connect(reset, &QPushButton::clicked, this, [this]() { resetDockLayout(); });

        // 初始值：配置里的自定义序，空 = 出厂序。
        const QString rawOrder = Config::instance().settings()
                                     .value(QStringLiteral("config/dock/buttons"), QString())
                                     .toString();
        m_dockKeys = rawOrder.trimmed().isEmpty()
                         ? DockLayout::defaultOrder()
                         : DockLayout::sanitize(rawOrder);
        if (DockLayout::isDefault(m_dockKeys))
            m_dockKeys = DockLayout::defaultOrder();
        static_cast<DockPreviewBar *>(m_dockPreview)->setKeys(m_dockKeys);
        m_rebuildDockPalette();
    }

    // 本页即时项（dock/style）的状态行，贴在页首。
    m_dockLiveNote = addLiveNote(page);
    applyPageRhythm(page);
}


