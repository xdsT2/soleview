#include "LayerPanel.h"

#include <QAbstractButton>
#include <QEnterEvent>
#include <QEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSizePolicy>
#include <QVBoxLayout>

#include <cmath>
#include <functional>

#include "AppIcon.h"
#include "HudShell.h"
#include "UiStyle.h"

namespace {

constexpr int kHeaderH = 38;
constexpr int kBodyTop = 9;
constexpr int kBodyBottom = 11;
constexpr int kBodyInsetX = 9;
constexpr int kCompositeH = 32;
constexpr int kDividerBlock = 8;   // 3 + 1 + 4
constexpr int kRowH = 36;
constexpr int kRowGap = 4;
constexpr int kHintH = 44;

QString cssRgba(const QColor &c)
{
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

// 自绘眼睛按钮：可见 Filled 苹果蓝 / 隐藏 Regular 次要色，悬停有轻底。
class EyeButton : public QAbstractButton
{
public:
    explicit EyeButton(QWidget *parent = nullptr) : QAbstractButton(parent)
    {
        setCheckable(true);
        setFixedSize(24, 24);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (underMouse() || isDown()) {
            p.setPen(Qt::NoPen);
            p.setBrush(isDown() ? HudStyle::press() : HudStyle::hover());
            p.drawRoundedRect(r, 6, 6);
        }
        if (hasFocus()) {
            p.setPen(QPen(HudStyle::accentRing(), 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        }
        const QColor ink = isChecked() ? HudStyle::accentHi()
                         : (underMouse() ? HudStyle::text() : HudStyle::secondary());
        p.translate(QPointF(rect().center()));
        AppIcon::paint(p, isChecked() ? QStringLiteral("eye") : QStringLiteral("eye-off"),
                       QRectF(-7.5, -7.5, 15, 15), ink,
                       isChecked() ? AppIcon::Style::Filled : AppIcon::Style::Regular);
    }
};

// 图层行：自绘行底 + 36×26 棋盘格缩略图 + 名称/混合·透明度两行读数；
// 整行点击选择图层（预览），眼睛单独切显隐。
class LayerRow : public QWidget
{
public:
    LayerRow(int index, const QString &name, const QImage &thumb, bool visible,
             int opacity, const QString &blendKey, bool selected, QWidget *parent = nullptr)
        : QWidget(parent), m_index(index), m_name(name), m_thumb(thumb),
          m_opacity(opacity), m_selected(selected)
    {
        setFixedHeight(kRowH);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        const QString blend = (blendKey.isEmpty() || blendKey == QLatin1String("norm"))
                                  ? tr("正常") : blendKey;
        const int pct = qRound(qBound(0, opacity, 255) * 100.0 / 255.0);
        m_meta = QStringLiteral("%1 · %2%").arg(blend).arg(pct);
        m_visible = visible;

        m_eye = new EyeButton(this);
        m_eye->setChecked(visible);
        m_eye->setGeometry(7, (kRowH - 24) / 2, 24, 24);
        m_eye->setToolTip(visible ? tr("隐藏该图层") : tr("显示该图层"));
        m_eye->setAccessibleName(QStringLiteral("%1，%2").arg(
            name, visible ? tr("可见") : tr("隐藏")));
        setAccessibleName(m_eye->accessibleName());
        setToolTip(name);
    }

    std::function<void()> onEye;
    std::function<void()> onActivate;
    EyeButton *eyeButton() const { return m_eye; }

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->pos()) && onActivate) {
            onActivate();
        }
        QWidget::mouseReleaseEvent(event);
    }

    void enterEvent(QEnterEvent *event) override
    {
        m_hover = true;
        update();
        QWidget::enterEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        m_hover = false;
        update();
        QWidget::leaveEvent(event);
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);

        const QRectF row = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (m_selected) {
            p.setPen(QPen(HudStyle::accentBorder(), 1));
            p.setBrush(HudStyle::accentSoft());
            p.drawRoundedRect(row, 8, 8);
        } else if (m_hover) {
            p.setPen(Qt::NoPen);
            p.setBrush(HudStyle::hover());
            p.drawRoundedRect(row, 8, 8);
        }

        // 36×26 缩略图 + 透明棋盘格（每格 6px）
        const QRectF thumb(39, 5, 36, 26);
        QPainterPath thumbClip;
        thumbClip.addRoundedRect(thumb, 4, 4);
        p.save();
        p.setClipPath(thumbClip);
        const QColor chkA = HudStyle::light() ? QColor(160, 160, 168, 64)
                                              : QColor(160, 160, 168, 72);
        const QColor chkB = HudStyle::light() ? QColor(255, 255, 255, 150)
                                              : QColor(220, 220, 226, 42);
        for (int y = 0; y < 26; y += 6) {
            for (int x = 0; x < 36; x += 6) {
                const bool a = ((x / 6) + (y / 6)) % 2 == 0;
                p.fillRect(QRectF(thumb.left() + x, thumb.top() + y, 6, 6),
                           a ? chkA : chkB);
            }
        }
        if (!m_thumb.isNull()) {
            p.setOpacity(m_visible ? 0.94 : 0.42);
            p.drawImage(thumb, m_thumb);
            p.setOpacity(1.0);
        }
        p.restore();
        p.setPen(QPen(HudStyle::cardBorder(), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(thumb.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);

        // 名称 + 混合模式·透明度读数（隐藏行整体压到 46%）
        p.setOpacity(m_visible ? 1.0 : 0.46);
        const qreal metaX = 39 + 36 + 8;
        const int metaW = qMax(20, int(width() - metaX - 7));
        QFont nameFont = UiStyle::font(12);
        p.setFont(nameFont);
        p.setPen(HudStyle::text());
        const QString elided = QFontMetrics(nameFont).elidedText(m_name, Qt::ElideRight, metaW);
        p.drawText(QRectF(metaX, 4, metaW, 17), Qt::AlignLeft | Qt::AlignVCenter, elided);
        QFont opFont = UiStyle::font(10);
        p.setFont(opFont);
        p.setPen(HudStyle::tertiary());
        p.drawText(QRectF(metaX, 20, metaW, 13), Qt::AlignLeft | Qt::AlignVCenter,
                   QFontMetrics(opFont).elidedText(m_meta, Qt::ElideRight, metaW));
        p.setOpacity(1.0);
    }

private:
    int m_index = -1;
    QString m_name;
    QString m_meta;
    QImage m_thumb;
    int m_opacity = 255;
    bool m_visible = true;
    bool m_selected = false;
    bool m_hover = false;
    EyeButton *m_eye = nullptr;
};

class GroupButton : public QAbstractButton
{
public:
    GroupButton(const QString &name, bool collapsed, int depth, QWidget *parent)
        : QAbstractButton(parent), m_collapsed(collapsed), m_depth(depth)
    {
        setText(name);
        setFixedHeight(32);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        const QRectF row = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        if (underMouse() || isDown()) {
            p.setPen(Qt::NoPen);
            p.setBrush(isDown() ? HudStyle::press() : HudStyle::hover());
            p.drawRoundedRect(row, 8, 8);
        }
        if (hasFocus()) {
            p.setPen(QPen(HudStyle::accentRing(), 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(row.adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
        }
        const int indent = 4 + m_depth * 12;
        const QColor ink = HudStyle::secondary();
        AppIcon::paint(p, m_collapsed ? QStringLiteral("chevron-right")
                                      : QStringLiteral("chevron-down"),
                       QRectF(12 + indent, height() / 2.0 - 6, 12, 12), ink,
                       m_collapsed ? AppIcon::Style::Regular : AppIcon::Style::Filled);
        AppIcon::paint(p, QStringLiteral("folder"),
                       QRectF(28 + indent, height() / 2.0 - 7, 14, 14), ink);
        QFont f = UiStyle::font(12);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(HudStyle::text());
        const int textX = 48 + indent;
        const int textW = qMax(10, width() - textX - 8);
        const QString elided = QFontMetrics(f).elidedText(text(), Qt::ElideRight, textW);
        p.drawText(QRectF(textX, 0, textW, height()), Qt::AlignLeft | Qt::AlignVCenter, elided);
    }

private:
    bool m_collapsed = false;
    int m_depth = 0;
};

} // namespace

// 顶部标题行：标题 + 可见/总数副标 + 关闭热区 + 底部分隔线。
class LayerHeader : public QWidget
{
public:
    explicit LayerHeader(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(kHeaderH);
        setAttribute(Qt::WA_NoSystemBackground, true);
    }

    void setCountText(const QString &text)
    {
        if (m_count != text) {
            m_count = text;
            update();
        }
    }

    HudToolButton *closeBtn = nullptr;

protected:
    void resizeEvent(QResizeEvent *event) override
    {
        QWidget::resizeEvent(event);
        if (closeBtn) {
            closeBtn->move(width() - 7 - closeBtn->width(), (height() - closeBtn->height()) / 2);
        }
    }

    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        const QString title = tr("图层");
        QFont tf = UiStyle::font(13);
        tf.setWeight(QFont::DemiBold);
        p.setFont(tf);
        p.setPen(HudStyle::text());
        const QRectF titleRect(13, 0, width(), height());
        p.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, title);
        const int titleW = QFontMetrics(tf).horizontalAdvance(title);
        if (!m_count.isEmpty()) {
            QFont sf = UiStyle::font(11);
            p.setFont(sf);
            p.setPen(HudStyle::tertiary());
            p.drawText(QRectF(13 + titleW + 6, 0, width(), height()),
                       Qt::AlignLeft | Qt::AlignVCenter, m_count);
        }
        p.setPen(QPen(HudStyle::hairline(), 1));
        p.drawLine(QPointF(0, height() - 0.5), QPointF(width(), height() - 0.5));
    }

private:
    QString m_count;
};

// 整图（全部合成）一键还原按钮：自绘 Apple 卡片态。
class CompositeButton : public QPushButton
{
public:
    explicit CompositeButton(QWidget *parent = nullptr) : QPushButton(parent)
    {
        setObjectName(QStringLiteral("layerComposite"));
        setCheckable(true);
        setFixedHeight(kCompositeH);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::TabFocus);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setRenderHint(QPainter::TextAntialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        const bool on = isChecked();
        p.setPen(QPen(on ? HudStyle::accentBorder() : HudStyle::cardBorder(), 1));
        if (on) {
            p.setBrush(HudStyle::accentSoft());
        } else if (underMouse() || isDown()) {
            p.setBrush(isDown() ? HudStyle::press() : HudStyle::hover());
        } else {
            p.setBrush(HudStyle::cardBg());
        }
        p.drawRoundedRect(r, 8, 8);
        if (hasFocus()) {
            p.setPen(QPen(HudStyle::accentRing(), 1.5));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(1, 1, -1, -1), 7, 7);
        }
        QFont f = UiStyle::font(12);
        p.setFont(f);
        p.setPen(on ? HudStyle::accentHi() : HudStyle::text());
        p.drawText(QRectF(11, 0, width() - 60, height()),
                   Qt::AlignLeft | Qt::AlignVCenter, tr("整图（全部合成）"));
        QFont sf = UiStyle::font(11);
        p.setFont(sf);
        p.setPen(on ? HudStyle::accentHi() : HudStyle::tertiary());
        p.drawText(QRectF(10, 0, width() - 20, height()),
                   Qt::AlignRight | Qt::AlignVCenter, on ? tr("当前") : tr("还原"));
    }
};

LayerPanel::LayerPanel(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("layerPanel"));
    setFixedWidth(PanelWidth);
    // 空壳：底板/文字全部自绘或由本地 QSS 管，不依赖共享 panelQss 的旧色值。
    setAttribute(Qt::WA_StyledBackground, true);

    m_backdrop = new HudBackdrop(this);
    m_backdrop->setGeometry(rect());
    m_backdrop->lower();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_header = new LayerHeader(this);
    auto *close = new HudToolButton(HudToolButton::Close, tr("关闭 (Tab)"), m_header);
    m_header->closeBtn = close;
    connect(close, &QPushButton::clicked, this, &LayerPanel::closeRequested);
    root->addWidget(m_header);

    auto *body = new QWidget(this);
    auto *bl = new QVBoxLayout(body);
    bl->setContentsMargins(kBodyInsetX, kBodyTop, kBodyInsetX, kBodyBottom);
    bl->setSpacing(0);
    root->addWidget(body, 1);

    auto *composite = new CompositeButton(body);
    connect(composite, &QPushButton::clicked, this, &LayerPanel::compositeSelected);
    bl->addWidget(composite);
    bl->addSpacing(3);
    auto *divider = new QFrame(body);
    divider->setFixedHeight(1);
    divider->setStyleSheet(QStringLiteral("background: %1; border: 0;")
                               .arg(cssRgba(HudStyle::hairline())));
    bl->addWidget(divider);
    bl->addSpacing(4);

    m_scroll = new QScrollArea(body);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scroll->viewport()->setAutoFillBackground(false);
    auto *content = new QWidget;
    content->setAutoFillBackground(false);
    m_rows = new QVBoxLayout(content);
    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->setSpacing(kRowGap);
    m_rows->addStretch(1);
    m_scroll->setWidget(content);
    bl->addWidget(m_scroll, 1);

    m_hint = new QLabel(body);
    m_hint->setObjectName(QStringLiteral("layerHint"));
    m_hint->setWordWrap(true);
    m_hint->setFixedHeight(kHintH);
    m_hint->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_hint->hide();
    bl->addWidget(m_hint);

    m_effect = new HudEffect(this);
    setGraphicsEffect(m_effect);
    refreshTheme();
}

void LayerPanel::refreshTheme()
{
    if (m_scroll) {
        const QString thumb = cssRgba(HudStyle::light() ? QColor(0, 0, 0, 62)
                                                        : QColor(255, 255, 255, 72));
        m_scroll->setStyleSheet(QStringLiteral(
            "QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; border: 0; }"
            "QScrollBar:vertical { background: transparent; width: 6px; margin: 0; }"
            "QScrollBar::handle:vertical { background: %1; border-radius: 3px; min-height: 24px; }"
            "QScrollBar::add-line, QScrollBar::sub-line { height: 0; }"
            "QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }")
                             .arg(thumb));
    }
    if (m_hint) {
        m_hint->setStyleSheet(QStringLiteral(
            "QLabel { color: %1; background: %2; border-radius: 5px; padding: 6px 8px;"
            " font-size: 11px; }")
            .arg(cssRgba(HudStyle::secondary()), cssRgba(HudStyle::cardBg())));
    }
    update();
    for (QWidget *w : findChildren<QWidget *>()) {
        w->update();
    }
}

void LayerPanel::setBackdropSource(QWidget *canvasViewport)
{
    if (m_backdrop) {
        m_backdrop->setSource(canvasViewport);
    }
}

void LayerPanel::showHud()
{
    m_closing = false;
    setVisible(true);
    raise();
}

void LayerPanel::dismiss()
{
    if (m_closing || !isVisible()) {
        return;
    }
    m_closing = true;
    hudAnimateDismiss(this, m_effect, [this]() { m_closing = false; });
}

void LayerPanel::hideNow()
{
    m_closing = false;
    hudStopAnimations(this);
    if (m_effect) {
        m_effect->setScaleOn(false);
        m_effect->setProgress(1.0);
    }
    setVisible(false);
}

void LayerPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    refreshTheme();
    if (m_backdrop) {
        m_backdrop->invalidate();   // 面板位置/画布内容都可能变了
    }
    hudAnimateShow(this, m_effect);
}

void LayerPanel::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_backdrop) {
        m_backdrop->setGeometry(rect());
        m_backdrop->invalidate();
    }
}

void LayerPanel::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange) {
        refreshTheme();
    }
}

QVector<int> LayerPanel::visibleLayerIndexes() const
{
    // 倒序遍历（psd_sdk 底层在前，面板顶层在上），用深度栈匹配嵌套分组。
    //
    // 关键点：不能只记「最近遇到的 groupStart」。遇到内层组时它会覆盖掉外层组，
    // 父组的折叠状态就丢了；groupEnd 也必须真的出栈，否则栈永远不平。
    // 判定「这一行要不要显示」的唯一依据是：栈里有没有一个已折叠的组。
    QVector<int> out;
    QVector<int> stack;   // 当前所处的组头层索引，栈底是外层
    out.reserve(m_doc.layers.size());
    for (int i = m_doc.layers.size() - 1; i >= 0; --i) {
        const PsdLayer &L = m_doc.layers.at(i);
        // 组尾：弹出对应组头，本身不是可见行
        if (L.groupEnd) {
            if (!stack.isEmpty()) {
                stack.pop_back();
            }
            continue;
        }
        // 祖先链里只要有一个组折叠着，本行就整行不显示（组头也一样，
        // 折叠父组时嵌套子组应该连带消失）
        bool hidden = false;
        for (int g : stack) {
            if (m_collapsed.value(g, false)) {
                hidden = true;
                break;
            }
        }
        if (L.groupStart) {
            if (!hidden) {
                out.append(i);
            }
            // 无论本行显示与否都要入栈：它的子层仍需按它的折叠状态判定
            stack.push_back(i);
            continue;
        }
        if (!hidden) {
            out.append(i);
        }
    }
    return out;
}

int LayerPanel::preferredHeight() const
{
    // 与 rebuild() 同一份可见行判定。
    // 固定开销：标题 38 + 上 9 + 整图 32 + 分隔块 8 + 下 11 = 98（取 100 含底缘）。
    // 每行 36 + 行距 4（末行无行距）：rowsH = n*36 + (n-1)*4。
    // 简化合成提示行另加 44。
    const int rows = visibleLayerIndexes().size();
    const int rowsH = rows > 0 ? rows * kRowH + (rows - 1) * kRowGap : 0;
    const int base = kHeaderH + kBodyTop + kCompositeH + kDividerBlock + kBodyBottom;
    const int h = base + 2 + rowsH + (m_simplified ? kHintH : 0);
    return qBound(180, h, 620);
}

void LayerPanel::toggleGroup(int index)
{
    if (index < 0 || index >= m_doc.layers.size()) return;
    m_collapsed[index] = !m_collapsed.value(index, false);
    rebuild();
}

void LayerPanel::updateHeaderCount()
{
    int total = 0;
    int vis = 0;
    for (int i = 0; i < m_doc.layers.size(); ++i) {
        const PsdLayer &L = m_doc.layers.at(i);
        if (L.groupStart || L.groupEnd) {
            continue;
        }
        ++total;
        if (i < m_visible.size() ? m_visible.at(i) : L.visible) {
            ++vis;
        }
    }
    if (m_header) {
        m_header->setCountText(total > 0 ? QStringLiteral("%1 / %2").arg(vis).arg(total)
                                         : QString());
    }
}

void LayerPanel::setDocument(const PsdDocument &doc, const QVector<bool> &visible,
                             int selectedIndex, bool simplified)
{
    m_doc = doc;
    m_visible = visible;
    m_selected = selectedIndex;
    m_simplified = simplified;
    rebuild();
}

void LayerPanel::rebuild()
{
    while (m_rows->count() > 1) {
        QLayoutItem *it = m_rows->takeAt(0);
        if (it->widget()) delete it->widget();
        delete it;
    }
    if (auto *comp = findChild<QPushButton *>(QStringLiteral("layerComposite")))
        comp->setChecked(m_selected < 0);
    updateHeaderCount();

    if (m_simplified) {
        m_hint->setText(tr("可见性预览为简化合成，不还原混合模式 / 蒙版；原始合成图未改动。"));
        m_hint->show();
    } else {
        m_hint->hide();
    }

    // psd_sdk 层顺序为「底层在前」，面板按文档顺序倒序显示（顶层在上）。
    for (int i : visibleLayerIndexes()) {
        const PsdLayer &L = m_doc.layers.at(i);
        if (L.groupStart) {
            const bool collapsed = m_collapsed.value(i, false);
            auto *fold = new GroupButton(L.name, collapsed, L.groupDepth, this);
            fold->setAccessibleName(tr("%1，%2").arg(
                L.name, collapsed ? tr("已折叠") : tr("已展开")));
            fold->setToolTip(collapsed ? tr("展开分组") : tr("折叠分组"));
            connect(fold, &QAbstractButton::clicked, this, [this, i]() { toggleGroup(i); });
            m_rows->insertWidget(m_rows->count() - 1, fold);
            continue;
        }

        const bool visible = i < m_visible.size() ? m_visible.at(i) : L.visible;
        auto *row = new LayerRow(i, L.name, L.image, visible, L.opacity, L.blendKey,
                                 m_selected == i);
        if (!L.previewable) {
            row->setToolTip(L.limitation.isEmpty() ? tr("该图层无法单独预览") : L.limitation);
        }
        auto *eye = row->eyeButton();
        if (eye) {
            QObject::connect(eye, &QAbstractButton::clicked, this,
                             [this, i]() { emit eyeToggled(i); });
        }
        row->onActivate = [this, i]() { emit layerSelected(i); };
        m_rows->insertWidget(m_rows->count() - 1, row);
    }
    emit contentChanged();   // 折叠/展开后让主窗口按内容重排面板高度
}
