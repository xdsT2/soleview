#pragma once

#include "DockEdit.h"

#include <QWidget>

#include <functional>

class QScrollArea;

// 单行底栏预览。绘制、命中和插线共用 cellRect，坐标均为本部件的逻辑像素。
class DockPreviewBar final : public QWidget
{
public:
    explicit DockPreviewBar(QScrollArea *host);

    std::function<void(QPoint, const DockEdit::Item &)> onPress;
    std::function<void(const DockEdit::Change &)> onChange;
    std::function<void()> onSelection;

    const DockEdit::Change &state() const { return m_state; }
    void setState(const DockEdit::Change &state);
    void setStyleKey(const QString &key);
    const QString &styleKey() const { return m_style; }
    QSize sizeHint() const override;
    QRect cellRect(int index) const;
    int insertionAt(QPoint local) const;
    int insertion() const { return m_before; }
    void feedback(int source, int before);
    void clearDrag();

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    int indexAt(QPoint local) const;
    int contentStart() const;
    int horizontalPad() const;
    void updateMetrics();
    void select(int index);
    void revealFocus();
    void paintEntry(QPainter &p, int index, const QRect &cell) const;

    QScrollArea *m_host;
    DockEdit::Change m_state;
    QString m_style = QStringLiteral("floating");
    QList<QRect> m_cells;
    int m_hovered = -1;
    std::optional<int> m_pressed;
    int m_focused = -1;
    int m_source = -1;
    int m_before = -1;
    bool m_keyboardFocus = false;
};
