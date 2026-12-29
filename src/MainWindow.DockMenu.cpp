#include "MainWindow.h"

#include "Chrome.h"
#include "CommandCatalog.h"
#include "CtxMenu.h"
#include "DockLayout.h"
#include "OverviewPanel.h"
#include "ThumbnailBrowser.h"
#include "ViewerMenuActions.h"

#include <QActionGroup>
#include <QApplication>
#include <QScreen>
#include <QTimer>

#include <optional>

namespace {

void popupAboveDock(QMenu *menu, const QPoint &anchor)
{
    QScreen *screen = QGuiApplication::screenAt(anchor);
    if (!screen)
        screen = menu->screen();
    const QSize size = menu->sizeHint();
    const QRect available = screen->availableGeometry().adjusted(8, 8, -8, -8);
    const int x = qBound(available.left(), anchor.x() - size.width() / 2,
                         qMax(available.left(), available.right() + 1 - size.width()));
    int y = anchor.y() - size.height() - 12;
    if (y < available.top())
        y = qMin(available.bottom() + 1 - size.height(), anchor.y() + 16);
    menu->popup(QPoint(x, qMax(y, available.top())));
}

} // namespace

void MainWindow::showJumpHistory(const QPoint &anchor)
{
    auto *menu = ViewerMenu::create(this, 224);
    menu->setProperty("dockOwnedPopup", true);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    populateJumpHistory(menu);
    popupAboveDock(menu, anchor);
}

// 总览内的「分组方式」单选菜单（2026-11-22 派单 §入口和初始值）：
// 三项单选、当前项打勾；当前分组项右侧标排序方向，再点它即反转。
// 菜单只从底栏同一格位弹出，不改按钮尺寸与位置。
void MainWindow::showOverviewGroupMenu()
{
    if (!m_overview || !m_overview->isVisible() || !m_control) {
        return;
    }
    auto *menu = new StyledMenu(this);
    UiStyle::polishMenu(menu);
    menu->setMinWidth(224);
    menu->setProperty("dockOwnedPopup", true);
    menu->setAttribute(Qt::WA_DeleteOnClose);

    auto *group = new QActionGroup(menu);
    group->setExclusive(true);

    const OverviewPanel::GroupMode current = m_overview->groupMode();
    const QString direction = m_overview->groupDirectionText();
    static const char *const kIcons[] = { "minus", "clock", "size" };
    const OverviewPanel::GroupMode modes[] = {
        OverviewPanel::GroupMode::None,
        OverviewPanel::GroupMode::Date,
        OverviewPanel::GroupMode::Size,
    };
    for (int i = 0; i < 3; ++i) {
        const OverviewPanel::GroupMode mode = modes[i];
        QAction *action = menu->addAction(OverviewPanel::groupTitle(mode));
        action->setCheckable(true);
        action->setChecked(mode == current);
        action->setProperty(CtxMenu::kIconProp, QLatin1String(kIcons[i]));
        // 排序方向只跟在当前分组项后面（不分组没有方向）。
        if (mode == current && !direction.isEmpty()) {
            action->setProperty(CtxMenu::kShortcutProp, direction);
        }
        group->addAction(action);
        // 点当前项 = 反转方向；点另一项 = 切过去并用该项初始方向（由 Panel 判定）。
        connect(action, &QAction::triggered, this, [this, mode]() {
            m_overview->selectGroupMode(mode);
        });
    }

    // 窄窗时同一入口会收进「更多」，此时按钮本身没有几何位置。
    QRect anchor = m_control->groupButtonRect();
    if (anchor.isEmpty())
        anchor = m_control->moreButtonRect();
    popupAboveDock(menu, m_control->mapToGlobal(anchor.center()));
}

void MainWindow::showDockMoreMenu(const QPoint &globalPos)
{
    // close() 同步触发 aboutToHide；由旧菜单自己的回调负责释放。
    if (m_dockMoreMenu)
        m_dockMoreMenu->close();
    if (!m_control || m_control->moreButtonRect().isEmpty())
        return;

    auto *menu = ViewerMenu::create(this, 232);
    menu->setProperty("dockOwnedPopup", true);
    if (m_control->hasCustomLayout()) {
        for (const auto &key : m_control->hiddenKeys())
            addDockButton(menu, key);
    } else {
        populateDefaultDockMenu(menu);
    }

    // 两种布局都可能给播放栏让位。逐帧仍用命令注册表中的动作。
    if (m_playBar && playBarEligible() && !m_playBar->isVisible()) {
        if (!menu->isEmpty())
            menu->addSeparator();
        QAction *toggle = menu->addAction(m_animPlaying ? tr("暂停") : tr("播放"));
        menu->setActionIcon(toggle, m_animPlaying ? "stop" : "play");
        connect(toggle, &QAction::triggered, this, &MainWindow::onPlayPause);
        addDockCommand(menu, Cmd::FramePrev, "chevron-left");
        addDockCommand(menu, Cmd::FrameNext, "chevron-right");
    }
    if (menu->isEmpty()) {
        menu->deleteLater();
        return;
    }

    m_dockMoreMenu = menu;
    connect(menu, &QMenu::aboutToHide, this, [this, menu]() {
        menu->deleteLater();
        if (m_dockMoreMenu != menu)
            return;
        m_dockMoreMenu = nullptr;
        // 等待 Qt 还原焦点；旧弹层不能抢走刚打开的新菜单或模态窗的焦点。
        QTimer::singleShot(0, this, [this]() {
            if (m_control && !m_dockMoreMenu && !QApplication::activePopupWidget()
                && !QApplication::activeModalWidget() && !m_control->moreButtonRect().isEmpty())
                m_control->focusMore();
        });
    });
    popupAboveDock(menu, globalPos);
}

void MainWindow::addDockCommand(StyledMenu *menu, const char *id, const char *icon)
{
    if (QAction *action = m_cmdActions.value(QString::fromLatin1(id)))
        ViewerMenu::addAction(menu, action, icon);
}

void MainWindow::addDockButton(StyledMenu *menu, const QString &key)
{
    using namespace DockLayout;
    const Entry *entry = DockLayout::find(key);
    if (!entry || entry->kind != Kind::Action)
        return;
    if (entry->cmd) {
        if (QAction *action = m_cmdActions.value(QString::fromLatin1(entry->cmd))) {
            ViewerMenu::addAction(menu, action, entry->icon);
            if (key == QLatin1String(Key::Info))
                menu->setActionLabel(action, QCoreApplication::translate("SettingsDialog", "图片信息"));
            return;
        }
    }

    const bool overview = m_overview && m_overview->isVisible();
    const char *icon = entry->icon;
    QString label;
    std::optional<bool> checked;
    if (key == QLatin1String(Key::Overview)) {
        label = QCoreApplication::translate("SettingsDialog", "图片总览");
        checked = overview;
    } else if (key == QLatin1String(Key::List)) {
        if (overview) {
            label = tr("分组方式…");
            icon = "sort";
        } else {
            label = QCoreApplication::translate("SettingsDialog", "缩略图栏");
            checked = m_browser && m_browser->isExpanded();
        }
    } else if (key == QLatin1String(Key::ZoomValue)) {
        label = tr("当前倍率 %1").arg(m_control->zoomText());
        icon = "zoom";
    } else if (key == QLatin1String(Key::Fullscreen)) {
        // 全屏是固定快捷键的直调命令。只显示键位，不注册第二份快捷键。
        label = tr("全屏 / 还原");
        if (const auto *cmd = CommandCatalog::find(QString::fromLatin1(Cmd::Fullscreen)))
            label += QLatin1Char('\t') + CommandCatalog::factoryKeys(*cmd).value(0);
    } else if (key == QLatin1String(Key::Borderless)) {
        label = m_pictureBorderless ? tr("退出无边框查看") : tr("无边框查看");
        checked = m_pictureBorderless.has_value();
    } else {
        return;
    }
    auto *action = menu->addAction(label);
    menu->setActionIcon(action, icon);
    if (checked.has_value()) {
        action->setCheckable(true);
        action->setChecked(*checked);
    }
    connect(action, &QAction::triggered, this, [this, key]() { onDockCommand(key); });
}

void MainWindow::populateDefaultDockMenu(StyledMenu *menu)
{
    using namespace DockLayout;
    const auto hidden = m_control->hiddenActionIds();
    if (hidden.contains(0)) {
        addDockButton(menu, QLatin1String(Key::Open));
        addDockButton(menu, QLatin1String(Key::Overview));
        addDockButton(menu, QLatin1String(Key::List));
        menu->addSeparator();
    }
    if (hidden.contains(3)) {
        auto *info = menu->addAction(tr("当前倍率 %1").arg(m_control->zoomText()));
        info->setEnabled(false);
        menu->setActionIcon(info, "zoom");
        addDockCommand(menu, Cmd::ZoomOut, "subtract");
        addDockCommand(menu, Cmd::ZoomFit, "fit-window");
        addDockCommand(menu, Cmd::ZoomActual, "frame");
        addDockCommand(menu, Cmd::ZoomIn, "add");
        menu->addSeparator();
    }
    if (hidden.contains(6)) {
        addDockCommand(menu, Cmd::RotateLeft, "rotate");
        addDockCommand(menu, Cmd::RotateRight, "rotate-cw");
        addDockButton(menu, QLatin1String(Key::Fullscreen));
        addDockButton(menu, QLatin1String(Key::Borderless));
        menu->addSeparator();
    }

    addDockCommand(menu, Cmd::PagePrev, "chevron-left");
    addDockCommand(menu, Cmd::PageNext, "chevron-right");
    auto *jump = ViewerMenu::addSubmenu(menu, tr("跳转…"), "shuffle");
    addDockCommand(jump, Cmd::PagePrev10, "chevron-left");
    addDockCommand(jump, Cmd::PageNext10, "chevron-right");
    addDockCommand(jump, Cmd::PageFirst, "first");
    addDockCommand(jump, Cmd::PageLast, "last");
    addDockCommand(jump, Cmd::FolderPrev, "folder-prev");
    addDockCommand(jump, Cmd::FolderNext, "folder-next");
}

void MainWindow::onDockCommand(const QString &key)
{
    using namespace DockLayout;
    if (key == QLatin1String(Key::Overview)) {
        toggleOverview();
    } else if (key == QLatin1String(Key::List)) {
        if (m_overview && m_overview->isVisible())
            showOverviewGroupMenu();
        else
            toggleBrowserPanel();
    } else if (key == QLatin1String(Key::ZoomValue)) {
        onZoomCapsuleToggle();
    } else if (key == QLatin1String(Key::Borderless)) {
        togglePictureBorderless();
    } else if (key == QLatin1String(Key::SaveLossless)) {
        trySaveLossless();
    } else {
        const QString id = commandId(key);
        if (!id.isEmpty())
            triggerCommand(id);
    }
}
