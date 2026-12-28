#pragma once

#include "Config.h"
#include "MenuOutlineWidgets.h"
#include "PillToggle.h"
#include "SettingsDialog.h"

#include <QAction>
#include <QCheckBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>

namespace MenuEditor {

constexpr int kOutlineIndent = 18;
constexpr int kOutlineChevronSize = 24;
constexpr int kOutlineLeft = 4;
constexpr int kOutlineRight = 2;
constexpr int kOutlineScrollWidth = 10;
constexpr int kOutlineGap = 6;

inline void drawDisclosure(QPainter &p, const QPointF &center, bool expanded)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(center);
    if (expanded)
        p.rotate(90);
    p.setPen(Qt::NoPen);
    p.setBrush(UiStyle::fluent::descColor());
    p.drawPolygon(QPolygonF({{-2.5, -4}, {3, 0}, {-2.5, 4}}));
    p.restore();
}

// 与分组使用同一折叠指示，避免依赖字体是否提供向下的特殊符号。
class OutlineMainButton : public QAbstractButton
{
public:
    explicit OutlineMainButton(QWidget *parent) : QAbstractButton(parent)
    {
        setObjectName(QStringLiteral("appMenuMainDrop"));
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setCheckable(true);
        setChecked(true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setFixedHeight(kOutlineHeaderHeight);

        auto *line = new QHBoxLayout(this);
        line->setContentsMargins(kOutlineLeft + kOutlineChevronSize + 4, 0, 10, 0);
        line->setSpacing(4);
        m_icon = new QLabel(this);
        m_icon->setFixedSize(16, 16);
        m_title = new QLabel(SettingsDialog::tr("一级主菜单"), this);
        m_title->setObjectName(QStringLiteral("appMenuBranchName"));
        m_count = new QLabel(this);
        m_count->setObjectName(QStringLiteral("appMenuQuickMeta"));
        for (auto *label : {m_icon, m_title, m_count}) {
            label->setAttribute(Qt::WA_TransparentForMouseEvents);
            line->addWidget(label);
        }
        line->addStretch();
    }

    void setSummary(int count, bool filtering)
    {
        m_filtering = filtering;
        m_icon->setPixmap(MenuIcons::pixmap(QStringLiteral("text-bullet-list"),
                                           UiStyle::fluent::textColor(), 16));
        m_count->setText(SettingsDialog::tr("%1 个项目").arg(count));
        setAccessibleName(m_title->text() + u' ' + m_count->text());
        setAccessibleDescription(filtering
            ? SettingsDialog::tr("查找期间沿匹配路径展开")
            : isChecked() ? SettingsDialog::tr("已展开") : SettingsDialog::tr("已收起"));
        setToolTip(filtering ? accessibleDescription()
                            : SettingsDialog::tr("点击展开或收起，也可拖入命令将它放到一级菜单末尾"));
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const auto bounds = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool expanded = isChecked() || m_filtering;
        drawOutlineCard(p, bounds, true, !expanded, false, underMouse() && !m_filtering, false);
        if (property("dropActive").toBool()) {
            p.setPen(QPen(UiStyle::apple::accentColor(), 1.5));
            p.setBrush(UiStyle::apple::accentSoftColor());
            p.drawRoundedRect(bounds.adjusted(0.75, 0.75, -0.75, -0.75), 9, 9);
        }
        if (hasFocus() && property("kbFocus").toBool()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(UiStyle::fluent::focus()), 2));
            p.drawRoundedRect(bounds.adjusted(3, 2, -3, -2), 5, 5);
        }
        drawDisclosure(p, QPointF(kOutlineLeft + kOutlineChevronSize / 2, height() / 2.0), expanded);
    }

    void nextCheckState() override
    {
        if (!m_filtering)
            QAbstractButton::nextCheckState();
    }

private:
    QLabel *m_icon;
    QLabel *m_title;
    QLabel *m_count;
    bool m_filtering = false;
};

class OutlineChevron : public QAbstractButton
{
public:
    explicit OutlineChevron(QWidget *parent) : QAbstractButton(parent)
    {
        setObjectName(QStringLiteral("outlineChevron"));
        setFixedSize(kOutlineChevronSize, kOutlineChevronSize);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setCheckable(true);
    }

    void setExpanded(bool expanded, const QString &label, bool filtering)
    {
        const QSignalBlocker blocker(this);
        setChecked(expanded);
        setProperty("expanded", expanded);
        setAccessibleName(label);
        setAccessibleDescription(filtering
            ? SettingsDialog::tr("查找期间沿匹配路径展开")
            : expanded ? SettingsDialog::tr("已展开") : SettingsDialog::tr("已收起"));
        setToolTip(accessibleDescription());
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF target = QRectF(rect()).adjusted(2, 2, -2, -2);
        if (underMouse() && isEnabled()) {
            p.setPen(Qt::NoPen);
            p.setBrush(UiStyle::fluent::hoverColor());
            p.drawRoundedRect(target, 4, 4);
        }
        if (hasFocus() && property("kbFocus").toBool()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(UiStyle::fluent::focus()), 2));
            p.drawRoundedRect(target, 4, 4);
        }
        drawDisclosure(p, QPointF(width() / 2.0, height() / 2.0), isChecked());
    }

    // The saved or filtered tree is the source of the checked state.
    void nextCheckState() override {}
};

struct OutlineRow {
    QString id;
    QString parentId;
    QString label;
    QString iconId;
    QString summary;
    bool group = false;
    bool sectionSwitch = false;
    bool mainEntry = false;
    bool movable = false;
    int depth = 0;
    OutlineRowWidget *row = nullptr;
    QWidget *nameCell = nullptr;
    OutlineChevron *chev = nullptr;
    QLabel *icon = nullptr;
    QLabel *name = nullptr;
    QLabel *desc = nullptr;
    QWidget *cardGap = nullptr;
    QWidget *fixedStatus = nullptr;
    PillToggle *toggle = nullptr;
    QPushButton *pinQuick = nullptr;
    QPushButton *promote = nullptr;

    QWidget *primaryControl() const
    {
        if (toggle && toggle->isEnabled()) {
            return toggle;
        }
        if (chev && chev->isEnabled()) {
            return chev;
        }
        return row;
    }
};

struct OutlineAnchor {
    // 搜索期间排序会重建所有行。清除搜索时按稳定命令 ID 找到新的控件。
    QString id;
    int offset = 0;
};

inline QString highlightedOutlineLabel(const QString &label, const QString &query)
{
    QString html;
    qsizetype start = 0;
    for (qsizetype match = label.indexOf(query, 0, Qt::CaseInsensitive); match >= 0;
         match = label.indexOf(query, start, Qt::CaseInsensitive)) {
        html += label.mid(start, match - start).toHtmlEscaped();
        html += QStringLiteral("<span style=\"background-color:%1;font-weight:600\">%2</span>")
                    .arg(QLatin1String(UiStyle::fluent::searchWord()),
                         label.mid(match, query.size()).toHtmlEscaped());
        start = match + query.size();
    }
    return html + label.mid(start).toHtmlEscaped();
}

struct OutlineState {
    QVector<OutlineRow> rows;
    AppMenu::Layout layout;
    QHash<QString, bool> expanded;
    QSet<QString> searchPath;
    QSet<QString> searchAncestors;
    QString query;
    QString priorFocusId;
    QPointer<QWidget> priorFocus;
    OutlineAnchor priorAnchor;
    QFrame *table = nullptr;
    OutlineScroll *scroll = nullptr;
    QLineEdit *find = nullptr;
    QLabel *count = nullptr;
    QLabel *empty = nullptr;
    QLabel *nameHead = nullptr;
    QAction *searchIcon = nullptr;
    QAction *clearSearch = nullptr;
    OutlineMainButton *mainHeader = nullptr;
    QCheckBox *sectionSwitches = nullptr;
    std::function<void()> installRowFilters;
    std::function<void()> rebuildOutline;

    const OutlineRow *rowFor(const QWidget *widget) const
    {
        for (const OutlineRow &item : rows) {
            if (item.row == widget || (widget && item.row->isAncestorOf(widget))) {
                return &item;
            }
        }
        return nullptr;
    }

    bool isExpanded(const QString &id) const
    {
        return query.isEmpty() ? expanded.value(id) : searchAncestors.contains(id);
    }

    OutlineAnchor anchor() const
    {
        const int top = scroll->verticalScrollBar()->value();
        for (const OutlineRow &item : rows) {
            if (!item.row->isHidden() && item.row->y() + item.row->height() > top) {
                return {item.id, item.row->y() - top};
            }
        }
        return {};
    }

    void restoreAnchor(const OutlineAnchor &anchor) const
    {
        scroll->widget()->layout()->activate();
        for (const OutlineRow &item : rows) {
            if (item.id == anchor.id && !item.row->isHidden()) {
                scroll->verticalScrollBar()->setValue(item.row->y() - anchor.offset);
                break;
            }
        }
    }

    // 排序、还原或改变查询后都要沿当前布局重新展开命中项的祖先。
    void updateSearch()
    {
        searchPath.clear();
        searchAncestors.clear();
        int hits = 0;
        if (!query.isEmpty()) {
            for (const OutlineRow &item : std::as_const(rows)) {
                if (!item.label.contains(query, Qt::CaseInsensitive))
                    continue;
                ++hits;
                searchPath.insert(item.id);
                QString parent = item.parentId;
                while (!parent.isEmpty() && parent != QLatin1String("main")
                       && !searchAncestors.contains(parent)) {
                    searchPath.insert(parent);
                    searchAncestors.insert(parent);
                    const auto *node = AppMenu::find(parent);
                    if (!node)
                        break;
                    parent = AppMenu::effectiveParent(*node, layout);
                }
            }
        }
        count->setText(query.isEmpty() ? QString() : SettingsDialog::tr("%1 项匹配").arg(hits));
        empty->setVisible(!query.isEmpty() && hits == 0);
    }

    void updateColumns(int tableWidth) const
    {
        const int nameWidth = (tableWidth - 2) * 48 / 100;
        nameHead->setFixedWidth(nameWidth - 9);
        for (const OutlineRow &item : rows) {
            if (!item.mainEntry)
                item.nameCell->setFixedWidth(nameWidth - item.depth * kOutlineIndent);
        }
    }

    void refresh() const
    {
        const Config &config = Config::instance();
        // 顶部快捷区与正文互斥，已加入顶栏的项目在大纲内只读。
        const QStringList quickIds = config.appMenuQuickActions();
        int mainCount = 0;
        bool mainMatches = false;
        for (const OutlineRow &item : rows) {
            bool visible = query.isEmpty() || searchPath.contains(item.id);
            if (item.sectionSwitch && query.isEmpty())
                visible = sectionSwitches->isChecked();
            if (item.mainEntry) {
                mainMatches |= visible;
                visible = visible && (!query.isEmpty() || mainHeader->isChecked());
            }
            QString disabledBy;
            for (QString parent = item.parentId;
                 !parent.isEmpty() && parent != QLatin1String("main");) {
                const AppMenu::Node *ancestor = AppMenu::find(parent);
                if (ancestor && ancestor->kind != AppMenu::Section)
                    visible = visible && isExpanded(parent);
                if (disabledBy.isEmpty() && ancestor
                    && !config.appMenuOwnVisible(parent)) {
                    disabledBy = AppMenu::label(parent);
                }
                if (!ancestor)
                    break;
                const QString next = AppMenu::effectiveParent(*ancestor, layout);
                if (next == parent)
                    break;
                parent = next;
            }
            const bool inactive = !disabledBy.isEmpty();
            const bool groupOff = item.group && !config.appMenuOwnVisible(item.id);
            const bool inQuick = !item.group
                                 && AppMenu::isQuickCandidate(item.id)
                                 && AppMenu::bodyHiddenByQuick(quickIds, item.id);
            if (item.mainEntry && !inQuick && !inactive && config.appMenuOwnVisible(item.id))
                ++mainCount;
            const bool promoted = AppMenu::isPromotedToMain(item.id, layout);
            item.row->setQuickAvailable(!inQuick && (item.pinQuick || item.promote));
            item.row->setDragEnabled(!inQuick && !inactive && item.movable);
            // 不让快捷项落入关闭的分组后从两处同时消失。单个命令关闭不影响相邻排序。
            item.row->setDropEnabled(!inactive && !groupOff);
            if (item.pinQuick) {
                item.pinQuick->setEnabled(!inactive);
            }
            if (item.promote) {
                item.promote->setEnabled(!inactive);
                item.promote->setText(promoted ? SettingsDialog::tr("还原") : SettingsDialog::tr("升一级"));
            }
            QString summary = item.summary;
            if (inQuick) {
                if (!summary.isEmpty())
                    summary += u' ';
                summary += SettingsDialog::tr("此项由顶部快捷栏管理。");
            } else if (promoted) {
                summary = SettingsDialog::tr("已升至一级主菜单");
            } else if (groupOff) {
                summary = SettingsDialog::tr("总开关已关闭，可展开查看子项。");
            }
            item.desc->setText(inQuick ? SettingsDialog::tr("已在顶栏")
                              : promoted ? SettingsDialog::tr("已升一级")
                              : groupOff ? SettingsDialog::tr("已关闭") : QString());
            if (item.mainEntry) {
                item.desc->setVisible(!item.desc->text().isEmpty());
                if (item.desc->property("quickBadge").toBool() != inQuick) {
                    item.desc->setProperty("quickBadge", inQuick);
                    item.desc->style()->unpolish(item.desc);
                    item.desc->style()->polish(item.desc);
                }
            }
            item.row->setToolTip(summary);
            const bool hit = !query.isEmpty() && item.label.contains(query, Qt::CaseInsensitive);
            item.row->setVisible(visible);
            if (item.cardGap)
                item.cardGap->setVisible(visible);
            item.row->setMatchHit(hit);
            item.name->setTextFormat(hit ? Qt::RichText : Qt::PlainText);
            item.name->setText(hit ? highlightedOutlineLabel(item.label, query) : item.label);
            item.name->setEnabled(!inactive && !inQuick);
            item.desc->setEnabled(!inactive);
            if (item.fixedStatus) {
                item.fixedStatus->setEnabled(!inactive);
                auto *lock = item.fixedStatus->findChild<QLabel *>(QStringLiteral("appMenuFixedLock"));
                lock->setPixmap(MenuIcons::pixmap(QStringLiteral("lock"),
                    inactive ? QColor(UiStyle::fluent::outlineDisabled())
                             : UiStyle::fluent::descColor(), 12));
            }

            const bool danger = item.id == QLatin1String("delete_file")
                                || item.id == QLatin1String("group_danger");
            const QColor iconColor = inactive || inQuick ? QColor(UiStyle::fluent::outlineDisabled())
                                     : danger ? QColor(UiStyle::fluent::outlineDanger())
                                              : UiStyle::fluent::textColor();
            item.icon->setPixmap(MenuIcons::pixmap(item.iconId, iconColor, 16));
            const QString level = SettingsDialog::tr("第 %1 级").arg(item.depth + 1);
            const QString reason = inactive ? SettingsDialog::tr("「%1」已关闭").arg(disabledBy)
                                            : summary;
            item.row->setAccessibleDescription(reason.isEmpty() ? level : level + u'，' + reason);
            if (item.chev) {
                item.chev->setExpanded(isExpanded(item.id),
                    SettingsDialog::tr("%1，%2，展开或收起").arg(item.label, level), !query.isEmpty());
                item.chev->setEnabled(query.isEmpty());
            }
            if (item.toggle) {
                // 新增快捷项可能会同时开启原先关闭的命令。同步控件时不能再次写盘。
                const QSignalBlocker blocker(item.toggle);
                item.toggle->setChecked(config.appMenuOwnVisible(item.id));
                item.toggle->setEnabled(!inactive && !inQuick);
                item.toggle->setAccessibleDescription(item.row->accessibleDescription());
                item.toggle->setToolTip(inactive || inQuick ? reason : QString());
            }
            item.row->setFocusPolicy(item.primaryControl() == item.row
                                         ? Qt::StrongFocus : Qt::ClickFocus);
        }
        mainHeader->setVisible(mainMatches || query.isEmpty());
        mainHeader->setSummary(mainCount, !query.isEmpty());
        OutlineRowWidget *last = nullptr;
        for (const OutlineRow &item : rows) {
            if (item.row->isHidden())
                continue;
            if (last)
                last->setCardBottom(!item.mainEntry && item.depth == 0);
            if (item.cardGap)
                item.cardGap->setVisible(last || !mainHeader->isHidden());
            last = item.row;
        }
        if (last)
            last->setCardBottom(true);
        // 保留列表视口的可用高度。全部折叠或搜索结果很少时，行后的弹簧
        // 吸收剩余空间，不能把多余高度分给吸顶搜索框和快捷图标栏。
    }
};

} // namespace MenuEditor
