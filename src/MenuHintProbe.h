#pragma once

#include "CtxMenu.h"

#include <QApplication>
#include <QHelpEvent>
#include <QSet>
#include <QTextStream>
#include <QToolTip>

#include <functional>

namespace MenuHintProbe {

// 仅检查命令，不触发命令。各层选一项向真实控件发送 ToolTip 事件，验证开关与命中。
inline void record(QMenu *root, const QString &name, QTextStream &out, const QString &shots)
{
    QSet<QString> sampled;
    int count = 0, missing = 0;
    const auto inspect = [&](StyledMenu *menu, QAction *action, const QString &level, QRect rect,
                             const QString &path, const QString &submenu = QString()) {
        const QString hint = menu->itemHint(action);
        ++count;
        if (hint.isEmpty())
            ++missing;
        out << level << '\t' << menu->displayLabel(action) << '\t' << menu->displayShortcut(action)
            << '\t' << hint;
        if (!shots.isEmpty()) {
            out << '\t' << path << '\t' << submenu << '\t' << rect.x() << ',' << rect.y()
                << ',' << rect.width() << ',' << rect.height();
        }
        out << '\n';
        if (sampled.contains(level) || hint.isEmpty() || !rect.isValid())
            return;
        sampled.insert(level);
        const QPoint pos = rect.center();
        QHelpEvent help(QEvent::ToolTip, pos, menu->mapToGlobal(pos));
        QApplication::sendEvent(menu, &help);
        const QString shown = QToolTip::text().simplified();
        out << "hover." << level << '=' << shown << '\n';
        if (!shots.isEmpty()) {
            for (auto *widget : QApplication::topLevelWidgets()) {
                if (widget->windowType() == Qt::ToolTip && widget->isVisible())
                    widget->grab().save(shots + u'.' + level + QStringLiteral(".tip.png"));
            }
        }
    };
    const std::function<void(QMenu *, int, const QString &)> visit =
        [&](QMenu *base, int depth, const QString &path) {
        auto *menu = qobject_cast<StyledMenu *>(base);
        if (!menu || depth > 3)
            return;
        menu->ensurePolished();
        // QWidget::adjustSize 对顶层窗套用屏幕 2/3 上限，可能截掉菜单末几行。
        menu->resize(menu->sizeHint());
        const bool popup = !shots.isEmpty()
            && QGuiApplication::platformName() == QLatin1String("offscreen");
        if (popup) {
            menu->popup(QPoint(30, 24));
            QApplication::processEvents();
        }
        if (!shots.isEmpty())
            menu->grab().save(shots + u'.' + path + QStringLiteral(".png"));
        int lastBottom = 0;
        for (auto *a : menu->actions())
            if (a->isVisible() && !a->isSeparator())
                lastBottom = qMax(lastBottom, menu->actionGeometry(a).bottom() + 1);
        out << name << depth << ".size=" << menu->width() << 'x' << menu->height()
            << " bottom=" << lastBottom << '\n';
        if (auto *context = qobject_cast<CtxMenu *>(menu)) {
            int index = 0;
            for (auto *a : context->quickActions()) {
                inspect(menu, a, QStringLiteral("quick"), context->quickButtonRect(index), path);
                ++index;
            }
        }
        int child = 0;
        for (auto *a : menu->actions()) {
            if (!a->isVisible() || a->isSeparator() || CtxMenu::isQuickSpacer(a))
                continue;
            const QString nested = a->menu() ? path + u'-' + QString::number(++child) : QString();
            inspect(menu, a, name + QString::number(depth), menu->actionGeometry(a), path, nested);
            if (a->menu())
                visit(a->menu(), depth + 1, nested);
        }
        if (popup)
            menu->hide();
    };
    visit(root, 1, name);
    out << name << ".items=" << count << " missing=" << missing << '\n';
    QToolTip::hideText();
    root->deleteLater();
}

} // namespace MenuHintProbe
