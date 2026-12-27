#include "DockEditor.h"

#include "DockDragController.h"
#include "DockLabels.h"
#include "DockPalette.h"
#include "DockPreviewBar.h"

#include <QBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QKeyEvent>

DockEditor::DockEditor(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("dockEditor"));
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(14, 14, 14, 12);
    layout->setSpacing(10);

    // 预览舞台（原型 .ap-dock-stage）：card-sub 底 + 发丝描边 + 10px 圆角。
    auto *stage = new QWidget(this);
    stage->setObjectName(QStringLiteral("dockStage"));
    stage->setAttribute(Qt::WA_StyledBackground, true);
    auto *stageLay = new QVBoxLayout(stage);
    stageLay->setContentsMargins(14, 14, 14, 13);
    stageLay->setSpacing(8);

    auto *previewScroll = new QScrollArea(stage);
    previewScroll->setObjectName(QStringLiteral("dockPreviewScroll"));
    previewScroll->setFrameShape(QFrame::NoFrame);
    previewScroll->setWidgetResizable(true);
    previewScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    previewScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    previewScroll->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    previewScroll->setFocusPolicy(Qt::NoFocus);
    previewScroll->setStyleSheet(QStringLiteral("QScrollArea{background:transparent;border:0;}"));
    previewScroll->viewport()->setStyleSheet(QStringLiteral("background:transparent;"));
    auto *preview = new DockPreviewBar(previewScroll);
    previewScroll->setWidget(preview);
    previewScroll->setFixedHeight(preview->sizeHint().height());
    auto *bar = previewScroll->horizontalScrollBar();
    connect(bar, &QScrollBar::rangeChanged, previewScroll,
            [previewScroll, preview, bar](int minimum, int maximum) {
        previewScroll->setFixedHeight(preview->sizeHint().height()
            + (maximum > minimum ? bar->sizeHint().height() : 0));
    });
    m_preview = preview;
    m_scroll = previewScroll;
    stageLay->addWidget(previewScroll);
    layout->addWidget(stage);

    // 选中栏（原型 .ap-dock-selbar）：名称 + 固定结构说明 + 移出底栏。
    auto *selBar = new QWidget(this);
    selBar->setObjectName(QStringLiteral("dockSelBar"));
    selBar->setAttribute(Qt::WA_StyledBackground, true);
    auto *selLay = new QHBoxLayout(selBar);
    selLay->setContentsMargins(10, 5, 10, 5);
    selBar->setMinimumHeight(36);
    selLay->setSpacing(10);
    auto *selText = new QLabel(selBar);
    selText->setObjectName(QStringLiteral("dockSelText"));
    selText->setWordWrap(true);
    selLay->addWidget(selText, 1);
    auto *selRemove = new QPushButton(tr("移出底栏"), selBar);
    selRemove->setObjectName(QStringLiteral("dockSelRemove"));
    selRemove->setCursor(Qt::PointingHandCursor);
    selRemove->setFixedHeight(24);
    selRemove->setAutoDefault(false);
    selRemove->hide();
    selLay->addWidget(selRemove, 0, Qt::AlignVCenter);
    layout->addWidget(selBar);

    m_selection = selText;
    m_remove = selRemove;
    m_palette = new DockPalette(this);
    layout->addWidget(m_palette);

    m_preview->onSelection = [this]() { refreshSelection(); };
    m_preview->onChange = [this](const DockEdit::Change &next) { commit(next); };
    m_palette->onAdd = [this](const QString &key) {
        if (const auto next = DockEdit::add(state().order, key))
            commit(*next);
    };
    connect(m_remove, &QPushButton::clicked, this, [this]() {
        const int index = state().selected;
        if (const auto next = DockEdit::remove(state().order, { state().order.value(index), index }))
            commit(*next);
    });
    new DockDragController(m_scroll, m_preview, m_palette);

    load({});
}

// 仅接收编辑器内子控件未处理的组合键，不抢占搜索框或其他页面的编辑操作。
void DockEditor::keyPressEvent(QKeyEvent *event)
{
    if (event->matches(QKeySequence::Undo))
        restore(m_undo, m_redo);
    else if (event->matches(QKeySequence::Redo))
        restore(m_redo, m_undo);
    else
        return QWidget::keyPressEvent(event);
    event->accept();
}

const DockEdit::Change &DockEditor::state() const
{
    return m_preview->state();
}

void DockEditor::load(const QStringList &custom)
{
    m_undo.clear();
    m_redo.clear();
    const auto clean = DockLayout::customOrder(custom);
    showState({ clean.isEmpty() ? DockLayout::defaultOrder() : clean });
    m_scroll->horizontalScrollBar()->setValue(0);
}

void DockEditor::setStyleKey(const QString &key)
{
    m_preview->setStyleKey(key);
}

void DockEditor::resetOrder()
{
    commit({ DockLayout::defaultOrder() });
    m_scroll->horizontalScrollBar()->setValue(0);
}

void DockEditor::refreshIcons()
{
    m_palette->refreshIcons();
    m_preview->update();
}

void DockEditor::commit(const DockEdit::Change &next)
{
    if (next.order == state().order) {
        showState(next);
        return;
    }
    if (apply && !apply(next.order))
        return;
    if (m_undo.size() == 32)
        m_undo.removeFirst();
    m_undo.append(state());
    m_redo.clear();
    showState(next);
    m_preview->setFocus(Qt::OtherFocusReason);
}

void DockEditor::restore(History &from, History &to)
{
    if (from.isEmpty() || (apply && !apply(from.last().order)))
        return;
    to.append(state());
    showState(from.takeLast());
}

void DockEditor::showState(const DockEdit::Change &next)
{
    m_preview->setState(next);
    m_palette->setOrder(next.order);
    refreshSelection();
}

void DockEditor::refreshSelection()
{
    const int index = state().selected;
    const QString &key = state().order.value(index);
    const QString name = dockKeyLabel(key);
    const bool removable = DockEdit::canRemove(state().order, index);
    m_remove->setVisible(removable);
    if (index < 0) {
        m_selection->setText(tr("点工具栏上的图标可查看名称；左右拖动调整顺序，拖回下方可用区即移除。"));
    } else if (key == QLatin1String(DockLayout::Key::Lock)) {
        m_selection->setText(tr("已选中：%1（固定在末端，不可移除）").arg(name));
    } else if (key == QLatin1String(DockLayout::Key::Pager)) {
        m_selection->setText(tr("已选中：%1（固定结构，不可移除）").arg(name));
    } else if (!removable) {
        m_selection->setText(tr("已选中：%1（请至少保留一个功能按钮）").arg(name));
    } else {
        m_selection->setText(tr("已选中：%1 · 左右拖动可换位，或拖到下方可用区移除").arg(name));
    }
    m_preview->setAccessibleDescription(m_selection->text());
}
