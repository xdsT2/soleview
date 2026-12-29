#include "MainWindow.h"
#include "ArchiveStore.h"
#include "Chrome.h"
#include "Config.h"
#include "ViewerMenuActions.h"

#include <QDir>

namespace {

// 不检查路径是否存在。旧路径可能位于掉线的网络盘，菜单展开不能等文件系统。
QString shortName(StyledMenu *menu, const QString &path)
{
    QString name = menu->fontMetrics().elidedText(ArchiveStore::displayName(path),
                                                  Qt::ElideMiddle, 260);
    return name.replace(u'&', QLatin1String("&&"));
}

} // namespace

void MainWindow::addHistoryMenu(StyledMenu *root)
{
    auto *menu = ViewerMenu::addSubmenu(root, tr("浏览记录"), "clock", "history");
    auto &cfg = Config::instance();
    const bool enabled = cfg.rememberBrowsedFolders();
    const auto recent = enabled ? m_history.recent(cfg.recentFiles()) : QStringList();
    if (!m_history.jumps().isEmpty()) {
        auto *jumps = ViewerMenu::addSubmenu(menu, tr("进度条跳转记录"), "clock", "history_jumps");
        populateJumpHistory(jumps);
        menu->addSeparator();
    }
    if (recent.isEmpty()) {
        auto *empty = menu->addAction(enabled ? tr("暂无浏览记录") : tr("已关闭浏览记录"));
        empty->setEnabled(false);
        menu->setHintId(empty, "history_empty");
    }
    for (const auto &path : recent) {
        auto *item = menu->addAction(shortName(menu, path), this, [this, path] { openFile(path); });
        menu->setActionIcon(item, "image");
        menu->setItemHint(item, QDir::toNativeSeparators(path));
    }
    menu->addSeparator();
    auto *clear = menu->addAction(tr("清空记录"), this, [this] {
        m_history.clear();
        Config::instance().settings().setValue(QStringLiteral("recent_files"), QStringList());
        m_toast->showMessage(tr("已清空浏览记录和跳转记录"));
    });
    clear->setEnabled(!recent.isEmpty() || !cfg.recentFiles().isEmpty() || !m_history.jumps().isEmpty());
    menu->setActionIcon(clear, "trash", "history_clear");
}

void MainWindow::jumpFromSlider(int fileIndex)
{
    if (!m_dir || !m_dir->isValid() || fileIndex < 0 || fileIndex >= m_dir->count())
        return;
    m_history.jump(m_dir->current(), m_dir->files().at(fileIndex));
    onActivateImage(fileIndex);
}

void MainWindow::populateJumpHistory(StyledMenu *menu)
{
    // 保存路径而非易变的序号。排序或刷新后重新定位，已移除的项不跳到同序号的其它图。
    for (const auto &path : m_history.jumps()) {
        const int index = m_dir->files().indexOf(path);
        if (index < 0 || index == m_dir->index())
            continue;
        const QString title = tr("第 %1 张 · %2").arg(pageForIndex(index)).arg(shortName(menu, path));
        auto *item = menu->addAction(title, this, [this, path] {
            const int now = m_dir->files().indexOf(path);
            if (now < 0) {
                m_toast->showMessage(tr("这张图片已不在当前列表中"), Chrome::Toast::Tone::Info);
                return;
            }
            jumpFromSlider(now);
        });
        menu->setActionIcon(item, "clock");
        menu->setItemHint(item, QDir::toNativeSeparators(path));
    }
    if (menu->isEmpty()) {
        auto *empty = menu->addAction(tr("暂无跳转记录"));
        empty->setEnabled(false);
        menu->setHintId(empty, "history_jumps");
    }
}
