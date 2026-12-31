#include "MainWindow.h"

#include <QAction>
#include <QKeySequence>

QHash<QString, QAction *> MainWindow::appMenuFileActions() const
{
    return {
        { QStringLiteral("save_as"), actSaveAs },
        { QStringLiteral("wallpaper"), actWallpaper },
        { QStringLiteral("copy_folder"), actCopyToFolder },
        { QStringLiteral("open_editor"), actOpenWithEditor },
        { QStringLiteral("print"), actPrint },
        { QStringLiteral("print_preview"), actPrintPreview },
    };
}

QHash<QString, QString> MainWindow::appMenuShortcutOverrides() const
{
    // 可改绑的命令以已安装的 QAction 为准。空串也有效，表示用户关闭了该快捷键。
    const auto key = [](QAction *action, int preferred = 0, const QString &symbol = {}) {
        if (preferred && action->shortcuts().contains(QKeySequence(preferred)))
            return symbol;
        return action->shortcut().toString(QKeySequence::NativeText);
    };
    QHash<QString, QString> shortcuts{
        { QStringLiteral("open_image"), key(actOpen, Qt::Key_F2, QStringLiteral("F2")) },
        { QStringLiteral("delete_file"), key(actDelete) },
        { QStringLiteral("nav_next"), key(actNext, Qt::Key_Right, QStringLiteral("→")) },
        { QStringLiteral("nav_prev"), key(actPrev, Qt::Key_Left, QStringLiteral("←")) },
        { QStringLiteral("view_actual"), key(actActualSize) },
        { QStringLiteral("view_fit"), key(actFit) },
        { QStringLiteral("view_fitwidth"), key(actFitWidth) },
        { QStringLiteral("view_two_l2r"), key(actTwoL2R) },
        { QStringLiteral("view_two_r2l"), key(actTwoR2L) },
        { QStringLiteral("zoom_lock"), key(actZoomLock) },
        { QStringLiteral("zoom_in"), key(actZoomIn, Qt::Key_Plus, QStringLiteral("+")) },
        { QStringLiteral("zoom_out"), key(actZoomOut, Qt::Key_Minus, QStringLiteral("−")) },
    };
    const auto fileActions = appMenuFileActions();
    for (auto it = fileActions.cbegin(); it != fileActions.cend(); ++it)
        shortcuts.insert(it.key(), key(it.value()));
    return shortcuts;
}
