#include "MainWindow.h"

#include <QAction>
#include <QKeySequence>

QHash<QString, QString> MainWindow::appMenuShortcutOverrides() const
{
    // 可改绑的命令以已安装的 QAction 为准。空串也有效，表示用户关闭了该快捷键。
    const auto key = [](QAction *action, int preferred = 0, const QString &symbol = {}) {
        if (preferred && action->shortcuts().contains(QKeySequence(preferred)))
            return symbol;
        return action->shortcut().toString(QKeySequence::NativeText);
    };
    return {
        { QStringLiteral("open_image"), key(actOpen, Qt::Key_F2, QStringLiteral("F2")) },
        { QStringLiteral("delete_file"), key(actDelete) },
        { QStringLiteral("print"), key(actPrint) },
        { QStringLiteral("print_preview"), key(actPrintPreview) },
        { QStringLiteral("nav_next"), key(actNext, Qt::Key_Right, QStringLiteral("→")) },
        { QStringLiteral("nav_prev"), key(actPrev, Qt::Key_Left, QStringLiteral("←")) },
        { QStringLiteral("view_actual"), key(actActualSize) },
        { QStringLiteral("view_fit"), key(actFit) },
        { QStringLiteral("zoom_in"), key(actZoomIn, Qt::Key_Plus, QStringLiteral("+")) },
        { QStringLiteral("zoom_out"), key(actZoomOut, Qt::Key_Minus, QStringLiteral("−")) },
    };
}
