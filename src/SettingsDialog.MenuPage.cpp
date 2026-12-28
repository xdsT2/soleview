// 查看器右键菜单编辑页。仅在此组装控件并提交配置，排序与拖动规则见 MenuOutlineDrop.h。
#include "SettingsDialog.h"
#include "SettingsMetrics.h"
#include "AppMenuPreview.h"
#include "Config.h"
#include "MenuCatalog.h"
#include "MenuIcons.h"
#include "MenuOutlineState.h"
#include "MenuQuickStrip.h"
#include "PillToggle.h"
#include "SettingsDialogWidgets.h"
#include "UiStyle.h"

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QCursor>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>

using namespace MenuEditor;

void SettingsDialog::buildAppMenuSections(QWidget *page)
{
    m_appMenuPage = page;
    m_appMenuPageIndex = m_pages.indexOf(page);
    auto *pageLay = qobject_cast<QVBoxLayout *>(page->layout());
    const auto st = std::make_shared<OutlineState>();
    // 两个重建回调捕获了页面状态。随页面一起断开，避免反复打开设置时保留旧状态。
    connect(page, &QObject::destroyed, [st]() {
        st->rebuildOutline = {};
        st->installRowFilters = {};
    });
    QSettings &settings = Config::instance().settings();

    // ===================== 顶部快捷区（#110 吸顶快捷图标栏）=====================
    // 位置：大纲与预览之上的一整块（不随右侧卡片滚动，即「吸顶」）。
    // 构成：查找框 + 「顶栏 5 格 / 6 格」分段控制器 → 快捷格轨道 → 候选命令药丸。
    // 交互：点格子弹出快选替换（满格也能直接换）、左右拖动换位、右上角 × 移出、
    //       候选药丸直接点到格子里或拖到格子上覆盖替换。
    // 数据：唯一真源 config/appmenu/quick_actions（归一化 + Config 读写），
    //       上限 config/appmenu/quick_max（5 / 6）；改动即时写盘，与「保存设置 /
    //       取消」口径一致（都是即时生效项）。
    auto *findHost = new QWidget(page);
    findHost->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    auto *findLay = new QHBoxLayout(findHost);
    findLay->setContentsMargins(0, 0, 0, 10);
    findLay->setSpacing(10);
    st->find = new QLineEdit(findHost);
    st->find->setObjectName(QStringLiteral("appMenuFind"));
    st->find->setPlaceholderText(tr("查找菜单项（如：旋转、复制、原大…）"));
    st->find->setMinimumWidth(180);
    st->find->setFixedHeight(30);
    st->find->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    st->find->setAccessibleName(tr("查找菜单项"));
    st->searchIcon = st->find->addAction(QIcon(), QLineEdit::LeadingPosition);
    connect(st->searchIcon, &QAction::triggered, st->find,
            [find = st->find]() { find->setFocus(Qt::MouseFocusReason); });
    st->clearSearch = st->find->addAction(QIcon(), QLineEdit::TrailingPosition);
    st->clearSearch->setObjectName(QStringLiteral("appMenuClearSearch"));
    st->clearSearch->setText(tr("清除查找"));
    st->clearSearch->setVisible(false);
    connect(st->clearSearch, &QAction::triggered, st->find, &QLineEdit::clear);
    st->count = new QLabel(findHost);
    st->count->setObjectName(QStringLiteral("appMenuMatch"));
    findLay->addWidget(st->find, 1);
    findLay->addWidget(st->count, 0, Qt::AlignVCenter);

    auto *maxSeg = new AppleSegmentedControl(findHost);
    maxSeg->addItem(QStringLiteral("5"), tr("顶栏 5 格"));
    maxSeg->addItem(QStringLiteral("6"), tr("6 格"));
    maxSeg->setValue(QString::number(Config::instance().appMenuQuickMax()));
    maxSeg->setAccessibleName(tr("顶部快捷图标栏上限"));
    maxSeg->setToolTip(tr("快捷图标栏最多显示几格：5 格更紧凑，6 格可再放一个常用项"));
    findLay->addWidget(maxSeg, 0, Qt::AlignVCenter);

    auto *quickSec = new QFrame(page);
    quickSec->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    quickSec->setAttribute(Qt::WA_StyledBackground);
    quickSec->setObjectName(QStringLiteral("appMenuQuickCard"));
    auto *quickSecLay = new QVBoxLayout(quickSec);
    quickSecLay->setContentsMargins(0, 8, 0, 0);
    quickSecLay->setSpacing(0);

    auto *quickHead = new QWidget(quickSec);
    auto *quickHeadLay = new QHBoxLayout(quickHead);
    quickHeadLay->setContentsMargins(12, 0, 12, 0);
    quickHeadLay->setSpacing(8);
    auto *quickTitle = new QLabel(tr("顶部快捷图标栏"), quickHead);
    quickTitle->setObjectName(QStringLiteral("appMenuQuickTitle"));
    quickHeadLay->addWidget(quickTitle);
    auto *countLab = new QLabel(quickHead);
    countLab->setObjectName(QStringLiteral("appMenuQuickMeta"));
    quickHeadLay->addWidget(countLab);
    quickHeadLay->addStretch(1);
    auto *pinnedLab = new QLabel(tr("常驻吸顶"), quickHead);
    pinnedLab->setObjectName(QStringLiteral("appMenuQuickMeta"));
    quickHeadLay->addWidget(pinnedLab);
    quickSecLay->addWidget(quickHead);
    quickSecLay->addSpacing(6);

    auto *quickCard = new QFrame(quickSec);
    quickCard->setObjectName(QStringLiteral("appMenuQuickInner"));
    auto *quickCardLay = new QVBoxLayout(quickCard);
    quickCardLay->setContentsMargins(9, 8, 9, 10);
    quickCardLay->setSpacing(6);
    quickSecLay->addWidget(quickCard);

    auto *drag = new MenuEditor::DragController(page);
    auto *strip = new QuickSlotStrip(quickCard, drag);
    strip->setAccessibleName(tr("顶部快捷图标栏"));
    strip->setToolTip(tr("点击格子快选替换；按住左右拖动换位；右上角 × 移出"));
    quickCardLay->addWidget(strip);

    // The pinned controls belong to the left column. Preview starts at the
    // same vertical position and is independent of the outline scroll.

    // 统一提交：归一化（按当前上限）→ 写盘（失败弹一次）→ 刷新轨道 / 候选 / 预览。
    std::function<void(const QStringList &, int)> commitQuick;
    std::function<void(int)> refreshQuick;

    refreshQuick = [=](int keepSelected) {
        const QStringList ids = Config::instance().appMenuQuickActions();
        const int maxQuick = Config::instance().appMenuQuickMax();
        strip->setMaxSlots(maxQuick);
        strip->setIds(ids, keepSelected);
        countLab->setText(tr("%1 / %2 格 · 常驻吸顶").arg(ids.size()).arg(maxQuick));
        pinnedLab->setText(ids.size() >= maxQuick ? tr("满格可替换")
                                                  : tr("点击添加"));
        pinnedLab->setToolTip(ids.size() >= maxQuick
                                  ? tr("拖到任意格可覆盖替换 · 点击格子可快选")
                                  : tr("拖入或点「+」添加 · 点击格子可替换"));
        if (m_appMenuPageIndex >= 0 && m_appMenuPageIndex < m_tabs.size()) {
            auto *nav = m_tabs.at(m_appMenuPageIndex);
            nav->setProperty("quickSlotCount", maxQuick);
            nav->update();
        }
        if (maxSeg->value() != QString::number(maxQuick))
            maxSeg->setValue(QString::number(maxQuick));
    };

    commitQuick = [=](const QStringList &want, int keepSelected) {
        const QStringList normalized =
            AppMenu::normalizeQuickActions(want, Config::instance().appMenuQuickMax());
        QString error;
        QList<QPair<QString, QVariant>> changes{
            {QStringLiteral("appmenu/quick_actions"), normalized.join(QLatin1Char(','))}
        };
        const auto previous = Config::instance().appMenuQuickActions();
        for (const auto &id : normalized) {
            const auto *node = AppMenu::find(id);
            if (node && !previous.contains(id) && AppMenu::ownsSwitch(*node)
                && !Config::instance().appMenuOwnVisible(id))
                changes.append({ QStringLiteral("appmenu/") + id, true });
        }
        if (!writeValues(changes, false, &error)) {
            QMessageBox::warning(this, tr("查看器右键菜单"), error);
        }
        refreshQuick(keepSelected);
        refreshAppMenuPreview(false);
        if (st->table) {
            st->refresh();   // 大纲行的「在顶部快捷区」说明随内容变化
        }
    };

    // 快选菜单（免拖拽）：列出候选命令，当前格已有的那项不再重复列；
    // 已进入其他格的灰显，避免同一个命令占两格。
    const auto stylePicker = [](QMenu &menu) {
        menu.setAttribute(Qt::WA_TranslucentBackground, true);
        menu.setStyleSheet(QStringLiteral(
            "QMenu{background:%1;border:1px solid %2;border-radius:10px;padding:4px;}"
            "QMenu::item{height:24px;padding:0 10px;border-radius:6px;font-size:12px;color:%3;}"
            "QMenu::item:selected{background:%4;color:#ffffff;}"
            "QMenu::item:disabled{color:%5;}"
            "QMenu::separator{height:1px;background:%6;margin:4px 8px;}")
            .arg(UiStyle::isLight() ? QStringLiteral("#FCFCFE") : QStringLiteral("#26262A"),
                 QString::fromLatin1(UiStyle::apple::lineStrong()),
                 QString::fromLatin1(UiStyle::apple::text()),
                 QString::fromLatin1(UiStyle::apple::accent()),
                 QString::fromLatin1(UiStyle::apple::dim()),
                 QString::fromLatin1(UiStyle::apple::line())));
    };
    auto showPicker = [=](int slotIndex) {
        QMenu menu(this);
        menu.setObjectName(QStringLiteral("appMenuQuickPicker"));
        stylePicker(menu);
        const QStringList ids = Config::instance().appMenuQuickActions();
        const QString current = (slotIndex >= 0 && slotIndex < ids.size())
                                    ? ids.at(slotIndex) : QString();
        const QColor ink = UiStyle::apple::textColor();
        for (const AppMenu::QuickItem &item : AppMenu::kQuickCandidates) {
            const QString id = QLatin1String(item.id);
            QAction *act = menu.addAction(
                QIcon(MenuIcons::pixmap(QLatin1String(item.icon), ink, 16)),
                AppMenu::quickLabel(id));
            act->setData(id);
            act->setEnabled(slotIndex >= 0 || !ids.contains(id));
            act->setCheckable(id == current);
            act->setChecked(id == current);
        }
        QAction *removeAct = nullptr;
        if (slotIndex >= 0) {
            menu.addSeparator();
            removeAct = menu.addAction(tr("移出快捷栏"));
            removeAct->setData(QStringLiteral("__remove__"));
        }
        QAction *chosen = menu.exec(QCursor::pos());
        if (!chosen)
            return;
        if (chosen == removeAct) {
            QStringList next = ids;
            if (slotIndex < next.size()) {
                next.removeAt(slotIndex);
                commitQuick(next, qMin(slotIndex, int(next.size()) - 1));
            }
            return;
        }
        const QString id = chosen->data().toString();
        if (id.isEmpty())
            return;
        QStringList next = ids;
        if (slotIndex >= 0 && slotIndex < next.size()) {
            const int other = next.indexOf(id);
            if (other >= 0)
                next.swapItemsAt(slotIndex, other);
            else
                next[slotIndex] = id;
        } else if (!next.contains(id)) {
            next.append(id);
        }
        commitQuick(next, slotIndex >= 0 ? slotIndex : int(next.size()) - 1);
    };

    strip->onPick = [showPicker](int index) { showPicker(index); };
    strip->onRemove = [=](int index) {
        QStringList ids = Config::instance().appMenuQuickActions();
        if (index < 0 || index >= ids.size())
            return;
        ids.removeAt(index);
        commitQuick(ids, qMin(index, int(ids.size()) - 1));
    };
    strip->onReorder = [=](int from, int to) {
        QStringList ids = Config::instance().appMenuQuickActions();
        if (from < 0 || from >= ids.size() || to < 0 || to >= ids.size() || from == to)
            return;
        ids.move(from, to);
        commitQuick(ids, to);
    };
    strip->onDropCommand = [=](int index, const QString &cmd, bool replace) {
        if (!AppMenu::isQuickCandidate(cmd))
            return;
        QStringList ids = Config::instance().appMenuQuickActions();
        const int maxQuick = Config::instance().appMenuQuickMax();
        const int existing = ids.indexOf(cmd);
        int keep = index;
        if (replace) {
            if (index < 0 || index >= ids.size())
                return;
            if (existing == index)
                return;
            if (existing >= 0)
                ids.swapItemsAt(existing, index);
            else
                ids[index] = cmd;
            keep = index;
        } else {
            if (existing >= 0) {
                ids.removeAt(existing);
                const int at = qBound(0, index, int(ids.size()));
                ids.insert(at, cmd);
                keep = at;
            } else {
                if (ids.size() >= maxQuick) {
                    // 状态过期兜底：按满格替换处理，不静默丢项。
                    if (index < 0 || index >= ids.size())
                        return;
                    ids[index] = cmd;
                    keep = index;
                } else {
                    const int at = qBound(0, index, int(ids.size()));
                    ids.insert(at, cmd);
                    keep = at;
                }
            }
        }
        commitQuick(ids, keep);
    };
    maxSeg->onChange = [=](const QString &value) {
        // 上限切换即时落盘：缩小到 5 格时，第 6 项由归一化自然移回正文。
        Config::instance().setAppMenuQuickMax(value.toInt());
        refreshQuick(-1);
        refreshAppMenuPreview(false);
        if (st->table)
            st->refresh();
    };
    refreshQuick(-1);
    // ===================== 顶部快捷区（结束） =====================



    // 2026-11-17 注释精简：分组只数个数、父组只罗列子项、叶子只换说法的一律不写说明；
    // 常驻说明只留三类——父组关闭后的影响、固定项不能关的原因、随某总开关显隐的依赖。
    auto descFor = [this](const QString &id, AppMenu::Kind kind) -> QString {
        if (kind == AppMenu::Section || kind == AppMenu::Group)
            return {};
        if (kind == AppMenu::Fixed)
            return tr("固定项不提供开关；关闭所属分组时一并隐藏。");
        if (id == QLatin1String("copy_clipboard")) {
            return tr("同时遵循已有的剪贴板入口设置。");
        }
        if (id == QLatin1String("parent_nav")) {
            return tr("关闭后仍可展开查看命令。");
        }
        if (id == QLatin1String("delete_file")) {
            return tr("随「危险操作」总开关显示。");
        }
        if (id == QLatin1String("copy_folder")) {
            return tr("执行参数，随「复制更多」显隐。");
        }
        if (id == QLatin1String("open_editor")) {
            return tr("执行参数，随「打开方式」显隐。");
        }
        return {};
    };

    auto *reset = new QPushButton(tr("恢复默认菜单"), m_pageActionHost);
    reset->setObjectName(QStringLiteral("btnResetAppMenu"));
    reset->setFixedHeight(SettingsMetrics::kGenCtrlH);
    reset->setCursor(Qt::PointingHandCursor);
    // 只在右键菜单页出现（selectPage 按页切换），不跟着动作位漏到其它页。
    reset->setVisible(m_appMenuPageIndex >= 0
                      && m_stack && m_stack->currentIndex() == m_appMenuPageIndex);
    m_btnResetAppMenu = reset;
    m_pageActionHost->layout()->addWidget(reset);

    // 查找框与「5 格 / 6 格」分段控制器在吸顶区已经建好（#110），这里只把它
    // 留给页面顶部的固定行，不再塞进左侧滚动列。
    pageLay->setContentsMargins(0, 0, 0, 0);
    auto *bodySplit = new QWidget(page);
    auto *bodySplitLay = new QHBoxLayout(bodySplit);
    bodySplitLay->setContentsMargins(0, 0, 0, 0);
    bodySplitLay->setSpacing(0);

    auto *leftCol = new QWidget(bodySplit);
    auto *leftLay = new QVBoxLayout(leftCol);
    leftLay->setContentsMargins(18, 12, 18, 12);
    leftLay->setSpacing(0);
    bodySplitLay->addWidget(leftCol, 1);
    leftLay->addWidget(findHost);
    leftLay->addWidget(quickSec);
    leftLay->addSpacing(12);

    auto *table = new QFrame(leftCol);
    table->setObjectName(QStringLiteral("appMenuSurface"));
    st->table = table;
    auto *tableLay = new QVBoxLayout(table);
    tableLay->setContentsMargins(1, 1, 1, 1);
    tableLay->setSpacing(0);
    leftLay->addWidget(table, 1);

    auto *head = new QWidget(table);
    head->setObjectName(QStringLiteral("appMenuColumnHeader"));
    head->setFixedHeight(31);
    tableLay->addWidget(head);
    head->hide();
    auto *headLay = new QHBoxLayout(head);
    headLay->setContentsMargins(13, 0, kOutlineRight + kOutlineScrollWidth, 1);
    headLay->setSpacing(kOutlineGap);
    st->nameHead = new QLabel(tr("菜单项"), head);
    headLay->addWidget(st->nameHead);
    headLay->addWidget(new QLabel(tr("说明 / 状态"), head), 1);
    auto *visibility = new QLabel(tr("可见性"), head);
    const int controlsWidth = qMax(72, visibility->sizeHint().width());
    visibility->setFixedWidth(controlsWidth);
    visibility->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    headLay->addWidget(visibility);

    st->scroll = new OutlineScroll(table);
    m_appMenuOutline = st->scroll;
    auto *body = new QWidget;
    auto *bodyLay = new QVBoxLayout(body);
    bodyLay->setContentsMargins(0, 0, 0, 0);
    bodyLay->setSpacing(0);
    auto *mainDrop = new MenuEditor::OutlineMainButton(body);
    bodyLay->addWidget(mainDrop);
    st->mainHeader = mainDrop;
    st->sectionSwitches = new QCheckBox(tr("显示分组总开关"), body);
    connect(mainDrop, &QAbstractButton::toggled, this, [st]() { st->refresh(); });
    connect(st->sectionSwitches, &QCheckBox::toggled, this, [st]() { st->refresh(); });
    st->scroll->promotionTarget = mainDrop;
    st->layout = Config::instance().appMenuLayout();

    const auto commitLayout = [this, st, refreshQuick](const AppMenu::Layout &wanted,
                                                        const MenuEditor::DragItem &item) {
        const auto normalized = AppMenu::normalizeLayout(wanted.order, wanted.parents);
        QList<QPair<QString, QVariant>> values{
            { QStringLiteral("appmenu/layout_order"), AppMenu::serializeLayoutOrder(normalized) },
            { QStringLiteral("appmenu/layout_parent"), AppMenu::serializeLayoutParents(normalized) },
            { QStringLiteral("appmenu/promoted_actions"),
              AppMenu::promotedFromLayout(normalized).join(QLatin1Char(',')) }
        };
        // 快捷栏拖回大纲时同步提交位置和移出操作，失败时两者都不变。
        if (item.fromQuick()) {
            auto quick = Config::instance().appMenuQuickActions();
            if (quick.value(item.quickIndex) != item.id)
                return;
            quick.removeAt(item.quickIndex);
            values.append({ QStringLiteral("appmenu/quick_actions"), quick.join(QLatin1Char(',')) });
        }
        QString error;
        if (!writeValues(values, false, &error)) {
            QMessageBox::warning(this, tr("查看器右键菜单"), error);
            return;
        }
        st->layout = normalized;
        if (item.fromQuick())
            refreshQuick(-1);
        const QString container = AppMenu::rowContainerId(item.id, normalized);
        if (container == QLatin1String("main")) {
            st->mainHeader->setChecked(true);
        } else if (const auto *parent = AppMenu::find(container);
                   parent && parent->kind == AppMenu::Group) {
            st->expanded.insert(container, true);
            Config::instance().settings().setValue(
                QStringLiteral("ui/appmenu_expanded/") + container, true);
        }
        // 等释放事件返回后再重建，避免销毁仍在处理鼠标事件的源行。
        QTimer::singleShot(0, this, [this, st]() {
            if (st->rebuildOutline)
                st->rebuildOutline();
            st->refresh();
            refreshAppMenuPreview(false);
        });
    };
    st->scroll->currentLayout = [st]() -> const AppMenu::Layout & { return st->layout; };
    drag->hover = [st, strip](const MenuEditor::DragItem &item, QPoint global) {
        strip->hover(item, global);
        st->scroll->hover(item, global);
    };
    drag->clear = [st, strip]() {
        strip->clearDrag();
        st->scroll->clear();
    };
    drag->drop = [st, strip, commitLayout](const MenuEditor::DragItem &item, QPoint global) {
        if (strip->rect().contains(strip->mapFromGlobal(global))) {
            strip->release(item, global);
        } else if (const auto next = st->scroll->release(item, global)) {
            commitLayout(*next, item);
        }
    };
    const auto promoteItem = [st, commitLayout](const QString &id) {
        if (const auto next = AppMenu::outlineDrop(st->layout, id, {}, true))
            commitLayout(*next, { id });
    };
    st->scroll->setWidget(body);
    tableLay->addWidget(st->scroll, 1);

    // —— 右侧常驻一级预览列 ——
    auto *previewHost = new QWidget(bodySplit);
    auto *previewHostLay = new QVBoxLayout(previewHost);
    previewHostLay->setContentsMargins(0, 0, 0, 0);
    previewHostLay->setSpacing(6);
    {
        // 右列头（规格 §3.1 / 图 01）：标题 + 一句用法 + 菜单小标题
        auto *title = new QLabel(tr("实时预览 · 毛玻璃右键菜单"), previewHost);
        title->setObjectName(QStringLiteral("appMenuPreviewTitle"));
        previewHostLay->addWidget(title);
        auto *hint = new QLabel(tr("点击预览项定位左侧卡片 · 点分组展开二级"), previewHost);
        hint->setObjectName(QStringLiteral("appMenuPreviewHint"));
        hint->setWordWrap(true);
        previewHostLay->addWidget(hint);
        // 小标题在短窗口隐藏（900/1068 的高度不足以同时容纳 15 行菜单）
        auto *captionHost = new QWidget(previewHost);
        captionHost->setObjectName(QStringLiteral("appMenuPreviewCaption"));
        auto *captionLay = new QVBoxLayout(captionHost);
        captionLay->setContentsMargins(0, 0, 0, 0);
        captionLay->setSpacing(0);
        captionLay->addSpacing(10);
        auto *caption = new QLabel(tr("查看器右键菜单"), captionHost);
        caption->setObjectName(QStringLiteral("appMenuPreviewHint"));
        captionLay->addWidget(caption);
        captionHost->hide();
        previewHostLay->addWidget(captionHost);
    }
    m_appMenuPreview = new AppMenuPreview(previewHost);
    m_appMenuPreview->setObjectName(QStringLiteral("appMenuPreview"));
    // 短窗口（900×660）时预览自身滚动，菜单行高与命中区不变
    auto *previewScroll = new QScrollArea(previewHost);
    previewScroll->setObjectName(QStringLiteral("appMenuPreviewScroll"));
    previewScroll->setFrameShape(QFrame::NoFrame);
    previewScroll->setWidgetResizable(true);
    previewScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    previewScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    previewScroll->viewport()->setAutoFillBackground(false);
    previewScroll->setStyleSheet(
        QStringLiteral("QScrollArea#appMenuPreviewScroll{background:transparent;border:0;}"));
    previewScroll->setWidget(m_appMenuPreview);
    previewHostLay->addWidget(previewScroll, 1);
    previewHost->setObjectName(QStringLiteral("appMenuPreviewColumn"));
    previewHost->setAttribute(Qt::WA_StyledBackground);
    previewHostLay->setContentsMargins(14, 16, 14, 14);
    bodySplitLay->addWidget(previewHost);

    pageLay->addWidget(bodySplit, 1);

    st->empty = new QLabel(tr("没有匹配的菜单项"), body);
    st->empty->setObjectName(QStringLiteral("appMenuDescription"));
    st->empty->setAlignment(Qt::AlignCenter);
    st->empty->setMinimumHeight(70);
    st->empty->hide();

    const auto buildRows = [=]() {
        while (QLayoutItem *li = bodyLay->takeAt(0))
            delete li;
        // 先清空索引再销毁旧行：删除带焦点控件会同步触发 focusChanged，
        // 回调里按 st->rows 查行；旧指针留在表里会踩到已释放内存。
        QVector<QPair<QWidget *, QWidget *>> oldWidgets;
        oldWidgets.reserve(st->rows.size());
        for (const OutlineRow &old : std::as_const(st->rows))
            oldWidgets.append({ old.cardGap, old.row });
        st->rows.clear();
        for (const auto &pair : std::as_const(oldWidgets)) {
            delete pair.first;
            delete pair.second;
        }
        bodyLay->addWidget(mainDrop);

        const AppMenu::Layout layout = st->layout;
        const int controlsWidthLocal = controlsWidth;

        auto makeRow = [&](const AppMenu::Node *node, const QString &parentId, int depth,
                           bool mainEntry) -> OutlineRow {
            OutlineRow item;
            item.id = QLatin1String(node->id);
            item.parentId = parentId;
            item.label = AppMenu::label(item.id);
            item.iconId = QLatin1String(node->icon);
            item.depth = depth;
            item.group = node->kind == AppMenu::Section || node->kind == AppMenu::Group;
            item.sectionSwitch = node->kind == AppMenu::Section;
            item.mainEntry = mainEntry;
            item.movable = node->kind != AppMenu::Section && node->kind != AppMenu::Group;
            item.summary = descFor(item.id, node->kind);
            if (depth == 0 && !item.mainEntry) {
                item.cardGap = new QWidget(body);
                item.cardGap->setFixedHeight(kOutlineCardGap);
            }
            item.row = new OutlineRowWidget(depth == 0 && !item.mainEntry, body, drag);
            if (item.mainEntry)
                item.row->setMinimumHeight(36);
            item.row->setObjectName(QStringLiteral("appMenuRow"));
            item.row->setProperty("appMenuId", item.id);
            item.row->setProperty("outlineGrip", item.mainEntry);
            item.row->setAccessibleName(item.label);
            auto *rowLayout = new QHBoxLayout(item.row);
            rowLayout->setContentsMargins(item.mainEntry ? 25 : kOutlineLeft + depth * kOutlineIndent,
                                          2, kOutlineRight, 2);
            rowLayout->setSpacing(kOutlineGap);

            item.nameCell = new QWidget(item.row);
            auto *nameLay = new QHBoxLayout(item.nameCell);
            nameLay->setContentsMargins(0, 0, 0, 0);
            nameLay->setSpacing(4);
            const bool hasChildren = !AppMenu::sortedChildren(item.id, layout).isEmpty();
            if (item.mainEntry) {
                // The grip occupies the disclosure column for first-level commands.
            } else if (item.sectionSwitch || !hasChildren) {
                nameLay->addSpacing(kOutlineChevronSize);
            } else {
                item.chev = new OutlineChevron(item.nameCell);
                nameLay->addWidget(item.chev);
                if (!st->expanded.contains(item.id)) {
                    st->expanded.insert(item.id, Config::instance().settings().value(
                        QStringLiteral("ui/appmenu_expanded/") + item.id, false).toBool());
                }
                connect(item.chev, &QAbstractButton::clicked, this, [st, id = item.id]() {
                    if (!st->query.isEmpty())
                        return;
                    const bool expanded = !st->isExpanded(id);
                    st->expanded.insert(id, expanded);
                    QSettings &settings = Config::instance().settings();
                    settings.setValue(QStringLiteral("ui/appmenu_expanded/") + id, expanded);
                    settings.sync();
                    st->refresh();
                });
            }
            item.icon = new QLabel(item.nameCell);
            item.icon->setFixedSize(16, 16);
            nameLay->addWidget(item.icon);
            item.name = new QLabel(item.label, item.nameCell);
            item.name->setObjectName(!item.mainEntry && (depth == 0 || node->kind == AppMenu::Group)
                                         ? QStringLiteral("appMenuBranchName")
                                         : QStringLiteral("appMenuName"));
            item.name->setWordWrap(!item.mainEntry);
            if (item.mainEntry) {
                item.name->setMinimumWidth(0);
                item.name->setToolTip(item.label);
            }
            nameLay->addWidget(item.name, 1);
            rowLayout->addWidget(item.nameCell);

            item.desc = new QLabel(item.summary, item.row);
            item.desc->setObjectName(QStringLiteral("appMenuDescription"));
            item.desc->setWordWrap(!item.mainEntry);
            if (item.mainEntry) {
                nameLay->setSpacing(7);
                nameLay->setStretchFactor(item.name, 0);
                nameLay->addWidget(item.desc, 0, Qt::AlignVCenter);
                nameLay->addStretch();
                rowLayout->setStretchFactor(item.nameCell, 1);
            } else {
                rowLayout->addWidget(item.desc, 1);
            }

            const bool canPin = !item.group && AppMenu::isQuickCandidate(item.id);
            const bool canPromoteLayout =
                !item.group && !item.mainEntry && AppMenu::canReparentNode(item.id);
            if (canPin || canPromoteLayout) {
                auto *actionHost = new QWidget(item.row);
                auto *actionLayout = new QHBoxLayout(actionHost);
                actionLayout->setContentsMargins(0, 0, 0, 0);
                actionLayout->setSpacing(4);
                QSizePolicy actionPolicy = actionHost->sizePolicy();
                actionPolicy.setRetainSizeWhenHidden(true);
                actionHost->setSizePolicy(actionPolicy);
                rowLayout->addWidget(actionHost);
                item.row->setQuickButton(actionHost);
                if (canPromoteLayout) {
                    auto *button = new QPushButton(tr("升一级"), actionHost);
                    button->setObjectName(QStringLiteral("quickPalettePill"));
                    button->setFixedHeight(24);
                    button->setCursor(Qt::PointingHandCursor);
                    button->setAccessibleName(tr("调整 %1 的菜单层级").arg(item.label));
                    actionLayout->addWidget(button);
                    item.promote = button;
                    connect(button, &QPushButton::clicked, this,
                            [promoteItem, id = item.id]() {
                        promoteItem(id);
                    });
                }
                if (canPin) {
                    auto *pin = new QPushButton(tr("放顶栏"), actionHost);
                    pin->setObjectName(QStringLiteral("quickPalettePill"));
                    pin->setFixedHeight(24);
                    pin->setCursor(Qt::PointingHandCursor);
                    pin->setAccessibleName(tr("将 %1 放入顶栏").arg(item.label));
                    pin->setToolTip(tr("点击添加，也可以将该行拖到顶部快捷格"));
                    actionLayout->addWidget(pin);
                    item.pinQuick = pin;
                    connect(pin, &QPushButton::clicked, this, [=, id = item.id]() {
                        QStringList next = Config::instance().appMenuQuickActions();
                        if (next.contains(id))
                            return;
                        if (next.size() < Config::instance().appMenuQuickMax()) {
                            next.append(id);
                            commitQuick(next, int(next.size()) - 1);
                            return;
                        }
                        QMenu slotsMenu(pin);
                        stylePicker(slotsMenu);
                        for (int i = 0; i < next.size(); ++i) {
                            QAction *action = slotsMenu.addAction(
                                tr("替换 %1").arg(AppMenu::quickLabel(next.at(i))));
                            action->setData(i);
                        }
                        if (QAction *chosen =
                                slotsMenu.exec(pin->mapToGlobal(QPoint(0, pin->height())))) {
                            const int slot = chosen->data().toInt();
                            next[slot] = id;
                            commitQuick(next, slot);
                        }
                    });
                }
            }

            // Reserve the same column on every row, including fixed commands.
            auto *control = new QWidget(item.row);
            auto *controlLay = new QVBoxLayout(control);
            controlLay->setContentsMargins(0, 0, 0, 0);
            rowLayout->addWidget(control, 0, Qt::AlignVCenter);
            if (AppMenu::ownsSwitch(*node)) {
                item.toggle = new PillToggle(control);
                item.toggle->setFluent(true);
                item.toggle->setLargeTrack(true);
                item.toggle->setProperty("appMenuId", item.id);
                item.toggle->setAccessibleName(tr("%1，可见性").arg(item.label));
                item.toggle->setChecked(Config::instance().appMenuOwnVisible(item.id));
                controlLay->addWidget(item.toggle, 0, Qt::AlignRight);
                connect(item.toggle, &PillToggle::toggled, this,
                        [this, st, id = item.id, toggle = item.toggle](bool on) {
                    QString error;
                    if (!writeValues({{QStringLiteral("appmenu/") + id, on}}, false, &error)) {
                        const QSignalBlocker blocker(toggle);
                        toggle->setChecked(Config::instance().appMenuOwnVisible(id));
                        QMessageBox::warning(this, tr("查看器右键菜单"), error);
                    }
                    st->refresh();
                    refreshAppMenuPreview(false);
                });
            } else if (item.id == QLatin1String("settings")) {
                // #124 小细节：锁定图标与「固定」紧凑成一组并整体靠右，右侧留 8px
                // 呼吸位（此前 label 带 stretch=1 且右对齐，图标被甩到最左、文字贴死
                // 右缘，看起来像两个不相干的东西）。
                auto *status = new QWidget(control);
                auto *statusLay = new QHBoxLayout(status);
                statusLay->setContentsMargins(0, 0, 8, 0);
                statusLay->setSpacing(4);
                statusLay->addStretch(1);
                auto *lock = new QLabel(status);
                lock->setObjectName(QStringLiteral("appMenuFixedLock"));
                lock->setFixedSize(12, 12);
                statusLay->addWidget(lock, 0, Qt::AlignVCenter);
                auto *label = new QLabel(tr("固定"), status);
                label->setObjectName(QStringLiteral("appMenuDescription"));
                label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
                label->setWordWrap(false);
                status->setToolTip(tr("「设置…」是恢复入口，不可隐藏"));
                statusLay->addWidget(label, 0, Qt::AlignVCenter);
                controlLay->addWidget(status);
                item.fixedStatus = status;
            }
            control->setFixedWidth(controlsWidthLocal);
            return item;
        };

        // 1) 一级主菜单：按布局顺序（含已提升的 Leaf / Fixed）。
        const auto mains = AppMenu::sortedChildren(QStringLiteral("main"), layout);
        for (const AppMenu::Node *node : mains) {
            const QString ep = AppMenu::effectiveParent(*node, layout);
            const QString parentId = ep == QLatin1String("main") ? QString() : ep;
            st->rows.append(makeRow(node, parentId, 0, true));
        }
        // 2) 根组（默认隐藏，由「显示分组总开关」显示）与分组卡片及其子项。
        const auto roots = AppMenu::sortedChildren(QString(), layout);
        for (const AppMenu::Node *root : roots) {
            OutlineRow sectionRow = makeRow(root, QString(), 0, false);
            st->rows.append(sectionRow);
            for (const AppMenu::Node *child : AppMenu::sortedChildren(sectionRow.id, layout)) {
                if (AppMenu::isMainEntryNode(*child, layout))
                    continue;
                if (child->kind != AppMenu::Group)
                    continue;
                OutlineRow groupRow = makeRow(child, sectionRow.id, 0, false);
                st->rows.append(groupRow);
                std::function<void(const QString &, int)> addChildren =
                    [&](const QString &parentId, int depth) {
                        for (const AppMenu::Node *sub : AppMenu::sortedChildren(parentId, layout)) {
                            if (AppMenu::isMainEntryNode(*sub, layout))
                                continue;
                            OutlineRow childRow = makeRow(sub, parentId, depth, false);
                            st->rows.append(childRow);
                            if (sub->kind == AppMenu::Parent)
                                addChildren(childRow.id, depth + 1);
                        }
                    };
                addChildren(groupRow.id, 1);
            }
        }
        // 稳定分区：一级主菜单在前，分组/子项居中，分组总开关行在后。
        const auto groups = std::stable_partition(st->rows.begin(), st->rows.end(),
            [](const OutlineRow &item) { return item.mainEntry; });
        std::stable_partition(groups, st->rows.end(),
            [](const OutlineRow &item) { return !item.sectionSwitch; });

        for (const OutlineRow &row : std::as_const(st->rows)) {
            if (row.cardGap)
                bodyLay->addWidget(row.cardGap);
            bodyLay->addWidget(row.row);
        }
        bodyLay->addSpacing(10);
        bodyLay->addWidget(st->sectionSwitches);
        bodyLay->addWidget(st->empty);
        bodyLay->addStretch();
        st->updateSearch();
        if (st->table->isVisible())
            st->updateColumns(st->table->width());
        if (st->installRowFilters)
            st->installRowFilters();
    };
    st->rebuildOutline = buildRows;
    buildRows();
    st->scroll->rowWidgetAt = [st](const QPoint &pos) -> OutlineRowWidget * {
        QWidget *viewport = st->scroll->viewport();
        for (const OutlineRow &item : std::as_const(st->rows)) {
            if (!item.row || !item.row->isVisible())
                continue;
            const QPoint topLeft = item.row->mapTo(viewport, QPoint(0, 0));
            if (QRect(topLeft, item.row->size()).contains(pos))
                return item.row;
        }
        return nullptr;
    };

    m_layoutAppMenuOutline = [st](int width) { st->updateColumns(width); };
    m_saveAppMenuScroll = [st]() -> std::function<void()> {
        const OutlineAnchor anchor = st->anchor();
        return [st, anchor]() { st->restoreAnchor(anchor); };
    };
    m_refreshAppMenuStyle = [st]() {
        st->searchIcon->setIcon(QIcon(MenuIcons::pixmap(QStringLiteral("search"),
                                                       UiStyle::fluent::descColor(), 14)));
        st->clearSearch->setIcon(QIcon(MenuIcons::pixmap(QStringLiteral("x"),
                                                        UiStyle::fluent::descColor(), 12)));
        st->refresh();
    };
    m_refreshAppMenuStyle();
    // 预览 → 大纲：展开祖先、滚入视口并聚焦对应行（只定位，不执行命令）
    if (auto *preview = qobject_cast<AppMenuPreview *>(m_appMenuPreview)) {
        preview->setLocalizeOutlineFn([st](const QString &id) {
            for (const OutlineRow &item : std::as_const(st->rows)) {
                if (item.id == id && item.mainEntry) {
                    st->mainHeader->setChecked(true);
                    break;
                }
            }
            // 临时展开祖先以带出目标行：只改内存，不写 INI，不覆盖用户的展开状态
            const auto parentOfLayout = [st](const QString &child) -> QString {
                const AppMenu::Node *n = AppMenu::find(child);
                return n ? AppMenu::effectiveParent(*n, st->layout) : QString();
            };
            for (QString p = parentOfLayout(id);
                 !p.isEmpty() && p != QLatin1String("main"); p = parentOfLayout(p)) {
                if (!st->expanded.value(p)) {
                    st->expanded.insert(p, true);
                }
            }
            st->refresh();
            for (const OutlineRow &item : std::as_const(st->rows)) {
                if (item.id == id) {
                    st->scroll->ensureWidgetVisible(item.row, 0, 2);
                    item.primaryControl()->setFocus(Qt::OtherFocusReason);
                    break;
                }
            }
        });
    }
    refreshAppMenuPreview();

    // Record the exact control before focus moves into the query, even for mouse entry.
    connect(qApp, &QApplication::focusChanged, page, [this, st](QWidget *old, QWidget *now) {
        const OutlineRow *oldRow = st->rowFor(old);
        const OutlineRow *newRow = st->rowFor(now);
        if (oldRow && oldRow != newRow)
            oldRow->row->setChildFocused(false);
        if (newRow)
            newRow->row->setChildFocused(true);
        if (st->query.isEmpty() && now == st->find) {
            if (const OutlineRow *row = st->rowFor(old)) {
                st->priorFocusId = row->id;
                st->priorFocus = old;
            } else {
                st->priorFocusId.clear();
                st->priorFocus.clear();
            }
        }
        if (const OutlineRow *row = st->rowFor(now); row) {
            if (keyboardInputMode()) {
                st->scroll->ensureWidgetVisible(row->row, 0, 2);
            }
            // 大纲选中 → 预览对应行轻量定位高亮（分组标题定位其首个可见入口）
            if (auto *preview = qobject_cast<AppMenuPreview *>(m_appMenuPreview)) {
                preview->highlightFromOutline(row->id);
            }
        }
    });

    connect(st->find, &QLineEdit::textChanged, this, [st](const QString &text) {
        st->clearSearch->setVisible(!text.isEmpty());
        const QString query = text.trimmed();
        if (query == st->query) {
            return;
        }
        if (st->query.isEmpty()) {
            st->priorAnchor = st->anchor();
            if (const OutlineRow *row = st->rowFor(QApplication::focusWidget())) {
                st->priorFocusId = row->id;
                st->priorFocus = QApplication::focusWidget();
            }
        }
        st->query = query;
        st->updateSearch();
        st->refresh();
        if (!query.isEmpty()) {
            st->scroll->verticalScrollBar()->setValue(0);
            return;
        }

        const QString priorId = std::exchange(st->priorFocusId, QString());
        const QPointer<QWidget> prior = std::exchange(st->priorFocus, {});
        const OutlineAnchor anchor = st->priorAnchor;
        // Expanding the original tree changes the scroll range after this input event.
        QTimer::singleShot(0, st->scroll, [st, priorId, prior, anchor]() {
            if (!st->query.isEmpty()) {
                return;
            }
            for (const OutlineRow &item : std::as_const(st->rows)) {
                if (item.id == priorId && item.row->isVisible()) {
                    QWidget *target = prior && prior->isEnabled() ? prior.data() : item.primaryControl();
                    target->setFocus(Qt::OtherFocusReason);
                    break;
                }
            }
            st->restoreAnchor(anchor);
        });
    });

    connect(reset, &QPushButton::clicked, this, [this, st, refreshQuick]() {
        if (!Config::instance().resetAppMenuVisibility()) {
            QMessageBox::warning(this, tr("查看器右键菜单"), tr("无法恢复默认菜单，配置未写入。"));
            return;
        }
        // #110：恢复默认菜单同时清掉 layout_order / layout_parent / promoted_actions，
        // 大纲按出厂顺序与层级重建，再刷新快捷区与右侧预览。
        st->layout = Config::instance().appMenuLayout();
        if (st->rebuildOutline)
            st->rebuildOutline();
        // 同一组复位也包含 config/appmenu/quick_actions：快捷区回到出厂五项
        // （打开 / 复制 / 重命名 / 删除 / 设置），槽位条与预览同步刷新。
        refreshQuick(-1);
        st->refresh();
        refreshAppMenuPreview(false);
    });

    struct KeyRelay : QObject {
        std::function<bool(QWidget *, QKeyEvent *)> handle;
        bool eventFilter(QObject *object, QEvent *event) override
        {
            return event->type() == QEvent::KeyPress
                   && handle(static_cast<QWidget *>(object), static_cast<QKeyEvent *>(event));
        }
    };
    auto *relay = new KeyRelay;
    relay->setParent(page);
    relay->handle = [st](QWidget *widget, QKeyEvent *event) {
        if (event->key() == Qt::Key_Escape && !st->find->text().isEmpty()) {
            st->find->clear();
            return true;
        }

        QVector<const OutlineRow *> visible;
        for (const OutlineRow &item : std::as_const(st->rows)) {
            if (item.row->isVisible()) {
                visible.append(&item);
            }
        }
        const auto focusRow = [st, &visible](qsizetype index) {
            if (index >= 0 && index < visible.size()) {
                const OutlineRow *item = visible.at(index);
                st->scroll->ensureWidgetVisible(item->row, 0, 2);
                item->primaryControl()->setFocus(Qt::OtherFocusReason);
            }
        };
        if (widget == st->find) {
            if (event->key() == Qt::Key_Down && !visible.isEmpty()) {
                focusRow(0);
                return true;
            }
            return false;
        }
        const OutlineRow *current = st->rowFor(widget);
        const qsizetype index = visible.indexOf(current);
        if (index < 0) {
            return false;
        }
        switch (event->key()) {
        case Qt::Key_Up:
            focusRow(index - 1);
            return true;
        case Qt::Key_Down:
            focusRow(index + 1);
            return true;
        case Qt::Key_Right:
            if (current->chev && current->chev->isEnabled() && !st->isExpanded(current->id)) {
                current->chev->click();
            } else if (index + 1 < visible.size() && visible.at(index + 1)->parentId == current->id) {
                focusRow(index + 1);
            }
            return true;
        case Qt::Key_Left:
            if (current->chev && current->chev->isEnabled() && st->isExpanded(current->id)) {
                current->chev->click();
            } else {
                for (qsizetype parent = index - 1; parent >= 0; --parent) {
                    if (visible.at(parent)->id == current->parentId) {
                        focusRow(parent);
                        break;
                    }
                }
            }
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Space:
            // Display-only rows consume Enter as well, so it cannot save the dialog.
            if (!event->isAutoRepeat()) {
                QWidget *target = widget == current->row ? current->primaryControl() : widget;
                if (auto *button = qobject_cast<QAbstractButton *>(target); button && button->isEnabled()) {
                    button->click();
                }
            }
            return true;
        default:
            return false;
        }
    };
    st->find->installEventFilter(relay);
    st->installRowFilters = [st, relay]() {
        for (const OutlineRow &item : std::as_const(st->rows)) {
            item.row->installEventFilter(relay);
            if (item.chev)
                item.chev->installEventFilter(relay);
            if (item.toggle)
                item.toggle->installEventFilter(relay);
        }
    };
    st->installRowFilters();
}
