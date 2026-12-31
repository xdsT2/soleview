#include "MainWindow.h"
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

// 顶栏、底栏和三横菜单共享菜单绘制。图标由菜单持有，不改写共用的 QAction。
QMenu *MainWindow::buildBrowseMenu()
{
    auto *menu = ViewerMenu::create(this, 220);
    ViewerMenu::addAction(menu, actActualSize, "frame");      // 0
    ViewerMenu::addAction(menu, actFit, "fit-window");        // 9
    ViewerMenu::addAction(menu, actFitWidth, "fit-width");    // 8
    ViewerMenu::addAction(menu, actTwoL2R, "book");
    ViewerMenu::addAction(menu, actTwoR2L, "book");
    menu->addSeparator();
    actStretchSmall->setChecked(Config::instance().stretchSmall());
    ViewerMenu::addAction(menu, actStretchSmall, "size");     // Z
    return menu;
}

// 幻灯片放映：停止放映 + 1~9 秒（Ctrl+1~9）+ 10/15/20/25/30/60/90 秒 + 循环 + 随机（19 项）
QMenu *MainWindow::buildSlideshowMenu(StyledMenu *parentMenu)
{
    auto *menu = parentMenu ? ViewerMenu::create(parentMenu, 220, /*nested=*/true)
                            : ViewerMenu::create(this, 220);
    QAction *stop = ViewerMenu::addCheckableItem(menu, tr("停止放映"), QStringLiteral("Ctrl+0"), !m_slideshow, [this]() {
        if (m_slideshow) {
            actSlideshow->setChecked(false);
        }
    });
    menu->setActionIcon(stop, "stop", "slide_stop");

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
        menu->setHintId(a, "slide_interval");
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
    menu->setActionIcon(loop, "transition", "slide_loop");
    menu->setActionIcon(random, "shuffle", "slide_random");
    return menu;
}

// 书签：添加书签 / 编辑书签 / 删除所有书签 / 书签设置（6 项含 2 条分隔）
QMenu *MainWindow::buildBookmarkMenu()
{
    auto *menu = ViewerMenu::create(this, 220);
    ViewerMenu::addAction(menu, actFavorite, "bookmark");
    menu->setActionIcon(ViewerMenu::addMenuItem(menu, tr("编辑书签"), QStringLiteral("F3"),
                     [this]() { onEditBookmarks(); }), "pencil");
    menu->addSeparator();
    QAction *clearAll = ViewerMenu::addMenuItem(menu, tr("删除所有书签"), QString(), [this]() {
        Config::instance().settings().setValue(QStringLiteral("favorites"), QStringList());
        m_toast->showMessage(tr("已删除所有书签"));
    });
    menu->setActionIcon(clearAll, "trash");
    menu->addSeparator();
    menu->setActionIcon(ViewerMenu::addMenuItem(menu, tr("书签设置"), QString(), [this]() { onSettings(); }), "sliders");
    return menu;
}

// 编辑：反色 / Gamma / 垂直翻转 / 水平翻转 / 转换图片 / 壁纸 / 打印 / 编辑器（8 项）
QMenu *MainWindow::buildEditMenu()
{
    auto *menu = ViewerMenu::create(this, 220);
    actNegative->setChecked(m_negative);
    ViewerMenu::addAction(menu, actNegative, "invert");      // Ctrl+I
    ViewerMenu::addAction(menu, actGamma, "eq");             // Ctrl+G
    ViewerMenu::addAction(menu, actFlipV, "flip-v");
    ViewerMenu::addAction(menu, actFlipH, "flip-h");
    menu->addSeparator();
    ViewerMenu::addAction(menu, actBatchConvert, "imageproc");
    ViewerMenu::addAction(menu, actWallpaper, "monitor");
    ViewerMenu::addAction(menu, actPrint, "printer");
    ViewerMenu::addAction(menu, actPrintPreview, "printer");
    ViewerMenu::addAction(menu, actOpenWithEditor, "image-edit");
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
    auto *menu = parentMenu ? ViewerMenu::create(parentMenu, 220, /*nested=*/true)
                            : ViewerMenu::create(this, 220);
    auto transferTo = [this, menu](const QString &label, const QString &shortcut,
                                   const QString &key, bool moveFile) {
        QAction *action = ViewerMenu::addMenuItem(menu, label, shortcut, [this, key, moveFile]() {
            executePhotoFolderTransfer(key, moveFile);
        });
        menu->setActionIcon(action, moveFile ? "folder-next" : "copy",
                            moveFile ? "folder_move" : "folder_copy");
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
    menu->setActionIcon(panelAct, "folder", "folder_panel");
    QAction *paths = ViewerMenu::addMenuItem(menu, tr("设置图片文件夹…"), QString(), [this]() { onSettings(); });
    QAction *openFolder = ViewerMenu::addMenuItem(menu, tr("打开图片文件夹 1"), QString(), [this]() {
        openPhotoFolderIndex(1);
    });
    menu->setActionIcon(paths, "sliders", "folder_settings");
    menu->setActionIcon(openFolder, "folder-open", "folder_open");
    if (Config::instance().contextCopy()) {
        menu->addSeparator();
        ViewerMenu::addAction(menu, actCopyToClipboard, "copy", "copy_clipboard");
    }
    return menu;
}

// 系统菜单（原型未定义，保留"更多"菜单：收纳 5 个下拉不再出现的既有功能，
// 避免已实现的动作丢失入口）
QMenu *MainWindow::buildSystemMenu()
{
    // #124：顶栏右键 /「更多」入口改用与汉堡菜单同源的自绘 StyledMenu
    // （不透明实底 + 13px 圆角 + 1px 发丝边框 + 顶部内高光），替换此前裸
    // QMenu 的旧版方角样式；最小宽留足以完整显示 Ctrl+Shift+S 等长快捷键。
    auto *menu = ViewerMenu::create(this, 268);
    if (m_psdDoc.valid()) {
        auto *layers = new QAction(tr("图层"), menu);
        layers->setCheckable(true);
        layers->setChecked(m_layerPanel && m_layerPanel->isVisible());
        connect(layers, &QAction::triggered, this, &MainWindow::togglePsdLayers);
        ViewerMenu::addAction(menu, layers, "layers");
        menu->addSeparator();
    }
    // 统一「打开」入口：原「打开文件夹」已并入 actOpen，actOpenFolder 只作
    // 旧配置里 F 备用键的动作别名，不进本菜单，不作为独立菜单项出现。
    ViewerMenu::addAction(menu, actOpen, "image");
    ViewerMenu::addAction(menu, actSaveAs, "save-edit");
    menu->addSeparator();
    ViewerMenu::addAction(menu, actSlideshow, "play");
    ViewerMenu::addAction(menu, actPrevFrame, "chevron-left");
    ViewerMenu::addAction(menu, actNextFrame, "chevron-right");
    // 注：独立裁剪命令 actCrop 已在 4b643ff 退役，此处不再加入。
    ViewerMenu::addAction(menu, actResize, "resize");
    menu->addSeparator();
    ViewerMenu::addAction(menu, actDark, "moon");
    ViewerMenu::addAction(menu, actSettings, "settings");
    ViewerMenu::addAction(menu, actAbout, "info");
    menu->addSeparator();
    ViewerMenu::addAction(menu, actQuit, "logout");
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
