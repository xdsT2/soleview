#include "DockPalette.h"

#include "AppIcon.h"
#include "DockLabels.h"
#include "UiStyle.h"

#include <QGridLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QToolButton>

namespace {
constexpr int kMaxColumns = 4;
constexpr int kTilePadding = 30; // 左右边距、图文间距和焦点框

class Tile final : public QToolButton
{
public:
    Tile(const QString &key, DockPalette *palette) : QToolButton(palette), m_palette(palette)
    {
        setProperty("dockKey", key);
        setObjectName(QStringLiteral("dockPaletteTile"));
        setText(dockKeyLabel(key));
        setAccessibleName(text());
        setToolTip(text());
        setCursor(Qt::OpenHandCursor);
        setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        setIconSize(QSize(16, 16));
        setFocusPolicy(Qt::StrongFocus);
        setMinimumWidth(76);
        setFixedHeight(34);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStylePainter painter(this);
        QStyleOptionToolButton option;
        initStyleOption(&option);
        const int available = width() - option.iconSize.width() - kTilePadding;
        option.text = option.fontMetrics.elidedText(text(), Qt::ElideRight, qMax(0, available));
        painter.drawComplexControl(QStyle::CC_ToolButton, option);
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        QToolButton::mousePressEvent(event);
        if (event->button() == Qt::LeftButton && m_palette->onPress)
            m_palette->onPress(this, event->globalPosition().toPoint(),
                               property("dockKey").toString());
    }

    void mouseDoubleClickEvent(QMouseEvent *event) override
    {
        // 第一次单击已触发添加，避免网格回流后又添加落到指针下的下一项。
        if (event->button() == Qt::LeftButton)
            event->accept();
        else
            QToolButton::mouseDoubleClickEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
            if (!event->isAutoRepeat())
                click();
            event->accept();
            return;
        }
        QToolButton::keyPressEvent(event);
    }

private:
    DockPalette *m_palette;
};

QIcon separatorIcon(QColor ink, qreal dpr)
{
    QPixmap image(QSize(16, 16) * dpr);
    image.setDevicePixelRatio(dpr);
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(8, 1), QPointF(8, 15));
    p.end();
    return QIcon(image);
}
} // namespace

DockPalette::DockPalette(QWidget *parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("dockPalZone"));
    setAttribute(Qt::WA_StyledBackground);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 8, 10, 10);
    layout->setSpacing(6);
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    auto *title = new QLabel(tr("可用按钮区"), this);
    title->setObjectName(QStringLiteral("dockPalTitle"));
    row->addWidget(title);
    m_hint = new QLabel(tr("点击或拖到上方添加，拖回此处移出"), this);
    m_hint->setObjectName(QStringLiteral("dockPalHint"));
    m_hint->setWordWrap(true);
    row->addWidget(m_hint, 1);
    m_separator = createButton(QString::fromLatin1(DockLayout::Key::Separator));
    m_separator->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    m_separator->setFixedSize(qMax(84, m_separator->fontMetrics().horizontalAdvance(
        m_separator->text()) + 50), 28);
    row->addWidget(m_separator);
    layout->addLayout(row);

    m_grid = new QGridLayout;
    m_grid->setSpacing(6);
    layout->addLayout(m_grid);
    for (const QString &key : DockLayout::availablePalette({}))
        m_buttons.append(createButton(key));
    refreshIcons();
}

QToolButton *DockPalette::createButton(const QString &key)
{
    auto *button = new Tile(key, this);
    connect(button, &QToolButton::clicked, this, [this, key]() {
        if (onAdd)
            onAdd(key);
    });
    return button;
}

void DockPalette::refreshIcons()
{
    const QColor ink = UiStyle::apple::textColor();
    m_separator->setIcon(separatorIcon(ink, devicePixelRatioF()));
    for (auto *button : m_buttons) {
        const QString key = button->property("dockKey").toString();
        const QString icon = DockLayout::iconId(key);
        // 倍率按钮本身就是文字胶囊，不再左边重复绘制一遍文字。
        if (icon.isEmpty()) {
            button->setIconSize(QSize(0, 0));
            button->setToolButtonStyle(Qt::ToolButtonTextOnly);
        } else {
            button->setIcon(AppIcon::icon(icon, ink, 16));
        }
    }
}

void DockPalette::setOrder(const QStringList &order)
{
    for (auto *button : m_buttons)
        button->setVisible(!order.contains(button->property("dockKey").toString()));
    arrangeButtons(true);
}

void DockPalette::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    arrangeButtons(false);
}

void DockPalette::arrangeButtons(bool orderChanged)
{
    // 同一语言按最长按钮决定列数。拖入或移出单个按钮时保持其余落点稳定。
    int tileWidth = 1;
    for (auto *button : m_buttons) {
        const int label = button->fontMetrics().horizontalAdvance(button->text());
        tileWidth = qMax(tileWidth, label + button->iconSize().width() + kTilePadding);
    }
    const int gap = m_grid->horizontalSpacing();
    const int available = (contentsRect() - layout()->contentsMargins()).width();
    const int columns = qBound(1, (available + gap) / (tileWidth + gap), kMaxColumns);
    if (!orderChanged && m_columns == columns)
        return;
    m_columns = columns;
    for (int col = 0; col < kMaxColumns; ++col)
        m_grid->setColumnStretch(col, col < columns ? 1 : 0);
    int index = 0;
    for (auto *button : m_buttons) {
        m_grid->removeWidget(button);
        if (!button->isHidden()) {
            m_grid->addWidget(button, index / columns, index % columns);
            ++index;
        }
    }
}

void DockPalette::showRemoval(const QString &key)
{
    if (key == m_removing)
        return;
    m_removing = key;
    m_hint->setText(removing() ? tr("松开鼠标，移出「%1」").arg(dockKeyLabel(key))
                               : tr("点击或拖到上方添加，拖回此处移出"));
    update();
}

void DockPalette::clearDrag()
{
    m_separator->setDown(false);
    for (auto *button : m_buttons)
        button->setDown(false);
    showRemoval({});
}

void DockPalette::paintEvent(QPaintEvent *event)
{
    QWidget::paintEvent(event);
    if (!removing())
        return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor tint = UiStyle::apple::dangerColor();
    painter.setPen(QPen(tint, 1.5, Qt::DashLine));
    tint.setAlpha(20);
    painter.setBrush(tint);
    painter.drawRoundedRect(QRectF(rect()).adjusted(1, 1, -1, -1), 9, 9);
}
