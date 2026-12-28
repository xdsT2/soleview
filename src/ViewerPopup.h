#pragma once

#include <QMenu>

namespace ViewerPopup {

inline void markTopBarMenu(QMenu *menu)
{
    if (menu)
        menu->setProperty("topBarOwnedPopup", true);
}

inline bool isTopBarPopup(QWidget *popup)
{
    for (QObject *o = popup; o; o = o->parent()) {
        if (o->property("topBarOwnedPopup").toBool())
            return true;
    }
    return false;
}

} // namespace ViewerPopup
