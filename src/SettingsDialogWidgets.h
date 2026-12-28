#pragma once

#include "UiStyle.h"

#include <QFontMetrics>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStringList>

#include <functional>

// ===========================================================================
// #110 Apple HIG 页内控件套件（分段控制器 / 主题预览卡 / 状态徽标）
// 色值与尺寸逐条照抄原型：
//   .ap-seg      8px 底槽 + 2px 内距 + 6px 滑块 + 12px 字
//   .ap-theme-card  16:10 缩略图 + 2px 选中描边 + 8px 间距 + 12px 标签
//   .ap-status   ● 圆点 + 12px/500 文字（ok 绿 / warn 琥珀 / 默认次要色）
// ===========================================================================

class AppleSegmentedControl : public QWidget
{
public:
    std::function<void(const QString &)> onChange;

    explicit AppleSegmentedControl(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(28);   // 2 + 24 + 2（原型 .ap-seg 总高）
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setFocusPolicy(Qt::StrongFocus);
    }

    void addItem(const QString &value, const QString &label)
    {
        m_values.append(value);
        m_labels.append(label);
        m_hover = -1;
        updateGeometry();
        update();
    }

    void setValue(const QString &value, bool notify = false)
    {
        int idx = m_values.indexOf(value);
        if (idx < 0)
            idx = 0;
        if (idx == m_current) {
            update();
            return;
        }
        m_current = idx;
        update();
        if (notify && onChange)
            onChange(m_values.value(m_current));
    }

    QString value() const { return m_values.value(m_current); }
    int count() const { return m_values.size(); }

    QSize sizeHint() const override
    {
        const QFontMetrics fm(font());
        int w = 4;   // 左右各 2px 内距
        for (int i = 0; i < m_labels.size(); ++i)
            w += fm.horizontalAdvance(m_labels.at(i)) + 22;   // 4px 11px 左右 pad
        if (m_labels.size() > 1)
            w += 2 * (m_labels.size() - 1);                   // 段间 2px
        return QSize(w, 28);
    }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box = rect().adjusted(0, 1, 0, -1);
        p.setPen(Qt::NoPen);
        p.setBrush(UiStyle::apple::segTrackColor());
        p.drawRoundedRect(box, 8, 8);

        const QFontMetrics fm(font());
        qreal x = box.left() + 2;
        for (int i = 0; i < m_labels.size(); ++i) {
            const qreal w = fm.horizontalAdvance(m_labels.at(i)) + 22;
            const QRectF item(x, box.top() + 2, w, box.height() - 4);
            if (i == m_current) {
                p.setPen(QPen(UiStyle::apple::lineStrongColor(), 0.5));
                p.setBrush(UiStyle::apple::segThumbColor());
                p.drawRoundedRect(item, 6, 6);
            } else if (i == m_hover) {
                p.setPen(Qt::NoPen);
                p.setBrush(UiStyle::apple::hoverColor());
                p.drawRoundedRect(item, 6, 6);
            }
            QFont f = font();
            f.setPixelSize(12);
            f.setWeight(i == m_current ? QFont::DemiBold : QFont::Medium);
            p.setFont(f);
            p.setPen(i == m_current ? UiStyle::apple::textColor()
                                   : UiStyle::apple::mutedColor());
            p.drawText(item, Qt::AlignCenter, m_labels.at(i));
            x += w + 2;
        }
    }

    void mousePressEvent(QMouseEvent *e) override
    {
        const int idx = indexAt(e->pos());
        if (idx >= 0 && idx != m_current) {
            m_current = idx;
            update();
            if (onChange)
                onChange(m_values.value(m_current));
        }
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        const int idx = indexAt(e->pos());
        if (idx != m_hover) {
            m_hover = idx;
            update();
        }
    }

    void leaveEvent(QEvent *) override
    {
        if (m_hover != -1) {
            m_hover = -1;
            update();
        }
    }

    void keyPressEvent(QKeyEvent *e) override
    {
        int next = m_current;
        if (e->key() == Qt::Key_Left || e->key() == Qt::Key_Up)
            next = qMax(0, m_current - 1);
        else if (e->key() == Qt::Key_Right || e->key() == Qt::Key_Down)
            next = qMin(m_values.size() - 1, m_current + 1);
        else {
            QWidget::keyPressEvent(e);
            return;
        }
        if (next != m_current) {
            m_current = next;
            update();
            if (onChange)
                onChange(m_values.value(m_current));
        }
    }

private:
    int indexAt(const QPoint &pos) const
    {
        const QFontMetrics fm(font());
        qreal x = 2;
        for (int i = 0; i < m_labels.size(); ++i) {
            const qreal w = fm.horizontalAdvance(m_labels.at(i)) + 22;
            if (pos.x() >= x && pos.x() < x + w)
                return i;
            x += w + 2;
        }
        return -1;
    }

    QStringList m_values;
    QStringList m_labels;
    int m_current = 0;
    int m_hover = -1;
};

// 主题预览卡：16:10 缩略图（浅 / 深 / 跟随系统）+ 选中蓝描边 + 标签变色。
class AppleThemeCard : public QWidget
{
public:
    QString key;   // light | dark | system
    QString title;

    explicit AppleThemeCard(QWidget *parent = nullptr) : QWidget(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover, true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumWidth(120);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setSelected(bool on)
    {
        if (property("appleSelected").toBool() == on)
            return;
        setProperty("appleSelected", on);
        update();
    }
    bool isSelected() const { return property("appleSelected").toBool(); }

    bool hasHeightForWidth() const override { return true; }
    int heightForWidth(int w) const override { return w * 10 / 16 + 28; }
    QSize sizeHint() const override { return QSize(180, 146); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const int thumbH = width() * 10 / 16;
        const QRectF thumb(0.5, 0.5, width() - 1.0, thumbH);

        // 缩略图底：浅色 / 深色 / 左右对半（跟随系统）
        QLinearGradient g(thumb.topLeft(), thumb.bottomRight());
        if (key == QLatin1String("light")) {
            g.setColorAt(0, QColor(0xf5, 0xf5, 0xf7));
            g.setColorAt(1, QColor(0xe2, 0xe8, 0xf0));
            p.setBrush(g);
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(thumb, 9, 9);
        } else if (key == QLatin1String("dark")) {
            g.setColorAt(0, QColor(0x2c, 0x2c, 0x2e));
            g.setColorAt(1, QColor(0x14, 0x14, 0x16));
            p.setBrush(g);
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(thumb, 9, 9);
        } else {
            QPainterPath clip;
            clip.addRoundedRect(thumb, 9, 9);
            p.save();
            p.setClipPath(clip);
            p.fillRect(QRectF(thumb.left(), thumb.top(), thumb.width() / 2, thumb.height()),
                       QColor(0xf5, 0xf5, 0xf7));
            p.fillRect(QRectF(thumb.center().x(), thumb.top(), thumb.width() / 2, thumb.height()),
                       QColor(0x1c, 0x1c, 0x1e));
            p.restore();
        }

        // 缩略图内的小窗口：30% 侧栏 + 70% 正文 + 三颗红绿灯 + 三行占位
        const QRectF mini = thumb.adjusted(thumb.width() * 0.12, thumb.height() * 0.14,
                                           -thumb.width() * 0.12, -thumb.height() * 0.14);
        const bool isLight = key == QLatin1String("light");
        const bool followsSystem = key == QLatin1String("system");
        const QColor lightSurface(255, 255, 255);
        const QColor darkSurface(0x1e, 0x1e, 0x20);
        const QRectF sb(mini.left(), mini.top(), mini.width() * 0.30, mini.height());
        p.setPen(Qt::NoPen);
        QPainterPath clipMini;
        clipMini.addRoundedRect(mini, 5, 5);
        p.save();
        p.setClipPath(clipMini);
        p.fillRect(mini, isLight ? lightSurface : darkSurface);
        if (followsSystem)
            p.fillRect(QRectF(mini.left(), mini.top(), mini.width() / 2, mini.height()), lightSurface);
        p.fillRect(sb, isLight || followsSystem ? QColor(0xeb, 0xeb, 0xf0)
                                                : QColor(0x2a, 0x2a, 0x2d));
        // 红绿灯
        const qreal dot = qMax(2.0, mini.height() * 0.055);
        const QColor lights[3] = { QColor(0xff, 0x5f, 0x57), QColor(0xfe, 0xbc, 0x2e),
                                   QColor(0x28, 0xc8, 0x40) };
        for (int i = 0; i < 3; ++i) {
            p.setBrush(lights[i]);
            p.drawEllipse(QPointF(sb.left() + 5 + i * (dot + 2.5), sb.top() + 5 + dot / 2),
                          dot / 2, dot / 2);
        }
        // 三行占位
        const qreal lineX = mini.left() + mini.width() * 0.30 + 7;
        const qreal lineW = mini.width() * 0.70 - 16;
        for (int i = 0; i < 3; ++i) {
            const qreal lw = i == 2 ? lineW * 0.72 : (i == 0 ? lineW * 0.55 : lineW);
            const QRectF line(lineX, mini.top() + 7 + i * 6.0, lw, 3.2);
            p.setBrush(i == 0 ? UiStyle::apple::accentColor()
                              : QColor(128, 128, 136, 90));
            p.drawRoundedRect(line, 1.6, 1.6);
        }
        p.restore();
        p.setPen(QPen(UiStyle::apple::lineStrongColor(), 0.8));
        p.setBrush(Qt::NoBrush);
        p.drawPath(clipMini);

        // 选中态：2px 主题蓝描边 + 外发光；未选中只有内描边
        if (isSelected()) {
            p.setPen(QPen(UiStyle::apple::accentColor(), 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(thumb.adjusted(1, 1, -1, -1), 8, 8);
            p.setPen(QPen(UiStyle::apple::accentSoftColor(), 3));
            p.drawRoundedRect(thumb.adjusted(-0.5, -0.5, 0.5, 0.5), 9.5, 9.5);
        } else {
            p.setPen(QPen(UiStyle::apple::cardBorderColor(), 1));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(thumb, 9, 9);
        }
        if (hasFocus() && property("kbFocus").toBool()) {
            p.setPen(QPen(UiStyle::apple::accentColor(), 1, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(thumb.adjusted(4, 4, -4, -4), 6, 6);
        }

        QFont f = font();
        f.setPixelSize(12);
        f.setWeight(isSelected() ? QFont::DemiBold : QFont::Normal);
        p.setFont(f);
        p.setPen(isSelected() ? UiStyle::apple::accentColor() : UiStyle::apple::bodyColor());
        p.drawText(QRectF(0, thumbH + 7, width(), 18), Qt::AlignCenter, title);
    }

    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && rect().contains(e->pos()) && onPick)
            onPick(key);
    }

    void keyPressEvent(QKeyEvent *e) override
    {
        if ((e->key() == Qt::Key_Space || e->key() == Qt::Key_Return
             || e->key() == Qt::Key_Enter) && onPick) {
            onPick(key);
            return;
        }
        QWidget::keyPressEvent(e);
    }

public:
    std::function<void(const QString &)> onPick;
};

// 状态徽标：● + 12px/500 文字（原型 .ap-status ok/warn/默认）。
inline QLabel *makeAppleStatusPill(const QString &text, const char *kind,
                                   QWidget *parent = nullptr)
{
    auto *lab = new QLabel(QStringLiteral("\u25CF  ") + text, parent);
    QString color = QString::fromLatin1(UiStyle::apple::muted());
    if (qstrcmp(kind, "ok") == 0)
        color = QString::fromLatin1(UiStyle::apple::ok());
    else if (qstrcmp(kind, "warn") == 0)
        color = QString::fromLatin1(UiStyle::apple::warn());
    else if (qstrcmp(kind, "danger") == 0)
        color = QString::fromLatin1(UiStyle::apple::danger());
    lab->setStyleSheet(QStringLiteral("color:%1;font-size:12px;font-weight:500;"
                                      "background:transparent;").arg(color));
    lab->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    return lab;
}

// 色板圆点（原型 .ap-swatch 22px 圆 + 选中 2px 主题蓝描边）。
inline QPushButton *makeAppleSwatch(const QString &colorHex, bool active,
                                    QWidget *parent = nullptr)
{
    auto *btn = new QPushButton(parent);
    btn->setObjectName(QStringLiteral("appleSwatch"));
    btn->setFixedSize(22, 22);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setAccessibleName(colorHex);
    btn->setStyleSheet(QStringLiteral(
        "QPushButton{background:%1;border:2px solid %2;border-radius:11px;"
        "padding:0;min-width:18px;max-width:18px;min-height:18px;max-height:18px;}"
        "QPushButton:hover{border-color:%3;}")
        .arg(colorHex,
             active ? QString::fromLatin1(UiStyle::apple::accent())
                    : QStringLiteral("transparent"),
             QString::fromLatin1(UiStyle::apple::lineStrong())));
    return btn;
}
