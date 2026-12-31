#include "MainWindow.h"
#include "Config.h"
#include "CtxMenu.h"
#include "ImageCanvas.h"
#include "MenuCatalog.h"
#include "MenuIcons.h"
#include "MenuPresentation.h"
#include "MetadataPanel.h"
#include "OverviewPanel.h"
#include "StyledMenu.h"
#include "UiStyle.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QTimer>

#include <functional>

QMenu *MainWindow::buildContextMenu()
{
    // #110 / #115 查看器右键菜单：顺序 / 层级 / 顶栏快捷区全部由 AppMenu 布局
    // （config/appmenu/layout_order + layout_parent，旧版 promoted_actions 兼容）
    // 驱动，设置页里的同卡拖排、跨分组升降级与 5/6 格顶栏在真实菜单中 100% 生效。
    // 可见性唯一来源 config/appmenu/*；空分组自动隐藏、无相邻/末尾分隔线；
    // 顶部快捷图标栏下方 1px 分割线由 CtxMenu 自绘保留。
    const Config &cfg = Config::instance();
    const auto context = appMenuContext();
    const bool hasImage = context.hasImage;
    const AppMenu::Layout layout = cfg.appMenuLayout();
    const auto shortcuts = appMenuShortcutOverrides();

    auto *menu = new CtxMenu(this);
    menu->setMinWidth(CtxMenu::kContextMenuWidth);

    // —— 组装助手 ——
    // 显示属性只写动态属性；label/shortcut 传空串 = 沿用动作自身文字/键位。
    auto decorate = [](QAction *a, const char *iconId, const QString &label,
                       const QString &shortcut, bool radio, bool danger) {
        a->setProperty(CtxMenu::kIconProp, QLatin1String(iconId));
        if (!label.isEmpty()) {
            a->setProperty(CtxMenu::kLabelProp, label);
        }
        a->setProperty(CtxMenu::kShortcutProp, shortcut);
        if (radio) {
            a->setProperty(CtxMenu::kRadioProp, true);
        }
        if (danger) {
            a->setProperty(CtxMenu::kDangerProp, true);
        }
    };
    // 展示型命令行（行为仍挂既有槽；真实键位留在原 QAction 上，这里只展示）
    auto cmd = [decorate](QMenu *m, const char *iconId, const QString &label,
                          const QString &shortcut, const std::function<void()> &fn,
                          bool danger) -> QAction * {
        QAction *a = m->addAction(QString());
        QObject::connect(a, &QAction::triggered, a, [fn]() { fn(); });
        decorate(a, iconId, label, shortcut, false, danger);
        return a;
    };
    // 子菜单：先填充，非空才挂进父级（空组整个入口省略）
    auto newSub = [menu]() -> StyledMenu * {
        auto *m = new StyledMenu(menu);
        m->setMinWidth(220);   // #105：右键子菜单 238 → 220
        return m;
    };
    // —— 顶部快捷区（5/6 格，顺序与内容来自 config/appmenu/quick_actions）——
    const auto quickIds = AppMenu::visibleQuickIds(cfg, layout);
    QList<QAction *> quick;
    auto addQuick = [&](const QString &id) -> QAction * {
        const AppMenu::Node *node = AppMenu::find(id);
        if (!node) {
            return nullptr;
        }
        const QString label = AppMenu::label(id);
        QAction *a = new QAction(menu);
        a->setText(label);
        decorate(a, node->icon, label, AppMenu::shortcut(id, shortcuts), false,
                 id == QLatin1String("delete_file"));
        a->setProperty(CtxMenu::kQuickLabelProp, AppMenu::quickLabel(id));
        a->setProperty(CtxMenu::kIdProp, id);
        if (id == QLatin1String("open_image")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onOpen(); });
        } else if (id == QLatin1String("copy_clipboard")) {
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { onCopyToClipboard(); });
        } else if (id == QLatin1String("rename_file")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onRename(); });
        } else if (id == QLatin1String("delete_file")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onDeleteFile(); });
        } else if (id == QLatin1String("settings")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onSettings(); });
        } else if (id == QLatin1String("always_on_top")) {
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { toggleAlwaysOnTop(); });
            a->setCheckable(true);
            a->setChecked(actualTopmost());
        } else if (id == QLatin1String("image_info")) {
            a->setCheckable(true);
            a->setChecked(m_metadata->isVisible());
            QObject::connect(a, &QAction::triggered, this, [this]() {
                actToggleMeta->setChecked(!m_metadata->isVisible());
            });
        } else if (id == QLatin1String("locate_file")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onLocateFile(); });
            a->setEnabled(!m_currentPath.isEmpty());
        } else if (id == QLatin1String("copy_path")) {
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { onCopyImagePath(); });
        } else if (id == QLatin1String("copy_file")) {
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { onCopyImageFile(); });
        } else if (id == QLatin1String("rot_left")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onRotateLeft(); });
        } else if (id == QLatin1String("rot_right")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onRotateRight(); });
        } else if (id == QLatin1String("view_actual")) {
            a->setCheckable(true);
            a->setChecked(actActualSize->isChecked());
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { actActualSize->trigger(); });
        } else if (id == QLatin1String("view_fit")) {
            a->setCheckable(true);
            a->setChecked(actFit->isChecked());
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { actFit->trigger(); });
        } else if (id == QLatin1String("print")) {
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { actPrint->trigger(); });
        } else if (id == QLatin1String("wallpaper")) {
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { actWallpaper->trigger(); });
        } else {
            delete a;
            return nullptr;
        }
        if (!hasImage && AppMenu::needsImage(id))
            a->setEnabled(false);
        quick.append(a);
        return a;
    };

    syncViewModeActions();
    for (const auto &id : quickIds)
        addQuick(id);

    const auto fileActions = appMenuFileActions();
    auto createAction = [&](QMenu *m, const QString &id) -> QAction * {
        const AppMenu::Node *n = AppMenu::find(id);
        if (!n)
            return nullptr;
        const auto key = AppMenu::shortcut(id, shortcuts);
        // 菜单专用动作和已有的 QAction 共用同一份图标、标识及键位。
        const auto addCommand = [&](const std::function<void()> &fn) {
            auto *action = cmd(m, n->icon, AppMenu::label(id), key, fn, false);
            action->setProperty(CtxMenu::kIdProp, id);
            return action;
        };
        const auto reuse = [&](QAction *action, const QString &label, bool radio = false) {
            m->addAction(action);
            decorate(action, n->icon, label, key, radio, id == QLatin1String("delete_file"));
            action->setProperty(CtxMenu::kIdProp, id);
            return action;
        };
        // 空窗口显示禁用副本，避免改写同一动作在快捷键和其他菜单里的可用性。
        if (!hasImage && AppMenu::needsImage(id)) {
            auto *a = addCommand([] {});
            a->setEnabled(false);
            return a;
        }
        if (id == QLatin1String("open_image")) {
            return addCommand([this]() { onOpen(); });
        }
        if (id == QLatin1String("select_image")) {
            return addCommand([this]() { onPageSelect(); });
        }
        if (id == QLatin1String("locate_file")) {
            auto *a = addCommand([this]() { onLocateFile(); });
            a->setEnabled(!m_currentPath.isEmpty());
            return a;
        }
        if (id == QLatin1String("image_info")) {
            QAction *a = m->addAction(QString());
            a->setCheckable(true);
            a->setChecked(m_metadata->isVisible());
            QObject::connect(a, &QAction::triggered, this, [this]() {
                actToggleMeta->setChecked(!m_metadata->isVisible());
            });
            decorate(a, n->icon, AppMenu::label(id), key, false, false);
            a->setProperty(CtxMenu::kIdProp, id);
            return a;
        }
        if (id == QLatin1String("copy_clipboard")) {
            return reuse(actCopyToClipboard, QString());
        }
        if (id == QLatin1String("copy_exif")) {
            return addCommand([this]() { onCopyExif(); });
        }
        if (id == QLatin1String("copy_path")) {
            return addCommand([this]() { onCopyImagePath(); });
        }
        if (id == QLatin1String("copy_visible")) {
            return addCommand([this]() { onCopyVisibleImage(); });
        }
        if (id == QLatin1String("copy_file")) {
            return addCommand([this]() { onCopyImageFile(); });
        }
        if (id == QLatin1String("rename_file")) {
            return addCommand([this]() { onRename(); });
        }
        if (id == QLatin1String("always_on_top")) {
            actAlwaysOnTop->setChecked(actualTopmost());
            return reuse(actAlwaysOnTop, QString());
        }
        if (id == QLatin1String("nav_next")) {
            return reuse(actNext, AppMenu::label(id));
        }
        if (id == QLatin1String("nav_prev")) {
            return reuse(actPrev, AppMenu::label(id));
        }
        if (id == QLatin1String("nav_first")) {
            return reuse(actFirst, AppMenu::label(id));
        }
        if (id == QLatin1String("nav_last")) {
            return reuse(actLast, AppMenu::label(id));
        }
        if (id == QLatin1String("nav_next10")) {
            return reuse(actNext10, AppMenu::label(id));
        }
        if (id == QLatin1String("nav_prev10")) {
            return reuse(actPrev10, AppMenu::label(id));
        }
        if (id == QLatin1String("nav_rand_back")) {
            return addCommand([this]() { onJumpRandom(true); });
        }
        if (id == QLatin1String("nav_rand_fwd")) {
            return addCommand([this]() { onJumpRandom(false); });
        }
        if (id == QLatin1String("nav_folder_next")) {
            return reuse(actNextFolder, AppMenu::label(id));
        }
        if (id == QLatin1String("nav_folder_prev")) {
            return reuse(actPrevFolder, AppMenu::label(id));
        }
        if (id == QLatin1String("sort_name") || id == QLatin1String("sort_time")
            || id == QLatin1String("sort_size") || id == QLatin1String("sort_type")) {
            const int sortMode = cfg.sortMode();
            QAction *a = id == QLatin1String("sort_name") ? actSortName
                       : id == QLatin1String("sort_time") ? actSortTime
                       : id == QLatin1String("sort_size") ? actSortSize : actSortType;
            const int wantMode = id == QLatin1String("sort_name") ? 0
                               : id == QLatin1String("sort_time") ? 1
                               : id == QLatin1String("sort_size") ? 2 : 3;
            a->setChecked(sortMode == wantMode);
            return reuse(a, AppMenu::label(id), true);
        }
        if (id == QLatin1String("sort_desc")) {
            actSortDesc->setChecked(cfg.sortDescending());
            return reuse(actSortDesc, AppMenu::label(id));
        }
        if (id == QLatin1String("view_actual")) {
            return reuse(actActualSize, AppMenu::label(id), true);
        }
        if (id == QLatin1String("view_fit")) {
            return reuse(actFit, AppMenu::label(id), true);
        }
        if (id == QLatin1String("view_fitwidth")) {
            return reuse(actFitWidth, AppMenu::label(id), true);
        }
        if (id == QLatin1String("view_two_l2r")) {
            return reuse(actTwoL2R, AppMenu::label(id));
        }
        if (id == QLatin1String("view_two_r2l")) {
            return reuse(actTwoR2L, AppMenu::label(id));
        }
        if (id == QLatin1String("view_pano")) {
            return addCommand([this]() { onOpenPano(); });
        }
        if (id == QLatin1String("view_gif_play")) {
            return addCommand([this]() { onPlayPause(); });
        }
        if (id == QLatin1String("view_live_play")) {
            return addCommand([this]() { onOpenLive(); });
        }
        if (id == QLatin1String("view_live_export")) {
            return addCommand([this]() { onExportLiveVideo(); });
        }
        if (id == QLatin1String("zoom_in")) {
            return addCommand([this]() { onZoomIn(); });
        }
        if (id == QLatin1String("zoom_out")) {
            return addCommand([this]() { onZoomOut(); });
        }
        if (id == QLatin1String("zoom_lock")) {
            actZoomLock->setChecked(m_zoomLocked);
            return reuse(actZoomLock, AppMenu::label(id));
        }
        if (id == QLatin1String("zoom_100")) {
            return addCommand([this]() { setZoomMode(0); });
        }
        if (id == QLatin1String("zoom_in1"))
            return addCommand([this]() { actZoomStepIn->trigger(); });
        if (id == QLatin1String("zoom_out1"))
            return addCommand([this]() { actZoomStepOut->trigger(); });
        if (id == QLatin1String("group_raw_jpg")) {
            QAction *a = m->addAction(QString());
            a->setCheckable(true);
            a->setChecked(cfg.groupRawJpg());
            QObject::connect(a, &QAction::toggled, this,
                             [this](bool on) { onToggleGroupRawJpg(on); });
            decorate(a, n->icon, AppMenu::label(id), key, false, false);
            a->setProperty(CtxMenu::kIdProp, id);
            return a;
        }
        if (id == QLatin1String("group_show_raw")) {
            QAction *a = m->addAction(QString());
            a->setCheckable(true);
            a->setChecked(cfg.groupShowRaw());
            a->setEnabled(cfg.groupRawJpg());
            QObject::connect(a, &QAction::triggered, this,
                             [this](bool on) { onToggleGroupShowRaw(on); });
            decorate(a, n->icon, AppMenu::label(id), key, false, false);
            a->setProperty(CtxMenu::kIdProp, id);
            return a;
        }
        if (id == QLatin1String("interp_bilinear")) {
            actInterpFast->setChecked(m_interpMode == 0);
            return reuse(actInterpFast, QString(), true);
        }
        if (id == QLatin1String("interp_bicubic")) {
            actInterpSmooth->setChecked(m_interpMode == 1);
            return reuse(actInterpSmooth, QString(), true);
        }
        if (id == QLatin1String("interp_lanczos")) {
            actInterpLanczos->setChecked(m_interpMode == 2);
            return reuse(actInterpLanczos, QString(), true);
        }
        if (id == QLatin1String("fx_negative")) {
            actNegative->setChecked(m_negative);
            return reuse(actNegative, QString());
        }
        if (id == QLatin1String("fx_gamma")) {
            return addCommand([this]() { onGamma(); });
        }
        if (id == QLatin1String("fx_flipv")) {
            return reuse(actFlipV, QString());
        }
        if (id == QLatin1String("fx_fliph")) {
            return reuse(actFlipH, QString());
        }
        if (id == QLatin1String("rot_none")) {
            QAction *a = m->addAction(QString());
            a->setCheckable(true);
            a->setChecked(m_netRotation == 0 && !m_flipH && !m_flipV);
            QObject::connect(a, &QAction::triggered, this, [this]() { resetGeometry(); });
            decorate(a, n->icon, AppMenu::label(id), key, false, false);
            a->setProperty(CtxMenu::kIdProp, id);
            return a;
        }
        if (id == QLatin1String("rot_left")) {
            return addCommand([this]() { onRotateLeft(); });
        }
        if (id == QLatin1String("rot_right")) {
            return addCommand([this]() { onRotateRight(); });
        }
        if (id == QLatin1String("rot_180")) {
            return addCommand([this]() { rotateImage(180); });
        }
        if (id == QLatin1String("fx_none")) {
            return reuse(actEffectNone, QString(), true);
        }
        if (id == QLatin1String("fx_soften")) {
            return reuse(actEffectSoften, QString(), true);
        }
        if (id == QLatin1String("fx_sharpen")) {
            return reuse(actEffectSharpen, QString(), true);
        }
        if (auto *action = fileActions.value(id)) {
            auto *a = addCommand([action]() { action->trigger(); });
            a->setEnabled(action->isEnabled());
            return a;
        }
        if (id == QLatin1String("convert_image")) {
            // 只选中右击的当前图片。Ctrl+T 与汉堡菜单保留整目录的批量入口。
            auto *a = addCommand([this, path = m_currentPath]() {
                if (path == m_currentPath && canConvertCurrentImage())
                    openImageConverter({path});
            });
            a->setEnabled(canConvertCurrentImage());
            return a;
        }
        if (id == QLatin1String("delete_file")) {
            return reuse(actDelete, AppMenu::label(id));
        }
        if (id == QLatin1String("settings")) {
            QAction *a = addCommand([this]() { onSettings(); });
            a->setProperty(CtxMenu::kLockProp, true);
            return a;
        }
        if (id == QLatin1String("about")) {
            return reuse(actAbout, QString());
        }
        if (id == QLatin1String("close_window") || id == QLatin1String("quit")) {
            // #85：等菜单执行栈返回后再关窗，保留未保存设置的询问。
            return addCommand([this]() { QTimer::singleShot(0, this, &QWidget::close); });
        }
        return nullptr;
    };

    auto attachSubmenu = [&](StyledMenu *sub, const QString &id) {
        QAction *ma = menu->addMenu(sub);
        const AppMenu::Node *n = AppMenu::find(id);
        ma->setText(AppMenu::label(id));
        if (n) {
            ma->setProperty(CtxMenu::kIconProp, QLatin1String(n->icon));
        }
        ma->setProperty(CtxMenu::kIdProp, id);
        UiStyle::polishSubmenu(sub, /*rounded=*/true);
    };

    const auto entries = AppMenu::bodyEntries(cfg, layout, quickIds, context);
    bool haveBodyItem = false;
    QString lastSection;
    auto ensureSectionSeparator = [&](const QString &sec) {
        if (!haveBodyItem || sec == lastSection) {
            return;
        }
        const QList<QAction *> acts = menu->actions();
        if (!acts.isEmpty() && !acts.constLast()->isSeparator()
            && !CtxMenu::isQuickSpacer(acts.constLast())) {
            menu->addSeparator();
        }
    };
    for (const auto &entry : entries) {
        const QString &sec = entry.section;
        if (!entry.node) {
            ensureSectionSeparator(sec);
            auto *action = cmd(menu, "square", m_pictureBorderless ? tr("退出无边框") : tr("无边框模式"),
                               QString(), [this]() { togglePictureBorderless(); }, false);
            action->setProperty(CtxMenu::kIdProp, QString(AppMenu::kBorderlessId));
            menu->setHintId(action, "borderless");
        } else if (!entry.children.isEmpty()) {
            auto *sub = newSub();
            for (const auto &child : entry.children) {
                if (child.separatorBefore)
                    sub->addSeparator();
                createAction(sub, QLatin1String(child.node->id));
            }
            if (sub->actions().isEmpty()) {
                sub->deleteLater();
                continue;
            }
            ensureSectionSeparator(sec);
            attachSubmenu(sub, QLatin1String(entry.node->id));
        } else {
            ensureSectionSeparator(sec);
            if (!createAction(menu, QLatin1String(entry.node->id)))
                continue;
        }
        haveBodyItem = true;
        lastSection = sec;
    }

    // 兜底清理：首尾与相邻多余分隔线（正常情况下构造阶段已保证不存在）。
    {
        bool previousSeparator = true;
        for (QAction *action : menu->actions()) {
            if (action->isSeparator() && previousSeparator) {
                menu->removeAction(action);
            } else {
                previousSeparator = action->isSeparator();
            }
        }
        const QList<QAction *> actions = menu->actions();
        if (!actions.isEmpty() && actions.constLast()->isSeparator()) {
            menu->removeAction(actions.constLast());
        }
    }

    menu->setQuickActions(quick);
    UiStyle::polishMenu(menu);
    return menu;
}

namespace {
// 应用内右键菜单「是否有可显示项」（派单 2026-11-20 Q6）：递归跳过分隔线，
// 子菜单以其内部非空为准；五个根组全关时会得到「空壳 + 空快捷行」，此时不弹。
// #92：顶部快捷区占位动作（CtxMenu::kQuickSpacerProp）不是可见项，必须跳过，
// 否则根组全关时会被它判成「有内容」而弹出空面板。
bool appMenuHasVisibleItem(QMenu *m)
{
    for (QAction *a : m->actions()) {
        if (!a || a->isSeparator() || !a->isVisible() || CtxMenu::isQuickSpacer(a)) {
            continue;
        }
        if (QMenu *sub = a->menu()) {
            if (appMenuHasVisibleItem(sub)) {
                return true;
            }
            continue;
        }
        return true;
    }
    return false;
}

// 探针/遍历用：去掉顶部快捷区占位后的动作视图，下标语义与旧版一致
//（旧的 padding-top 方案里 actions() 本来就没有这一项）。
} // namespace

void MainWindow::contextMenuEvent(QContextMenuEvent *event)
{
    // 右键已被映射成别的动作时，画布按下已经派发过，这里不再弹菜单；
    // 映射成 context_menu 或 none 时照旧弹菜单。
    const QString rightAct = Config::instance().mouseRightAction();
    if (rightAct != QLatin1String("none") && rightAct != QLatin1String("context_menu")) {
        return;
    }
    QMenu *menu = buildContextMenu();
    // 空菜单守卫（派单 2026-11-20 Q6）：设置页允许把五个根组全部关闭，
    // 此时菜单只剩空壳/分隔线。为空则静默返回，不出现空面板；其余行为
    // （快捷键、Esc、级联）不受影响。
    if (!appMenuHasVisibleItem(menu)) {
        menu->deleteLater();
        return;
    }
    menu->exec(event->globalPos());
    menu->deleteLater();
}
