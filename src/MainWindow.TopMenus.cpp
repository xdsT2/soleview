#include "MainWindow.h"
#include "AppIcon.h"
#include "Chrome.h"
#include "CompareWindow.h"
#include "Config.h"
#include "DirectoryLoader.h"
#include "LayerPanel.h"
#include "ViewerMenuActions.h"

#include <QActionGroup>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>

namespace {
// 顶栏下拉与「更多」菜单的图标入口（Fluent 二级界面第 3 批 2026-11-22）。
// ---------------------------------------------------------------------------
// 这六个入口（浏览/幻灯片/书签/编辑/复制到/更多）此前是裸 QMenu：只有 QSS
// 行高和字号，没有图标栏，快捷键靠 '\t' 自带列，与右键菜单、三横菜单三套观感。
// 统一做法是给同一批 QAction 挂 16px Fluent 图标（图标色按图标规格深 #C8C9CB /
// 浅 #4C4E53），几何仍交给 QSS 与原生 QMenu 排版——这几项标签较长，交给
// CtxMenu 自绘反而会因列宽估算把「智能双页阅览 (左→右)」右端裁掉。
QIcon menuActionIcon(const char *id, bool active = false)
{
    const QColor ink(QString::fromLatin1(UiStyle::pick("#c8c9cb", "#4c4e53")));
    // 带图标的勾选项：QSS 的钩/点槽被图标列压住（实测深浅两色都看不到勾），
    // 按图标办结单「可切换/选中态保持 Filled」用实心图标表达状态。
    return AppIcon::icon(QString::fromLatin1(id), ink, 16,
                         active ? AppIcon::Style::Filled : AppIcon::Style::Regular);
}

} // namespace

// 浏览：原始大小 / 适合窗口 / 适合宽度 / 智能双页×2 / 拉伸小图（7 项）
QMenu *MainWindow::buildBrowseMenu()
{
    // 第 3 批统一：顶栏「浏览」下拉此前零图标，与三横「浏览方式」同一动作不同观感。
    // 这里给同一批 QAction 挂 16px Fluent 图标，几何与列宽交给 QSS/原生排版。
    auto *menu = new QMenu(this);
    auto add = [menu](QAction *a, const char *icon) {
        a->setIcon(menuActionIcon(icon, a->isCheckable() && a->isChecked()));
        menu->addAction(a);
    };
    add(actActualSize, "frame");      // 0
    add(actFit, "fit-window");        // 9
    add(actFitWidth, "fit-width");    // 8
    add(actTwoL2R, "book");
    add(actTwoR2L, "book");
    menu->addSeparator();
    actStretchSmall->setChecked(Config::instance().stretchSmall());
    add(actStretchSmall, "size");     // Z
    UiStyle::polishMenu(menu);
    return menu;
}

// 幻灯片放映：停止放映 + 1~9 秒（Ctrl+1~9）+ 10/15/20/25/30/60/90 秒 + 循环 + 随机（19 项）
QMenu *MainWindow::buildSlideshowMenu(StyledMenu *parentMenu)
{
    StyledMenu *styled = parentMenu ? ViewerMenu::create(parentMenu, 220, /*nested=*/true) : nullptr;
    QMenu *menu = styled ? static_cast<QMenu *>(styled) : new QMenu(this);
    auto style = [menu, styled](QAction *a, const char *icon) {
        if (styled)
            styled->setActionIcon(a, icon);
        else
            a->setIcon(menuActionIcon(icon, a->isCheckable() && a->isChecked()));
    };
    QAction *stop = ViewerMenu::addCheckableItem(menu, tr("停止放映"), QStringLiteral("Ctrl+0"), !m_slideshow, [this]() {
        if (m_slideshow) {
            actSlideshow->setChecked(false);
        }
    });
    style(stop, "stop");
    if (styled)
        styled->setHintId(stop, "slide_stop");

    // 间隔秒数：同一时间只有一个勾选（真实值来自 config/slideshow_interval_ms）
    auto *intervalGroup = new QActionGroup(menu);
    intervalGroup->setExclusive(true);
    const int currentSec = qMax(1, Config::instance().slideshowIntervalMs() / 1000);
    const QList<int> seconds = { 1, 2, 3, 4, 5, 6, 7, 8, 9,
                                 10, 15, 20, 25, 30, 60, 90 };
    for (int s : seconds) {
        const QString shortcut = s <= 9 ? QStringLiteral("Ctrl+%1").arg(s) : QString();
        // 与 Ctrl+1..9 共用同一份实现：未放映时选秒数 = 立即开始放映；
        // 放映中选秒数 = 只换节奏，不打断。（以前这里只写配置，
        // 未放映时点菜单什么都不发生，工具栏就成了唯一入口且永远开不了。）
        QAction *a = ViewerMenu::addCheckableItem(menu, tr("每张 %1 秒").arg(s), shortcut, currentSec == s,
                                      [this, s]() { onSlideshowInterval(s); });
        intervalGroup->addAction(a);
        if (styled)
            styled->setHintId(a, "slide_interval");
    }

    menu->addSeparator();
    // 循环：对应"到达首尾时转到首个文件"（config/edge_action = first）
    QAction *loop = ViewerMenu::addCheckableItem(menu, tr("循环播放"), QString(),
                                     Config::instance().edgeAction() == QLatin1String("first"), [this]() {
        const QString next = Config::instance().edgeAction() == QLatin1String("first")
                                 ? QStringLiteral("stop") : QStringLiteral("first");
        Config::instance().settings().setValue(QStringLiteral("config/edge_action"), next);
        m_dir->setEdgeAction(next);
    });
    QAction *random = ViewerMenu::addCheckableItem(menu, tr("随机播放"), QString(), m_slideshowRandom, [this]() {
        m_slideshowRandom = !m_slideshowRandom;
        Config::instance().settings().setValue(QStringLiteral("config/slideshow_random"),
                                               m_slideshowRandom);
    });
    style(loop, "transition");
    style(random, "shuffle");
    if (styled) {
        styled->setHintId(loop, "slide_loop");
        styled->setHintId(random, "slide_random");
    }
    if (!styled)
        UiStyle::polishMenu(menu);
    return menu;
}

// 书签：添加书签 / 编辑书签 / 删除所有书签 / 书签设置（6 项含 2 条分隔）
QMenu *MainWindow::buildBookmarkMenu()
{
    // 第 3 批统一：与三横「书签 ›」同一图标（此前裸 QMenu 无图标栏）。
    auto *menu = new QMenu(this);
    auto icon = [](QAction *a, const char *id) { a->setIcon(menuActionIcon(id)); return a; };
    menu->addAction(icon(actFavorite, "bookmark"));
    icon(ViewerMenu::addMenuItem(menu, tr("编辑书签"), QStringLiteral("F3"),
                     [this]() { onEditBookmarks(); }), "pencil");
    menu->addSeparator();
    QAction *clearAll = ViewerMenu::addMenuItem(menu, tr("删除所有书签"), QString(), [this]() {
        Config::instance().settings().setValue(QStringLiteral("favorites"), QStringList());
        refreshLibraryMenus();
        m_toast->showMessage(tr("已删除所有书签"));
    });
    icon(clearAll, "trash");
    menu->addSeparator();
    icon(ViewerMenu::addMenuItem(menu, tr("书签设置"), QString(), [this]() { onSettings(); }), "sliders");
    UiStyle::polishMenu(menu);
    return menu;
}

// 编辑：反色 / Gamma / 垂直翻转 / 水平翻转 / 转换图片 / 壁纸 / 打印 / 编辑器（8 项）
QMenu *MainWindow::buildEditMenu()
{
    // 第 3 批统一：图标与三横「编辑与转换 ›」同一映射（此前裸 QMenu 零图标）。
    auto *menu = new QMenu(this);
    auto add = [menu](QAction *a, const char *icon) {
        a->setIcon(menuActionIcon(icon, a->isCheckable() && a->isChecked()));
        menu->addAction(a);
    };
    actNegative->setChecked(m_negative);
    add(actNegative, "invert");      // Ctrl+I
    add(actGamma, "eq");             // Ctrl+G
    add(actFlipV, "flip-v");
    add(actFlipH, "flip-h");
    menu->addSeparator();
    // 原版"转换图片"即图片转换对话框；本项目对应 BatchConvertDialog（标题「图片转换」）
    ViewerMenu::addMenuItem(menu, tr("转换图片 (旋转/裁剪)"), QStringLiteral("Ctrl+T"),
                [this]() { onBatchConvert(); })
        ->setIcon(menuActionIcon("imageproc"));
    add(actWallpaper, "monitor");
    add(actPrint, "printer");
    add(actPrintPreview, "printer");
    add(actOpenWithEditor, "image-edit");
    UiStyle::polishMenu(menu);
    return menu;
}

// 复制到：图片文件夹 1 / 2、移动到 1、路径定义、打开文件夹 1（5 项）
// 复制 / 移动到「图片文件夹 N」的真实动作（菜单项与批次18 验收探针共用）：
// 目标目录每次动作现读配置，设置页即时写盘后本会话内立刻落到新目录。
bool MainWindow::transferCurrentToFolder(const QString &cfgKey, bool moveFile, QString *dest,
                                         QString *error)
{
    const QString dir = Config::instance().settings().value(cfgKey).toString().trimmed();
    if (dir.isEmpty()) {
        if (error)
            *error = tr("请先在「设置 → 浏览」中配置图片文件夹");
        return false;
    }
    if (m_currentPath.isEmpty()) {
        if (error)
            *error = tr("当前没有打开的图片");
        return false;
    }
    if (!QFileInfo(dir).isDir()) {
        if (error)
            *error = tr("图片文件夹不存在或不完整：%1").arg(QDir::toNativeSeparators(dir));
        return false;
    }
    const QString d = QDir(dir).filePath(QFileInfo(m_currentPath).fileName());
    if (dest)
        *dest = d;
    if (QFileInfo::exists(d)) {
        if (error)
            *error = tr("目标已存在：%1").arg(QDir::toNativeSeparators(d));
        return false;
    }
    const bool ok = moveFile ? QFile::rename(m_currentPath, d) : QFile::copy(m_currentPath, d);
    if (!ok) {
        if (error)
            *error = tr("操作失败：%1").arg(QDir::toNativeSeparators(d));
        return false;
    }
    return true;
}

QMenu *MainWindow::buildCopytoMenu(StyledMenu *parentMenu)
{
    StyledMenu *styled = parentMenu ? ViewerMenu::create(parentMenu, 220, /*nested=*/true) : nullptr;
    QMenu *menu = styled ? static_cast<QMenu *>(styled) : new QMenu(this);
    auto style = [styled](QAction *a, const char *icon) {
        if (styled)
            styled->setActionIcon(a, icon);
        else
            a->setIcon(menuActionIcon(icon, a->isCheckable() && a->isChecked()));
    };
    auto transferTo = [this, menu, style, styled](const QString &label, const QString &shortcut,
                                   const QString &key, bool moveFile) {
        QAction *action = ViewerMenu::addMenuItem(menu, label, shortcut, [this, key, moveFile]() {
            executePhotoFolderTransfer(key, moveFile);
        });
        style(action, moveFile ? "folder-next" : "copy");
        if (styled)
            styled->setHintId(action, moveFile ? "folder_move" : "folder_copy");
    };
    // Insert 打开目标文件夹选择器，不对应直接复制到第一个预设目录。
    transferTo(tr("复制到图片文件夹 1"), QString(),
               QStringLiteral("config/etc/photo_folder_1"), false);
    transferTo(tr("复制到图片文件夹 2"), QString(),
               QStringLiteral("config/etc/photo_folder_2"), false);
    transferTo(tr("移动到图片文件夹 1"), QStringLiteral("Ctrl+Insert"),
               QStringLiteral("config/etc/photo_folder_1"), true);
    const QStringList extraFolders = Config::instance().photoFolders();
    for (int i = 2; i < extraFolders.size(); ++i) {
        const QString dirPath = extraFolders.at(i);
        if (dirPath.isEmpty()) {
            continue;
        }
        const int idx1 = i + 1;
        const QString key = QStringLiteral("config/etc/photo_folder_%1").arg(idx1);
        const QString folderName = QFileInfo(dirPath).fileName();
        const QString tag = folderName.isEmpty() ? dirPath : folderName;
        transferTo(tr("复制到 %1 (%2)").arg(idx1).arg(tag), QString(), key, false);
        transferTo(tr("移动到 %1 (%2)").arg(idx1).arg(tag), QString(), key, true);
    }
    menu->addSeparator();
    QAction *panelAct = ViewerMenu::addMenuItem(menu, tr("照片文件夹面板…"), QStringLiteral("Alt+P"),
                                    [this]() { onTogglePhotoFolderPanel(); });
    style(panelAct, "folder");
    QAction *paths = ViewerMenu::addMenuItem(menu, tr("设置图片文件夹…"), QString(), [this]() { onSettings(); });
    QAction *openFolder = ViewerMenu::addMenuItem(menu, tr("打开图片文件夹 1"), QString(), [this]() {
        openPhotoFolderIndex(1);
    });
    style(paths, "sliders");
    style(openFolder, "folder-open");
    if (styled) {
        styled->setHintId(panelAct, "folder_panel");
        styled->setHintId(paths, "folder_settings");
        styled->setHintId(openFolder, "folder_open");
    }
    if (Config::instance().contextCopy()) {
        menu->addSeparator();
        if (styled) {
            ViewerMenu::addAction(styled, actCopyToClipboard, "copy", "copy_clipboard");
        } else {
            menu->addAction(actCopyToClipboard);
            style(actCopyToClipboard, "copy");
        }
    }
    if (!styled)
        UiStyle::polishMenu(menu);
    return menu;
}

// 系统菜单（原型未定义，保留"更多"菜单：收纳 5 个下拉不再出现的既有功能，
// 避免已实现的动作丢失入口）
QMenu *MainWindow::buildSystemMenu()
{
    // #124：顶栏右键 /「更多」入口改用与汉堡菜单同源的自绘 StyledMenu
    // （不透明实底 + 13px 圆角 + 1px 发丝边框 + 顶部内高光），替换此前裸
    // QMenu 的旧版方角样式；最小宽留足以完整显示 Ctrl+Shift+S 等长快捷键。
    auto *menu = new StyledMenu(this, StyledMenu::Presentation::OriginalActions);
    menu->setMinWidth(268);
    UiStyle::polishMenu(menu);
    auto add = [menu](QAction *a, const char *icon) {
        menu->addAction(a);
        menu->setActionIcon(a, icon);
    };
    if (m_psdDoc.valid()) {
        auto *layers = new QAction(tr("图层"), menu);
        layers->setCheckable(true);
        layers->setChecked(m_layerPanel && m_layerPanel->isVisible());
        connect(layers, &QAction::triggered, this, &MainWindow::togglePsdLayers);
        menu->addAction(layers);
        menu->setActionIcon(layers, "layers");
        menu->addSeparator();
    }
    // 统一「打开」入口：原「打开文件夹」已并入 actOpen，actOpenFolder 只作
    // 旧配置里 F 备用键的动作别名，不进本菜单，不作为独立菜单项出现。
    add(actOpen, "image");
    add(actSaveAs, "save-edit");
    menu->addSeparator();
    add(actSlideshow, "play");
    add(actPrevFrame, "chevron-left");
    add(actNextFrame, "chevron-right");
    // 注：独立裁剪命令 actCrop 已在 4b643ff 退役，此处不再加入。
    add(actResize, "resize");
    menu->addSeparator();
    add(actDark, "moon");
    add(actSettings, "settings");
    add(actAbout, "info");
    menu->addSeparator();
    add(actQuit, "logout");
    return menu;
}

// #16 首版：当前图作为 A，另选一张作为 B，开独立对比窗口。
void MainWindow::openCompareWindow()
{
    QString left = m_currentPath;
    if (left.isEmpty()) {
        left = QFileDialog::getOpenFileName(this, tr("选择左图"));
        if (left.isEmpty())
            return;
    }
    const QString right = QFileDialog::getOpenFileName(
        this, tr("选择右图"), QFileInfo(left).absolutePath(),
        tr("图片 (*.jpg *.jpeg *.png *.bmp *.gif *.webp *.tif *.tiff);;所有文件 (*)"));
    if (right.isEmpty())
        return;

    auto *win = new CompareWindow(nullptr);
    win->setAttribute(Qt::WA_DeleteOnClose);
    win->resize(1280, 820);
    win->show();
    win->loadImages(left, right);
}
