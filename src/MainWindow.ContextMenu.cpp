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
    const bool hasImage = !m_currentImage.isNull() || previewPixelsPending();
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
    auto cmdStr = [&cmd](QMenu *m, const QString &id, const QString &shortcut,
                         const std::function<void()> &fn, bool danger = false) -> QAction * {
        const AppMenu::Node *n = AppMenu::find(id);
        QAction *a = cmd(m, n ? n->icon : "info", AppMenu::label(id), shortcut, fn, danger);
        a->setProperty(CtxMenu::kIdProp, id);
        return a;
    };
    // 子菜单：先填充，非空才挂进父级（空组整个入口省略）
    auto newSub = [this, menu]() -> StyledMenu * {
        auto *m = new StyledMenu(menu);
        m->setMinWidth(220);   // #105：右键子菜单 238 → 220
        return m;
    };
    // 复用既有动作（勾选/禁用/键位真实）；radio = 单选点标记；id = 探针按 id 寻址
    auto reuse = [decorate](QMenu *m, QAction *a, const char *iconId, const QString &label,
                            const QString &shortcut, bool radio,
                            const char *id) -> QAction * {
        m->addAction(a);
        decorate(a, iconId, label, shortcut, radio, false);
        if (id) {
            a->setProperty(CtxMenu::kIdProp, QLatin1String(id));
        }
        return a;
    };

    auto vis = [&cfg, &layout](const QString &id) {
        return cfg.appMenuVisible(id, layout);
    };

    // —— 顶部快捷区（5/6 格，顺序与内容来自 config/appmenu/quick_actions）——
    QStringList quickIds;
    QList<QAction *> quick;
    auto addQuick = [&](const QString &id) -> QAction * {
        const AppMenu::Node *node = AppMenu::find(id);
        if (!node) {
            return nullptr;
        }
        const QString label = AppMenu::label(id);
        QAction *a = new QAction(menu);
        a->setText(label);
        decorate(a, node->icon, label, shortcuts.value(id, AppMenu::shortcut(id)), false,
                 id == QLatin1String("delete_file"));
        a->setProperty(CtxMenu::kQuickLabelProp, AppMenu::quickLabel(id));
        a->setProperty(CtxMenu::kIdProp, id);
        if (id == QLatin1String("open_image")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onOpen(); });
        } else if (id == QLatin1String("copy_clipboard")) {
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { onCopyToClipboard(); });
            a->setEnabled(hasImage);
        } else if (id == QLatin1String("rename_file")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onRename(); });
            a->setEnabled(hasImage);
        } else if (id == QLatin1String("delete_file")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onDeleteFile(); });
            a->setEnabled(hasImage);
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
            a->setEnabled(hasImage);
            QObject::connect(a, &QAction::triggered, this, [this]() {
                actToggleMeta->setChecked(!m_metadata->isVisible());
            });
        } else if (id == QLatin1String("locate_file")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onLocateFile(); });
        } else if (id == QLatin1String("copy_path")) {
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { onCopyImagePath(); });
            a->setEnabled(hasImage);
        } else if (id == QLatin1String("copy_file")) {
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { onCopyImageFile(); });
            a->setEnabled(hasImage);
        } else if (id == QLatin1String("rot_left")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onRotateLeft(); });
        } else if (id == QLatin1String("rot_right")) {
            QObject::connect(a, &QAction::triggered, a, [this]() { onRotateRight(); });
        } else if (id == QLatin1String("view_actual")) {
            syncViewModeActions();
            a->setCheckable(true);
            a->setChecked(actActualSize->isChecked());
            QObject::connect(a, &QAction::triggered, a,
                             [this]() { actActualSize->trigger(); });
        } else if (id == QLatin1String("view_fit")) {
            syncViewModeActions();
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
        quickIds << id;
        quick.append(a);
        return a;
    };

    const int quickMax = cfg.appMenuQuickMax();
    for (const QString &id : cfg.appMenuQuickActions()) {
        if (quick.size() >= quickMax) {
            break;
        }
        if (!cfg.appMenuQuickVisible(id, layout)) {
            continue;
        }
        if (id == QLatin1String("copy_clipboard") && !cfg.contextCopy()) {
            continue;
        }
        addQuick(id);
    }

    const bool liveNow = hasLivePhotoForMenu();
    const bool contextCopy = cfg.contextCopy();
    // 正文可见性：目录开关 × 祖先总开关 × 快捷区去重 × 特殊情况
    auto bodyVisible = [&](const QString &id) -> bool {
        if (!vis(id)) {
            return false;
        }
        if (AppMenu::bodyHiddenByQuick(quickIds, id)) {
            return false;
        }
        return AppMenu::availableInBody(id, contextCopy, liveNow);
    };

    // —— 单个目录节点 → QAction（挂进给定菜单；id 全路径共用同一份行为实现）——
    syncViewModeActions();
    auto createAction = [&](QMenu *m, const QString &id) -> QAction * {
        const AppMenu::Node *n = AppMenu::find(id);
        if (!n) {
            return nullptr;
        }
        if (id == QLatin1String("open_image")) {
            return cmdStr(m, id, shortcuts.value(id), [this]() { onOpen(); });
        }
        if (id == QLatin1String("select_image")) {
            return cmdStr(m, id, QStringLiteral("Enter"), [this]() { onPageSelect(); });
        }
        if (id == QLatin1String("locate_file")) {
            return cmdStr(m, id, QStringLiteral("Ctrl+Enter"), [this]() { onLocateFile(); });
        }
        if (id == QLatin1String("image_info")) {
            QAction *a = m->addAction(QString());
            a->setCheckable(true);
            a->setChecked(m_metadata->isVisible());
            a->setEnabled(hasImage);
            QObject::connect(a, &QAction::triggered, this, [this]() {
                actToggleMeta->setChecked(!m_metadata->isVisible());
            });
            decorate(a, "info", AppMenu::label(id), QStringLiteral("Tab"), false, false);
            a->setProperty(CtxMenu::kIdProp, id);
            return a;
        }
        if (id == QLatin1String("copy_clipboard")) {
            m->addAction(actCopyToClipboard);
            decorate(actCopyToClipboard, "copy", QString(), QStringLiteral("Ctrl+C"), false, false);
            actCopyToClipboard->setEnabled(hasImage);
            actCopyToClipboard->setProperty(CtxMenu::kIdProp, id);
            return actCopyToClipboard;
        }
        if (id == QLatin1String("copy_exif")) {
            QAction *a = cmdStr(m, id, QStringLiteral("Ctrl+Shift+C"),
                                [this]() { onCopyExif(); });
            a->setEnabled(hasImage);
            return a;
        }
        if (id == QLatin1String("copy_path")) {
            QAction *a = cmdStr(m, id, QStringLiteral("Ctrl+Alt+Shift+C"),
                                [this]() { onCopyImagePath(); });
            a->setEnabled(hasImage);
            return a;
        }
        if (id == QLatin1String("copy_visible")) {
            QAction *a = cmdStr(m, id, QStringLiteral("Ctrl+Alt+C"),
                                [this]() { onCopyVisibleImage(); });
            a->setEnabled(hasImage);
            return a;
        }
        if (id == QLatin1String("copy_file")) {
            QAction *a = cmdStr(m, id, QStringLiteral("Alt+C"),
                                [this]() { onCopyImageFile(); });
            a->setEnabled(hasImage);
            return a;
        }
        if (id == QLatin1String("rename_file")) {
            QAction *a = cmdStr(m, id, AppMenu::shortcut(id), [this]() { onRename(); });
            a->setEnabled(hasImage);
            return a;
        }
        if (id == QLatin1String("always_on_top")) {
            actAlwaysOnTop->setChecked(actualTopmost());
            m->addAction(actAlwaysOnTop);
            decorate(actAlwaysOnTop, "pin", QString(), QStringLiteral("Ctrl+A"), false, false);
            actAlwaysOnTop->setProperty(CtxMenu::kIdProp, id);
            return actAlwaysOnTop;
        }
        if (id == QLatin1String("nav_next")) {
            return reuse(m, actNext, "chev-right", AppMenu::label(id),
                         shortcuts.value(id), false, "nav_next");
        }
        if (id == QLatin1String("nav_prev")) {
            return reuse(m, actPrev, "chev-left", AppMenu::label(id),
                         shortcuts.value(id), false, "nav_prev");
        }
        if (id == QLatin1String("nav_first")) {
            return reuse(m, actFirst, "chev-left", AppMenu::label(id),
                         QStringLiteral("Home"), false, "nav_first");
        }
        if (id == QLatin1String("nav_last")) {
            return reuse(m, actLast, "chev-right", AppMenu::label(id),
                         QStringLiteral("End"), false, "nav_last");
        }
        if (id == QLatin1String("nav_next10")) {
            return reuse(m, actNext10, "chev-right", AppMenu::label(id),
                         QStringLiteral("Ctrl+PageDown"), false, "nav_next10");
        }
        if (id == QLatin1String("nav_prev10")) {
            return reuse(m, actPrev10, "chev-left", AppMenu::label(id),
                         QStringLiteral("Ctrl+PageUp"), false, "nav_prev10");
        }
        if (id == QLatin1String("nav_rand_back")) {
            return cmdStr(m, id, QStringLiteral("Ctrl+Alt+PageDown"),
                          [this]() { onJumpRandom(true); });
        }
        if (id == QLatin1String("nav_rand_fwd")) {
            return cmdStr(m, id, QStringLiteral("Ctrl+Alt+PageUp"),
                          [this]() { onJumpRandom(false); });
        }
        if (id == QLatin1String("nav_folder_next")) {
            return reuse(m, actNextFolder, "folder-next", AppMenu::label(id),
                         QStringLiteral("]"), false, "nav_folder_next");
        }
        if (id == QLatin1String("nav_folder_prev")) {
            return reuse(m, actPrevFolder, "folder-prev", AppMenu::label(id),
                         QStringLiteral("["), false, "nav_folder_prev");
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
            const char *icon = id == QLatin1String("sort_name") ? "text"
                             : id == QLatin1String("sort_time") ? "clock"
                             : id == QLatin1String("sort_size") ? "size" : "tag";
            const char *sid = id == QLatin1String("sort_name") ? "sort_name"
                            : id == QLatin1String("sort_time") ? "sort_time"
                            : id == QLatin1String("sort_size") ? "sort_size" : "sort_type";
            return reuse(m, a, icon, AppMenu::label(id), QString(), true, sid);
        }
        if (id == QLatin1String("sort_desc")) {
            actSortDesc->setChecked(cfg.sortDescending());
            return reuse(m, actSortDesc, "sort-desc", AppMenu::label(id),
                         QString(), false, "sort_desc");
        }
        if (id == QLatin1String("view_actual")) {
            return reuse(m, actActualSize, "frame", AppMenu::label(id),
                         QString(), true, "view_actual");
        }
        if (id == QLatin1String("view_fit")) {
            return reuse(m, actFit, "fit-window", AppMenu::label(id),
                         QString(), true, "view_fit");
        }
        if (id == QLatin1String("view_fitwidth")) {
            return reuse(m, actFitWidth, "fit-width", AppMenu::label(id),
                         QString(), true, "view_fitwidth");
        }
        if (id == QLatin1String("view_two_l2r")) {
            return reuse(m, actTwoL2R, "book", AppMenu::label(id),
                         QString(), false, "view_two_l2r");
        }
        if (id == QLatin1String("view_two_r2l")) {
            return reuse(m, actTwoR2L, "book", AppMenu::label(id),
                         QString(), false, "view_two_r2l");
        }
        if (id == QLatin1String("view_pano")) {
            return cmdStr(m, id, QString(), [this]() { onOpenPano(); });
        }
        if (id == QLatin1String("view_live_play")) {
            return cmdStr(m, id, QString(), [this]() { onOpenLive(); });
        }
        if (id == QLatin1String("view_live_export")) {
            return cmdStr(m, id, QString(), [this]() { onExportLiveVideo(); });
        }
        if (id == QLatin1String("zoom_in")) {
            return cmdStr(m, id, shortcuts.value(id), [this]() { onZoomIn(); });
        }
        if (id == QLatin1String("zoom_out")) {
            return cmdStr(m, id, shortcuts.value(id), [this]() { onZoomOut(); });
        }
        if (id == QLatin1String("zoom_lock")) {
            actZoomLock->setChecked(m_zoomLocked);
            return reuse(m, actZoomLock, "lock", AppMenu::label(id),
                         QStringLiteral("Ctrl+K"), false, "zoom_lock");
        }
        if (id == QLatin1String("zoom_100")) {
            return cmdStr(m, id, QString(), [this]() { setZoomMode(0); });
        }
        if (id == QLatin1String("zoom_in1")) {
            return cmdStr(m, id, QStringLiteral("Ctrl++"), [this]() {
                if (m_overview && m_overview->isVisible()) return;
                if (!m_currentImage.isNull()) {
                    m_canvas->setZoom(m_canvas->zoom() + 0.01);
                }
            });
        }
        if (id == QLatin1String("zoom_out1")) {
            return cmdStr(m, id, QStringLiteral("Ctrl+−"), [this]() {
                if (m_overview && m_overview->isVisible()) return;
                if (!m_currentImage.isNull()) {
                    m_canvas->setZoom(m_canvas->zoom() - 0.01);
                }
            });
        }
        if (id == QLatin1String("group_raw_jpg")) {
            QAction *a = m->addAction(QString());
            a->setCheckable(true);
            a->setChecked(cfg.groupRawJpg());
            QObject::connect(a, &QAction::toggled, this,
                             [this](bool on) { onToggleGroupRawJpg(on); });
            decorate(a, n->icon, AppMenu::label(id), QString(), false, false);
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
            decorate(a, n->icon, AppMenu::label(id), QString(), false, false);
            a->setProperty(CtxMenu::kIdProp, id);
            return a;
        }
        if (id == QLatin1String("interp_bilinear")) {
            actInterpFast->setChecked(m_interpMode == 0);
            return reuse(m, actInterpFast, "interp", QString(), QString(), true,
                         "interp_bilinear");
        }
        if (id == QLatin1String("interp_bicubic")) {
            actInterpSmooth->setChecked(m_interpMode == 1);
            return reuse(m, actInterpSmooth, "interp", QString(), QString(), true,
                         "interp_bicubic");
        }
        if (id == QLatin1String("interp_lanczos")) {
            actInterpLanczos->setChecked(m_interpMode == 2);
            return reuse(m, actInterpLanczos, "interp", QString(), QString(), true,
                         "interp_lanczos");
        }
        if (id == QLatin1String("fx_negative")) {
            actNegative->setChecked(m_negative);
            return reuse(m, actNegative, "invert", QString(), QStringLiteral("Ctrl+I"),
                         false, "fx_negative");
        }
        if (id == QLatin1String("fx_gamma")) {
            return cmdStr(m, id, QStringLiteral("Ctrl+G"), [this]() { onGamma(); });
        }
        if (id == QLatin1String("fx_flipv")) {
            return reuse(m, actFlipV, "flip-v", QString(), QStringLiteral("Ctrl+F"),
                         false, "fx_flipv");
        }
        if (id == QLatin1String("fx_fliph")) {
            return reuse(m, actFlipH, "flip-h", QString(), QStringLiteral("Ctrl+M"),
                         false, "fx_fliph");
        }
        if (id == QLatin1String("rot_none")) {
            QAction *a = m->addAction(QString());
            a->setCheckable(true);
            a->setChecked(m_netRotation == 0 && !m_flipH && !m_flipV);
            QObject::connect(a, &QAction::triggered, this, [this]() { resetGeometry(); });
            decorate(a, "image", AppMenu::label(id), QStringLiteral("Alt+Up"), false, false);
            a->setProperty(CtxMenu::kIdProp, id);
            return a;
        }
        if (id == QLatin1String("rot_left")) {
            return cmdStr(m, id, QStringLiteral("Alt+Left"), [this]() { onRotateLeft(); });
        }
        if (id == QLatin1String("rot_right")) {
            return cmdStr(m, id, QStringLiteral("Alt+Right"), [this]() { onRotateRight(); });
        }
        if (id == QLatin1String("rot_180")) {
            return cmdStr(m, id, QStringLiteral("Alt+Down"), [this]() { rotateImage(180); });
        }
        if (id == QLatin1String("fx_none")) {
            return reuse(m, actEffectNone, "minus", QString(), QStringLiteral("U"), true, "fx_none");
        }
        if (id == QLatin1String("fx_soften")) {
            return reuse(m, actEffectSoften, "transition", QString(), QStringLiteral("I"), true,
                         "fx_soften");
        }
        if (id == QLatin1String("fx_sharpen")) {
            return reuse(m, actEffectSharpen, "sparkle", QString(), QStringLiteral("S"), true,
                         "fx_sharpen");
        }
        if (id == QLatin1String("wallpaper")) {
            m->addAction(actWallpaper);
            decorate(actWallpaper, "monitor", QString(), QString(), false, false);
            actWallpaper->setProperty(CtxMenu::kIdProp, id);
            return actWallpaper;
        }
        if (id == QLatin1String("copy_folder")) {
            return reuse(m, actCopyToFolder, "folder-copy", AppMenu::label(id),
                         QString(), false, "copy_folder");
        }
        if (id == QLatin1String("open_editor")) {
            return reuse(m, actOpenWithEditor, "image-edit", QString(),
                         QStringLiteral("Ctrl+E"), false, "open_editor");
        }
        if (id == QLatin1String("print")) {
            m->addAction(actPrint);
            decorate(actPrint, "printer", AppMenu::label(id), QString(), false, false);
            actPrint->setProperty(CtxMenu::kIdProp, id);
            return actPrint;
        }
        if (id == QLatin1String("print_preview")) {
            m->addAction(actPrintPreview);
            decorate(actPrintPreview, "printer", AppMenu::label(id), QString(), false, false);
            actPrintPreview->setProperty(CtxMenu::kIdProp, id);
            return actPrintPreview;
        }
        if (id == QLatin1String("delete_file")) {
            m->addAction(actDelete);
            decorate(actDelete, "trash", AppMenu::label(id), shortcuts.value(id), false, true);
            actDelete->setEnabled(hasImage);
            actDelete->setProperty(CtxMenu::kIdProp, id);
            return actDelete;
        }
        if (id == QLatin1String("settings")) {
            QAction *a = cmdStr(m, id, QStringLiteral("F5"), [this]() { onSettings(); });
            a->setProperty(CtxMenu::kLockProp, true);
            return a;
        }
        if (id == QLatin1String("about")) {
            m->addAction(actAbout);
            decorate(actAbout, "info", QString(), QStringLiteral("F1"), false, false);
            actAbout->setProperty(CtxMenu::kIdProp, id);
            return actAbout;
        }
        if (id == QLatin1String("close_window")) {
            return cmdStr(m, id, QStringLiteral("F4"), [this]() {
                // #85：推迟到事件循环下一拍，避免菜单执行栈里销毁抢顺序。
                QTimer::singleShot(0, this, &QWidget::close);
            });
        }
        if (id == QLatin1String("quit")) {
            return cmdStr(m, id, QStringLiteral("X"), [this]() {
                QTimer::singleShot(0, this, &QWidget::close);
            });
        }
        return nullptr;
    };

    // —— 子菜单组装（Parent 容器 / 文件操作 Group）——
    auto buildSubmenu = [&](const QString &parentId) -> StyledMenu * {
        auto *sub = newSub();
        auto appendChild = [&](const QString &cid) {
            const AppMenu::Node *child = AppMenu::find(cid);
            if (!child || !bodyVisible(cid)) {
                return;
            }
            createAction(sub, cid);
        };
        for (const AppMenu::Node *child : AppMenu::sortedChildren(parentId, layout)) {
            const QString cid = QLatin1String(child->id);
            // 历史扁平化口径：文件操作里的「复制更多 / 打开方式」不另起二级，
            // 直接把末级命令平铺在文件操作子菜单内。
            if (cid == QLatin1String("parent_copymore")
                || cid == QLatin1String("parent_openwith")) {
                if (!bodyVisible(cid)) {
                    continue;
                }
                for (const AppMenu::Node *gc : AppMenu::sortedChildren(cid, layout)) {
                    appendChild(QLatin1String(gc->id));
                }
                continue;
            }
            appendChild(cid);
        }
        if (sub->actions().isEmpty()) {
            sub->deleteLater();
            return nullptr;
        }
        return sub;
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

    // —— 顶层显示项：按 layout.order 全局顺序，选出一级显示节点：
    //    effectiveParent 为 main / Section /（除 group_file 外的）Group 的非结构节点，
    //    外加作为独立子菜单的 group_file。这样跨分组升降级、同卡拖排与旧版
    //    promoted_actions 全部走同一条归一化布局。
    struct TopEntry {
        QString id;
        bool borderlessPseudo = false;
    };
    QVector<TopEntry> topEntries;
    const bool offerBorderless = m_pictureBorderless || canEnterPictureBorderless();
    for (const QString &id : layout.order) {
        const AppMenu::Node *n = AppMenu::find(id);
        if (!n) {
            continue;
        }
        if (AppMenu::insertBorderlessBefore(id, offerBorderless)) {
            topEntries.append(TopEntry{ QString(), true });
        }
        if (AppMenu::isTopLevelEntry(*n, layout) && bodyVisible(id)) {
            topEntries.append(TopEntry{ id, false });
        }
    }

    // —— 顶层正文：按段插入分隔线，天然无相邻 / 前后多余分隔 ——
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
    for (const TopEntry &entry : topEntries) {
        if (entry.borderlessPseudo) {
            const QString sec = QStringLiteral("group_common");
            ensureSectionSeparator(sec);
            auto *action = cmd(menu, "square", m_pictureBorderless ? tr("退出无边框") : tr("无边框模式"),
                               QString(), [this]() { togglePictureBorderless(); }, false);
            menu->setHintId(action, "borderless");
            haveBodyItem = true;
            lastSection = sec;
            continue;
        }
        const AppMenu::Node *n = AppMenu::find(entry.id);
        if (!n) {
            continue;
        }
        const QString sec = AppMenu::topLevelSection(*n, layout);
        if (n->kind == AppMenu::Parent || entry.id == QLatin1String("group_file")) {
            StyledMenu *sub = buildSubmenu(entry.id);
            if (!sub) {
                continue;
            }
            ensureSectionSeparator(sec);
            attachSubmenu(sub, entry.id);
            haveBodyItem = true;
            lastSection = sec;
            continue;
        }
        ensureSectionSeparator(sec);
        if (createAction(menu, entry.id)) {
            haveBodyItem = true;
            lastSection = sec;
        }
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
