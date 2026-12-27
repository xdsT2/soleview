#pragma once

#include "DockEdit.h"
#include "SettingsDrag.h"

#include <QTimer>

class DockPalette;
class DockPreviewBar;
class QScrollArea;

// 只在当前页的预览条和可用区之间拖放，页面空白处松手不作修改。
class DockDragController final : public SettingsDrag<DockEdit::Item>
{
public:
    DockDragController(QScrollArea *scroll, DockPreviewBar *preview, DockPalette *palette);

private:
    QPixmap badge(const DockEdit::Item &item, QWidget *source) const override;
    DockEdit::Proposal target(const DockEdit::Item &item, QPoint global, bool feedback);
    void updatePan(QPoint global);
    void clearFeedback();

    QScrollArea *m_scroll;
    DockPreviewBar *m_preview;
    DockPalette *m_palette;
    QTimer m_pan;
    DockEdit::Item m_item;
    QPoint m_point;
    int m_step = 0;
};
