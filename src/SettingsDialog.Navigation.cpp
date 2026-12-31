#include "SettingsDialog.h"
#include "SettingsMetrics.h"
#include "Config.h"
#include "SettingsNavigation.h"

#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedWidget>
#include <QStyle>
#include <QVBoxLayout>

#include <utility>

// 按显示顺序登记。名称用于 --smoke 和测试，不随翻译变化。
// 只有通用页立即建内容，其余页在首次进入或搜索时调用登记的构建函数。
void SettingsDialog::registerPages()
{
    auto *general = addPage("general", tr("通用"), NavGlyph::Gear);
    m_buildPage = general;
    buildGeneralPage(general);
    m_buildPage = nullptr;
    collectPageKeys(0, 0, 0, 0, 0);
    m_pageBuilt[0] = true;
    addPage("browse", tr("浏览"), NavGlyph::Eye, &SettingsDialog::buildViewPage);

    m_themePageIndex = m_pages.size();
    addPage("appearance", tr("主题与材质"), NavGlyph::Image,
            &SettingsDialog::buildThemeMaterialPage, /*startGroup=*/true);
    addPage("dock", tr("底栏与工具栏"), NavGlyph::Dock, &SettingsDialog::buildDockToolbarPage);
    addPage("picture", tr("画面信息"), NavGlyph::Picture, &SettingsDialog::buildPictureInfoPage);

    addPage("render", tr("渲染与画质"), NavGlyph::Doc,
            &SettingsDialog::buildRenderQualityPage, /*startGroup=*/true);
    addPage("cache", tr("缓存与载入"), NavGlyph::Cache, &SettingsDialog::buildCacheLoadPage);

    m_keyboardPageIndex = m_pages.size();
    addPage("keyboard", tr("键盘"), NavGlyph::Keyboard,
            &SettingsDialog::buildKeyboardPage, /*startGroup=*/true);
    addPage("mouse", tr("鼠标与滚轮"), NavGlyph::Mouse, &SettingsDialog::buildMousePage);
    m_appMenuPageIndex = m_pages.size();
    m_appMenuPage = addPage("rightclick", tr("查看器右键菜单"), NavGlyph::ContextMenu,
                            &SettingsDialog::buildAppMenuSections);
    m_tabs.at(m_appMenuPageIndex)->setProperty("quickSlotCount", Config::instance().appMenuQuickMax());

    addPage("windows", tr("Windows 集成"), NavGlyph::Link,
            &SettingsDialog::buildWindowsPage, /*startGroup=*/true);
    m_extPageIndex = m_pages.size();
    addPage("extensions", tr("扩展"), NavGlyph::More, &SettingsDialog::buildExtensionsPage);
    m_aboutPageIndex = m_pages.size();
    addPage("about", tr("关于"), NavGlyph::Info, &SettingsDialog::buildAboutPage);
}

QWidget *SettingsDialog::addPage(const char *id, const QString &title, NavGlyph icon,
                                 PageBuilder builder, bool startGroup)
{
    const int index = m_pages.size();

    auto *scroll = new QScrollArea(m_stack);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // 稳定滚动条占位：竖向滚动条常驻（不需要时 handle 透明），长页与短页切换
    // 时内容列可用宽度一致，等效 CSS scrollbar-gutter: stable，不产生横向跳动。
    const bool outline = index == m_appMenuPageIndex;
    scroll->setVerticalScrollBarPolicy(outline ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAlwaysOn);
    auto *verticalBar = scroll->verticalScrollBar();
    const auto updateScrollBar = [verticalBar](int minimum, int maximum) {
        const bool hasRange = maximum > minimum;
        if (verticalBar->isEnabled() != hasRange)
            verticalBar->setEnabled(hasRange);
    };
    connect(verticalBar, &QScrollBar::rangeChanged, scroll, updateScrollBar);
    updateScrollBar(verticalBar->minimum(), verticalBar->maximum());

    // #110 原型：滚动区铺满正文（滚动条贴正文右缘，等效 scrollbar-gutter: stable），
    // 内容列是滚动区里的一个居中限宽 widget——构建器拿到的是内容列，不是宿主。
    auto *host = new QWidget;
    auto *hostLay = new QHBoxLayout(host);
    const int pad = outline ? 0 : SettingsMetrics::kGenColumnPadX;
    hostLay->setContentsMargins(pad, 0, pad, 0);
    hostLay->setSpacing(0);
    scroll->setWidget(host);

    auto *page = new QWidget(host);
    page->setObjectName(QStringLiteral("contentColumn"));
    // 所有页面共用 v2 外壳：卡片 / 行 / 字号 / 控件列都由这枚标记命中。
    page->setProperty("fluent", QStringLiteral("v2"));
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, SettingsMetrics::kGenPaneBottom);
    v->setSpacing(0);
    // 直接使用视口扣除滚动条和边距后的宽度。单个限宽项居中，
    // QBoxLayout 会按它最终的宽度测量换行高度，缩放时无需逐页回写像素值。
    page->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    if (!outline)
        page->setMaximumWidth(SettingsMetrics::kGenContentMaxW);
    hostLay->addWidget(page, 1);
    m_stack->addWidget(scroll);

    m_pages.append(page);
    m_pageBuilders.append(builder);
    m_pageBuilt.append(false);
    m_pageKeys.append(QStringList());

    // 侧栏 5 组：组首之前插一枚可隐藏的 10px 留白，留白正中画 1px 发丝线
    // （基础 / 外观 / 图像与性能 / 交互 / 系统与关于），不写组标题（#110 定稿）。
    if (startGroup) {
        auto *gap = new QFrame(m_navLayout->parentWidget());
        gap->setObjectName(QStringLiteral("navGroupGap"));
        gap->setFixedHeight(NavItemButton::GroupSpacing);
        m_navLayout->addWidget(gap);
        m_navGroupGaps.insert(index, gap);
    }
    auto *btn = new NavItemButton(title, icon, m_navLayout->parentWidget());
    btn->setObjectName(QStringLiteral("navItem"));
    btn->setProperty("settingsPageId", QLatin1String(id));
    btn->setCheckable(true);
    btn->setCursor(Qt::PointingHandCursor);
    btn->ensurePolished();
    btn->setFixedHeight(NavItemButton::RowHeight);
    connect(btn, &QPushButton::clicked, this, [this, index]() { selectPage(index); });
    m_navLayout->addWidget(btn);
    m_tabs.append(btn);

    return page;
}

// ---------------------------------------------------------------------------
// 侧栏搜索：按设置名 / 分组名 / 选项文字匹配，命中页签保留并跳转
// ---------------------------------------------------------------------------

void SettingsDialog::buildSearchIndex()
{
    m_pageSearchIndex.clear();
    m_pageSearchIndex.resize(m_pages.size());
    for (int i = 0; i < m_pages.size(); ++i)
        rebuildPageSearchIndex(i);
}

void SettingsDialog::rebuildPageSearchIndex(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    if (m_pageSearchIndex.size() < m_pages.size())
        m_pageSearchIndex.resize(m_pages.size());
    {
        QWidget *page = m_pages.at(index);
        QStringList parts{m_tabs.at(index)->text()};
        for (QLabel *lab : page->findChildren<QLabel *>()) {
            const QString name = lab->objectName();
            if (name == QLatin1String("rowLabel")
                || name == QLatin1String("rowDesc")
                || name == QLatin1String("sectionTitle")
                || name == QLatin1String("pageTitle")
                || name == QLatin1String("pageDesc")
                || name == QLatin1String("pageHint")) {
                parts << lab->text();
            }
        }
        for (QComboBox *combo : page->findChildren<QComboBox *>()) {
            for (int i = 0; i < combo->count(); ++i)
                parts << combo->itemText(i);
        }
        for (QPushButton *btn : page->findChildren<QPushButton *>())
            parts << btn->text();
        // 2026-11-17 注释精简：说明搬进 tooltip 后关键词仍要被搜到，所以把设置行
        // 及其子控件的 tooltip 一并入索引（页脚 setNote 本就不在索引内）。
        for (QWidget *row : page->findChildren<QWidget *>(QStringLiteral("settingRow"))) {
            parts << row->toolTip();
            for (QWidget *w : row->findChildren<QWidget *>())
                parts << w->toolTip();
        }
        m_pageSearchIndex[index] = parts.join(QStringLiteral(" ")).toLower();
    }
}

void SettingsDialog::selectFirstVisiblePage()
{
    for (int i = 0; i < m_tabs.size(); ++i) {
        if (!m_tabs[i]->isHidden()) {
            selectPage(i);
            return;
        }
    }
}

void SettingsDialog::filterNavigation(const QString &text)
{
    const QString term = text.trimmed().toLower();
    bool any = false;
    for (int i = 0; i < m_tabs.size(); ++i) {
        const bool hit = term.isEmpty() || m_pageSearchIndex.value(i).contains(term);
        m_tabs[i]->setVisible(hit);
        any = any || hit;
    }
    if (m_searchEmpty)
        m_searchEmpty->setVisible(!term.isEmpty() && !any);
    // 分隔线只落在两个非空组之间。组边界由登记页面时插入的留白决定。
    QWidget *gap = nullptr;
    bool previousResults = false;
    for (int i = 0; i < m_tabs.size(); ++i) {
        if (auto *next = m_navGroupGaps.value(i)) {
            gap = next;
            gap->hide();
        }
        if (m_tabs.at(i)->isHidden())
            continue;
        if (gap && previousResults)
            gap->show();
        gap = nullptr;
        previousResults = true;
    }
    // 当前页被过滤掉时跳到第一个命中页，避免右侧停在「无匹配」的旧页。
    if (!term.isEmpty() && any) {
        const int cur = m_stack ? m_stack->currentIndex() : 0;
        if (cur >= 0 && cur < m_tabs.size() && m_tabs[cur]->isHidden())
            selectFirstVisiblePage();
    }
    // #110：跨 13 页高亮命中行（原型 .ap-row.search-hit）。按行标题 / 说明匹配，
    // 清空搜索即移除全部高亮；页面未构建时 ensureAllPagesBuilt 已先行补齐。
    for (QWidget *page : std::as_const(m_pages)) {
        if (!page)
            continue;
        for (QWidget *row : page->findChildren<QWidget *>(QStringLiteral("settingRow"))) {
            QString title;
            QString desc;
            if (auto *lab = row->findChild<QLabel *>(QStringLiteral("rowLabel")))
                title = lab->text();
            if (auto *d = row->findChild<QLabel *>(QStringLiteral("rowDesc")))
                desc = d->text();
            const bool hit = !term.isEmpty()
                             && (title.toLower().contains(term)
                                 || desc.toLower().contains(term));
            if (row->property("searchHit").toBool() == hit)
                continue;
            row->setProperty("searchHit", hit);
            row->style()->unpolish(row);
            row->style()->polish(row);
            row->update();
        }
    }
}
