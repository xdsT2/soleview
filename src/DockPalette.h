#pragma once

#include <QCoreApplication>
#include <QWidget>

#include <functional>

class QGridLayout;
class QLabel;
class QToolButton;

// 可用区只显示尚未使用的动作。分隔线单独保留，反复添加。
class DockPalette final : public QWidget
{
    Q_DECLARE_TR_FUNCTIONS(SettingsDialog)
public:
    explicit DockPalette(QWidget *parent);
    std::function<void(QToolButton *, QPoint, const QString &)> onPress;
    std::function<void(const QString &)> onAdd;

    void setOrder(const QStringList &order);
    void refreshIcons();
    void showRemoval(const QString &key);
    void clearDrag();
    bool removing() const { return !m_removing.isEmpty(); }

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    QToolButton *createButton(const QString &key);
    void arrangeButtons(bool orderChanged);
    int m_columns = 0;
    QGridLayout *m_grid = nullptr;
    QLabel *m_hint = nullptr;
    QToolButton *m_separator = nullptr;
    QList<QToolButton *> m_buttons;
    QString m_removing;
};
