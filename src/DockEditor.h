#pragma once

#include "DockEdit.h"

#include <QCoreApplication>
#include <QWidget>

#include <functional>

class DockPalette;
class DockPreviewBar;
class QLabel;
class QPushButton;
class QScrollArea;

// 编辑器仅维护局部预览和本次编辑历史。运行态与配置由 SettingsDialog.DockPage 接管。
class DockEditor final : public QWidget
{
    Q_DECLARE_TR_FUNCTIONS(SettingsDialog)
public:
    explicit DockEditor(QWidget *parent);
    std::function<bool(const QStringList &)> apply;

    void load(const QStringList &custom);
    void setStyleKey(const QString &key);
    void resetOrder();
    void refreshIcons();

    const DockEdit::Change &state() const;
    DockPreviewBar *preview() const { return m_preview; }
    DockPalette *palette() const { return m_palette; }

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    using History = QList<DockEdit::Change>;
    void commit(const DockEdit::Change &next);
    void restore(History &from, History &to);
    void showState(const DockEdit::Change &next);
    void refreshSelection();

    DockPreviewBar *m_preview = nullptr;
    DockPalette *m_palette = nullptr;
    QScrollArea *m_scroll = nullptr;
    QLabel *m_selection = nullptr;
    QPushButton *m_remove = nullptr;
    History m_undo;
    History m_redo;
};
