#include "MainWindow.h"
#include "Chrome.h"
#include "Config.h"
#include "ImageCanvas.h"
#include "LayerPanel.h"
#include "MenuPresentation.h"
#include "MetadataPanel.h"
#include "OverviewPanel.h"
#include "ThumbnailBrowser.h"
#include "ViewerMenuActions.h"

#include <QKeySequence>

// 三横菜单：完整一级信息架构。每次弹出重建，勾选态全部取真实运行态；
// 顶栏下拉与三横菜单共用同一批 QAction / 槽，不复制业务逻辑。
QMenu *MainWindow::buildHamburgerMenu()
{
    // #115：汉堡主菜单 236px 基线（统一从 UiStyle::apple::main 取宽度）。
    auto *menu = ViewerMenu::create(this, StyledMenu::kHamburgerMinWidth);

    // —— 文件 ——
    // 打印固定在汉堡菜单**根级**的文件段：三横菜单的显隐不读 config/appmenu/*
    // （与右键菜单独立），所以这里天然不受 group_file 等开关影响；此前它挂在
    // 二级「编辑与转换」里，用户逐行扫顶层菜单完全看不到，视为入口缺失。
    // 与 Ctrl+P 共用同一个 QAction，菜单点击与快捷键行为一致。
    ViewerMenu::addAction(menu, actOpen, "image", "open_image");
    addHistoryMenu(menu);
    ViewerMenu::addAction(menu, actSaveAs, "save-edit");
    menu->setHintId(actSaveAs, "save_as");
    ViewerMenu::addAction(menu, actRename, "pencil");
    menu->setHintId(actRename, "rename_file");
    ViewerMenu::addAction(menu, actPrint, "printer", "print");
    ViewerMenu::addAction(menu, actPrintPreview, "printer", "print_preview");
    menu->addSeparator();

    // —— 幻灯片播放 › ——
    QMenu *slideshow = buildSlideshowMenu(menu);
    slideshow->setTitle(tr("幻灯片播放"));
    menu->setActionIcon(menu->addMenu(slideshow), "play", "slideshow");

    // —— 书签 › ——
    auto *bookmark = ViewerMenu::addSubmenu(menu, tr("书签"), "bookmark", "bookmarks");
    const bool fav = !m_currentPath.isEmpty()
                     && Config::instance().favorites().contains(m_currentPath);
    bookmark->setActionIcon(ViewerMenu::addCheckableItem(bookmark, fav ? tr("取消当前书签") : tr("添加当前书签"),
                                              actFavorite->shortcut().toString(QKeySequence::NativeText),
                                              fav, [this]() { onToggleFavorite(); }),
                            "bookmark", fav ? "bookmark_remove" : "bookmark_add");
    bookmark->setActionIcon(ViewerMenu::addMenuItem(bookmark, tr("管理书签…"), QStringLiteral("F3"),
                                       [this]() { onEditBookmarks(); }), "pencil", "bookmark_manage");
    bookmark->addSeparator();
    bookmark->setActionIcon(ViewerMenu::addMenuItem(bookmark, tr("清空全部书签"), QString(), [this]() {
        Config::instance().settings().setValue(QStringLiteral("favorites"), QStringList());
        refreshLibraryMenus();
        m_toast->showMessage(tr("已删除所有书签"));
    }), "trash", "bookmark_clear");
    bookmark->setActionIcon(ViewerMenu::addMenuItem(bookmark, tr("打开偏好设置…"), QString(),
                                       [this]() { onSettings(); }), "sliders", "preferences");

    // —— 编辑与转换 › ——
    auto *edit = ViewerMenu::addSubmenu(menu, tr("编辑与转换"), "pencil", "edit");
    ViewerMenu::addAction(edit, actResize, "resize");
    edit->setHintId(actResize, "resize");
    edit->addSeparator();
    actNegative->setChecked(m_negative);
    ViewerMenu::addAction(edit, actNegative, "invert", "fx_negative");
    ViewerMenu::addAction(edit, actGamma, "eq", "fx_gamma");
    ViewerMenu::addAction(edit, actFlipV, "flip-v", "fx_flipv");
    ViewerMenu::addAction(edit, actFlipH, "flip-h", "fx_fliph");
    edit->addSeparator();
    edit->setActionIcon(ViewerMenu::addMenuItem(edit, tr("批量转换…"), QStringLiteral("Ctrl+T"),
                                   [this]() { onBatchConvert(); }), "imageproc", "batch_convert");
    ViewerMenu::addAction(edit, actWallpaper, "monitor", "wallpaper");
    // 打印已提升到汉堡菜单根级文件段（见 buildHamburgerMenu），此处不再重复挂。
    ViewerMenu::addAction(edit, actOpenWithEditor, "image-edit", "open_editor");

    // —— 复制到 › ——
    QMenu *copyto = buildCopytoMenu(menu);
    copyto->setTitle(tr("复制与移动"));
    menu->setActionIcon(menu->addMenu(copyto), "copy-more", "transfer");
    menu->addSeparator();

    // —— 浏览与显示 › ——
    auto *view = ViewerMenu::addSubmenu(menu, tr("浏览与显示"), "browse", "browse");
    auto *filmstrip = ViewerMenu::addCheckableItem(view, tr("缩略图胶片栏"), QString(),
                     m_browser && m_browser->isExpanded(), [this]() { toggleBrowserPanel(); });
    view->setHintId(filmstrip, "filmstrip");
    auto *minimap = ViewerMenu::addCheckableItem(view, tr("显示鸟瞰图"), QString(),
                     Config::instance().showMinimap(), [this](bool on) {
        Config::instance().settings().setValue(QStringLiteral("config/view/show_minimap"), on);
        if (m_canvas) {
            m_canvas->setMinimapEnabled(on);
        }
    });
    view->setHintId(minimap, "minimap");
    view->addSeparator();
    auto *overview = ViewerMenu::addCheckableItem(view, tr("图片总览"), QString(),
                     m_overview && m_overview->isVisible(), [this]() { toggleOverview(); });
    view->setHintId(overview, "overview");
    QAction *metaAct = ViewerMenu::addCheckableItem(view, tr("图片信息与性能"), QStringLiteral("Tab"),
                     m_metadata && m_metadata->isVisible(), [this]() {
        actToggleMeta->setChecked(!(m_metadata && m_metadata->isVisible()));
    });
    metaAct->setProperty("appmenu.id", QLatin1String("image_info"));
    view->setActionIcon(metaAct, "info");
    QAction *layers = ViewerMenu::addCheckableItem(view, tr("PSD 图层面板"), QString(),
                                       m_layerPanel && m_layerPanel->isVisible(),
                                       [this]() { togglePsdLayers(); });
    layers->setEnabled(m_psdDoc.valid());
    view->setActionIcon(layers, "layers", "layers");
    view->addSeparator();
    ViewerMenu::addAction(view, actPrev, "chev-left", "nav_prev");
    ViewerMenu::addAction(view, actNext, "chev-right", "nav_next");
    {
        auto *aFirst = ViewerMenu::addMenuItem(view, AppMenu::label(QStringLiteral("nav_first")), QStringLiteral("Home"), [this]() { onFirst(); });
        aFirst->setProperty("appmenu.id", QLatin1String("nav_first"));
        auto *aLast = ViewerMenu::addMenuItem(view, AppMenu::label(QStringLiteral("nav_last")), QStringLiteral("End"), [this]() { onLast(); });
        aLast->setProperty("appmenu.id", QLatin1String("nav_last"));
        auto *aNext10 = ViewerMenu::addMenuItem(view, AppMenu::label(QStringLiteral("nav_next10")), QStringLiteral("Ctrl+PgDn"),
                                    [this]() { onNext10(); });
        aNext10->setProperty("appmenu.id", QLatin1String("nav_next10"));
        auto *aPrev10 = ViewerMenu::addMenuItem(view, AppMenu::label(QStringLiteral("nav_prev10")), QStringLiteral("Ctrl+PgUp"),
                                   [this]() { onPrev10(); });
        aPrev10->setProperty("appmenu.id", QLatin1String("nav_prev10"));
        auto *aRandBack = ViewerMenu::addMenuItem(view, AppMenu::label(QStringLiteral("nav_rand_back")), QStringLiteral("Ctrl+Alt+PgDn"),
                                     [this]() { onJumpRandom(true); });
        aRandBack->setProperty("appmenu.id", QLatin1String("nav_rand_back"));
        auto *aRandFwd = ViewerMenu::addMenuItem(view, AppMenu::label(QStringLiteral("nav_rand_fwd")), QStringLiteral("Ctrl+Alt+PgUp"),
                                     [this]() { onJumpRandom(false); });
        aRandFwd->setProperty("appmenu.id", QLatin1String("nav_rand_fwd"));
        auto *aNextFolder = ViewerMenu::addMenuItem(view, tr("下一个文件夹"), QStringLiteral("]"),
                                       [this]() { onNextFolder(); });
        aNextFolder->setProperty("appmenu.id", QLatin1String("nav_folder_next"));
        auto *aPrevFolder = ViewerMenu::addMenuItem(view, tr("上一个文件夹"), QStringLiteral("["),
                                       [this]() { onPrevFolder(); });
        aPrevFolder->setProperty("appmenu.id", QLatin1String("nav_folder_prev"));
    }
    view->addSeparator();
    ViewerMenu::addAction(view, actPrevFrame, "chev-left");
    view->setHintId(actPrevFrame, "prev_frame");
    ViewerMenu::addAction(view, actNextFrame, "chev-right");
    view->setHintId(actNextFrame, "next_frame");
    // #16 首版：当前图 + 另选一张，开并排对比窗口（同步缩放/平移）。
    QAction *compare = ViewerMenu::addMenuItem(view, tr("双图对比…"), QString(),
                                   [this]() { openCompareWindow(); });
    view->setActionIcon(compare, "browse", "compare");
    // #69：与底栏/右键/底栏「更多」共用同一图标家族（全屏四角、无边框单方框）。
    QAction *viewFullscreen = ViewerMenu::addMenuItem(view, tr("全屏"), QStringLiteral("F11"),
                                          [this]() { toggleFullscreen(); });
    view->setActionIcon(viewFullscreen, "full-screen-maximize", "fullscreen");
    if (m_pictureBorderless || canEnterPictureBorderless()) {
        QAction *viewBorderless = ViewerMenu::addMenuItem(
            view, m_pictureBorderless ? tr("退出无边框") : tr("无边框模式"),
            QString(), [this]() { togglePictureBorderless(); });
        view->setActionIcon(viewBorderless, "square", "borderless");
    }
    // 锁定窗口大小：勾选态现读配置。开启后窗口拖边/最大化不再改尺寸，
    // 画布缩放与平移不受影响；与「按图调窗」互斥、全屏优先（见 applyWindowSizeLock）。
    view->setActionIcon(ViewerMenu::addCheckableItem(view, tr("锁定窗口大小"), QString(),
                                         Config::instance().lockWindowSize(),
                                         [this](bool on) { onToggleWindowSizeLock(on); }),
                        "lock", "window_lock");

    // —— 浏览与显示的参数 › ——
    auto *params = ViewerMenu::addSubmenu(menu, tr("显示与排序"), "sliders", "display");

    auto *show = ViewerMenu::addSubmenu(params, tr("浏览方式"), "view", "parent_view");
    syncViewModeActions();
    ViewerMenu::addAction(show, actActualSize, "frame", "view_actual");
    ViewerMenu::addAction(show, actFit, "fit-window", "view_fit");
    ViewerMenu::addAction(show, actFitWidth, "fit-width", "view_fitwidth");
    ViewerMenu::addAction(show, actTwoL2R, "book", "view_two_l2r");
    ViewerMenu::addAction(show, actTwoR2L, "book", "view_two_r2l");
    actStretchSmall->setChecked(Config::instance().stretchSmall());
    ViewerMenu::addAction(show, actStretchSmall, "size");
    show->setHintId(actStretchSmall, "stretch");

    auto *zoom = ViewerMenu::addSubmenu(params, tr("缩放"), "zoom", "parent_zoom");
    {
        const auto shortcuts = appMenuShortcutOverrides();
        auto *zIn = ViewerMenu::addMenuItem(zoom, tr("放大"), shortcuts.value(QStringLiteral("zoom_in")),
                                [this]() { onZoomIn(); });
        zIn->setProperty("appmenu.id", QLatin1String("zoom_in"));
        auto *zOut = ViewerMenu::addMenuItem(zoom, tr("缩小"), shortcuts.value(QStringLiteral("zoom_out")),
                                 [this]() { onZoomOut(); });
        zOut->setProperty("appmenu.id", QLatin1String("zoom_out"));
        auto *z100 = ViewerMenu::addMenuItem(zoom, tr("100%"), QString(), [this]() { setZoomMode(0); });
        z100->setProperty("appmenu.id", QLatin1String("zoom_100"));
        auto *zIn1 = ViewerMenu::addMenuItem(zoom, tr("放大 (1%)"), QStringLiteral("Ctrl++"), [this]() {
            if (m_overview && m_overview->isVisible()) return;
            if (!m_currentImage.isNull()) {
                m_canvas->setZoom(m_canvas->zoom() + 0.01);
            }
        });
        zIn1->setProperty("appmenu.id", QLatin1String("zoom_in1"));
        auto *zOut1 = ViewerMenu::addMenuItem(zoom, tr("缩小 (1%)"), QStringLiteral("Ctrl+−"), [this]() {
            if (m_overview && m_overview->isVisible()) return;
            if (!m_currentImage.isNull()) {
                m_canvas->setZoom(m_canvas->zoom() - 0.01);
            }
        });
        zOut1->setProperty("appmenu.id", QLatin1String("zoom_out1"));
    }
    actZoomLock->setChecked(m_zoomLocked);
    ViewerMenu::addAction(zoom, actZoomLock, "lock", "zoom_lock");

    auto *rot = ViewerMenu::addSubmenu(params, tr("旋转"), "rotate", "parent_rotate");
    {
        auto *rNone = ViewerMenu::addCheckableItem(rot, AppMenu::label(QStringLiteral("rot_none")), QStringLiteral("Alt+Up"),
                         m_netRotation == 0 && !m_flipH && !m_flipV, [this]() { resetGeometry(); });
        rNone->setProperty("appmenu.id", QLatin1String("rot_none"));
    }
    ViewerMenu::addAction(rot, actRotateLeft, "rotate", "rot_left");
    ViewerMenu::addAction(rot, actRotateRight, "rotate-cw", "rot_right");
    {
        auto *r180 = ViewerMenu::addMenuItem(rot, tr("旋转 180°"), QStringLiteral("Alt+Down"),
                                [this]() { rotateImage(180); });
        r180->setProperty("appmenu.id", QLatin1String("rot_180"));
    }

    auto *sort = ViewerMenu::addSubmenu(params, tr("排序方式"), "sort", "parent_sort");
    const int sortMode = Config::instance().sortMode();
    actSortName->setChecked(sortMode == 0);
    actSortTime->setChecked(sortMode == 1);
    actSortSize->setChecked(sortMode == 2);
    actSortType->setChecked(sortMode == 3);
    actSortDesc->setChecked(Config::instance().sortDescending());
    ViewerMenu::addAction(sort, actSortName, "text", "sort_name");
    ViewerMenu::addAction(sort, actSortTime, "clock", "sort_time");
    ViewerMenu::addAction(sort, actSortSize, "size", "sort_size");
    ViewerMenu::addAction(sort, actSortType, "tag", "sort_type");
    sort->addSeparator();
    ViewerMenu::addAction(sort, actSortDesc, "sort-desc", "sort_desc");

    auto *fx = ViewerMenu::addSubmenu(params, tr("显示效果"), "transition", "parent_transition");
    ViewerMenu::addAction(fx, actEffectNone, "minus", "fx_none");
    ViewerMenu::addAction(fx, actEffectSoften, "transition", "fx_soften");
    ViewerMenu::addAction(fx, actEffectSharpen, "sparkle", "fx_sharpen");

    auto *interp = ViewerMenu::addSubmenu(params, tr("插值算法"), "interp", "parent_interp");
    actInterpFast->setChecked(m_interpMode == 0);
    actInterpSmooth->setChecked(m_interpMode == 1);
    actInterpLanczos->setChecked(m_interpMode == 2);
    ViewerMenu::addAction(interp, actInterpFast, "interp", "interp_bilinear");
    ViewerMenu::addAction(interp, actInterpSmooth, "interp", "interp_bicubic");
    ViewerMenu::addAction(interp, actInterpLanczos, "interp", "interp_lanczos");

    // HDR 色调映射入口已移除（批次 1）：开关只对部分高位深图生效却提示
    // 「HDR 已开启」，与实际不符；Config::hdrTonemap() 恒 false，旧配置不激活。
    menu->addSeparator();

    // —— 窗口与应用 ——
    syncThemeActions();
    ViewerMenu::addAction(menu, actDark, "moon");
    menu->setHintId(actDark, "dark");
    // 锁定态与解锁态用两个语义 id（lock / lock-open）：菜单每开一次重建，读到的
    // 就是当下的状态，避免两行都画成闭合锁、分不出哪个已经锁着。
    menu->setActionIcon(ViewerMenu::addCheckableItem(menu, tr("固定顶部工具栏"), QString(), m_topLocked,
                                       [this]() { toggleTopLock(); }),
                        m_topLocked ? "lock" : "lock-open", "top_lock");
    menu->setActionIcon(ViewerMenu::addCheckableItem(menu, tr("固定底部控制栏"), QString(), m_dockLocked,
                                       [this]() { toggleDockLock(); }),
                        m_dockLocked ? "lock" : "lock-open", "bottom_lock");
    actAlwaysOnTop->setChecked(actualTopmost());
    ViewerMenu::addAction(menu, actAlwaysOnTop, "pin", "always_on_top");
    menu->addSeparator();
    {
        // #115：外观与系统段使用「偏好设置…」文案（行为仍走既有 onSettings 槽）。
        QAction *prefs = ViewerMenu::addMenuItem(menu, tr("偏好设置…"), QStringLiteral("F5"),
                                     [this]() { onSettings(); });
        prefs->setProperty("appmenu.id", QLatin1String("settings"));
        menu->setActionIcon(prefs, "sliders");
    }
    ViewerMenu::addAction(menu, actAbout, "info", "about");
    menu->addSeparator();

    // 退出(Q)：汉堡菜单底部唯一的应用级收尾项；删除文件不在汉堡菜单暴露，
    // 仍走查看器右键菜单 / 快捷图标 / Del 键三处既有入口。
    {
        QAction *quit = ViewerMenu::addMenuItem(menu, tr("退出 SoleView"), QStringLiteral("X"),
                                    [this]() { close(); });
        quit->setProperty("appmenu.id", QLatin1String("quit"));
        menu->setActionIcon(quit, "logout");
    }

    return menu;
}
