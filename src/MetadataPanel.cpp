#include "MetadataPanel.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColorSpace>
#include <QDesktopServices>
#include <QEnterEvent>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFontMetrics>
#include <QFutureWatcher>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMap>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QVariantAnimation>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <QtMath>

#include <cmath>
#include <functional>

#include "AppIcon.h"
#include "ExifParser.h"
#include "HudShell.h"
#include "NetworkIo.h"
#include "PathNormalize.h"
#include "UiStyle.h"

using namespace UiStyle;   // 尺寸令牌仍取 hud::；Apple HIG 色统一取 HudStyle::。

namespace {

constexpr int kHeaderH      = 44;
constexpr int kPagePadX     = 10;
constexpr int kPagePadTop   = 10;
constexpr int kPagePadBottom= 12;
constexpr int kPageGap      = 10;
constexpr int kCardPadX     = 10;
constexpr int kCardPadY     = 8;
constexpr int kSectionH     = 18;
constexpr int kHistHeadH    = 24;   // #124 直方图标题多留 6px 底距，文字不被下方框吃字
constexpr int kRowH         = 22;
constexpr int kMapRowH      = 20;
constexpr int kCardRadius   = 10;
constexpr int kHistCanvasH  = 62;
constexpr int kHistViewH    = 77;   // 62 画布 + 3 + 12 坐标
constexpr int kHistBodyTop  = 8;
constexpr int kHistBodyH    = kHistBodyTop + kHistViewH;   // 85
constexpr int kHistCardExpanded = kCardPadY * 2 + kHistHeadH + kHistBodyH;   // 125
constexpr int kHistCardFolded   = kCardPadY * 2 + kHistHeadH;               // 40

QString cssColor(const QColor &c)
{
    // Qt QSS 的 rgba 使用 0..255 整数 alpha；UiStyle 既有串采用小数写法也兼容，
    // 这里统一输出整数避免解析差异。
    return QStringLiteral("rgba(%1,%2,%3,%4)")
        .arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());
}

QFont panelFont(int px, QFont::Weight weight = QFont::Normal)
{
    QFont f = UiStyle::font(px);
    f.setWeight(weight);
    return f;
}

// EXIF 标签显示名翻译（键是数据面标识，保持中文不译；显示经 translate 查译文）。
QString exifDisplayLabel(const QString &key)
{
    return QCoreApplication::translate("MetadataPanel", key.toUtf8().constData());
}

const struct { const char *key; } kExifLabelSources[] = {
    { QT_TRANSLATE_NOOP("MetadataPanel", "相机制造商") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "相机型号") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "镜头") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "软件") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "作者") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "版权") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "拍摄时间") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "ISO") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "曝光时间") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "光圈") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "焦距") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "曝光补偿") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "GPS 纬度") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "GPS 经度") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "宽度") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "高度") },
};

const struct { const char *key; } kPerfLabelSources[] = {
    { QT_TRANSLATE_NOOP("MetadataPanel", "信息") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "性能") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "性能检测") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "清理缓存") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "重新测速") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "概览") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "链路耗时分布") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "总耗时") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "加载路径") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "缓存状态") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "首帧预览") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "信息探测") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "图像解码") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "色彩转换") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "渲染上屏") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "资源占用") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "主缓存池") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "图像内存") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "像素缓冲") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "加载峰值") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "进程占用") },
    { QT_TRANSLATE_NOOP("MetadataPanel", "CPU 占用") },
};

} // namespace

// ---------------------------------------------------------------------------
// 直方图：RGB 三通道叠加 + 亮度轮廓（Apple HIG 信息页卡片内 62px 画布）。
// ---------------------------------------------------------------------------
class HistogramView : public QWidget
{
public:
    explicit HistogramView(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(kHistViewH);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setBins(const int *r, const int *g, const int *b, const int *l)
    {
        for (int i = 0; i < 64; ++i) {
            m_r[i] = r[i];
            m_g[i] = g[i];
            m_b[i] = b[i];
            m_l[i] = l[i];
        }
        update();
    }

    void clearBins()
    {
        for (int i = 0; i < 64; ++i) {
            m_r[i] = m_g[i] = m_b[i] = m_l[i] = 0;
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF canvas(0.5, 0.5, width() - 1.0, kHistCanvasH);
        QPainterPath clip;
        clip.addRoundedRect(canvas, 6, 6);
        p.fillPath(clip, HudStyle::light() ? QColor(0, 0, 0, 13) : QColor(0, 0, 0, 56));

        // 四分参考竖线
        p.save();
        p.setClipPath(clip);
        p.setPen(QPen(HudStyle::light() ? QColor(0, 0, 0, 14) : QColor(255, 255, 255, 17), 1));
        for (int k = 1; k < 4; ++k) {
            const qreal x = canvas.left() + canvas.width() * k / 4.0;
            p.drawLine(QPointF(x, canvas.top()), QPointF(x, canvas.bottom()));
        }

        int peak = 1;
        for (int i = 2; i < 62; ++i) {
            peak = qMax(peak, qMax(qMax(m_r[i], m_g[i]), qMax(m_b[i], m_l[i])));
        }
        const QRectF plot(canvas.left(), canvas.top() + 3, canvas.width(),
                          canvas.height() - 6);
        auto drawSeries = [&](const int *arr, const QColor &fill, const QColor &stroke) {
            QPainterPath path;
            path.moveTo(plot.left(), plot.bottom());
            for (int i = 0; i < 64; ++i) {
                const qreal x = plot.left() + plot.width() * i / 63.0;
                const qreal ratio = qMin(1.0, double(arr[i]) / peak);
                const qreal y = plot.bottom() - ratio * plot.height();
                path.lineTo(x, y);
            }
            path.lineTo(plot.right(), plot.bottom());
            path.closeSubpath();
            p.fillPath(path, fill);
            if (stroke.isValid()) {
                p.setPen(QPen(stroke, 1.0));
                p.setBrush(Qt::NoBrush);
                p.drawPath(path);
            }
        };
        const bool light = HudStyle::light();
        drawSeries(m_r, QColor(255, 69, 58, light ? 84 : 70), QColor());
        drawSeries(m_g, QColor(48, 209, 88, light ? 84 : 70), QColor());
        drawSeries(m_b, QColor(10, 132, 255, light ? 98 : 84), QColor());
        drawSeries(m_l, light ? QColor(0, 0, 0, 26) : QColor(255, 255, 255, 50),
                   light ? QColor(0, 0, 0, 110) : QColor(255, 255, 255, 135));
        p.restore();

        p.setPen(QPen(HudStyle::cardBorder(), 1));
        p.setBrush(Qt::NoBrush);
        p.drawPath(clip);

        // 0 / 128 / 255 刻度
        QFont f = UiStyle::font(10);
        p.setFont(f);
        p.setPen(HudStyle::tertiary());
        const QRectF axis(0, kHistCanvasH + 2, width(), 12);
        p.drawText(axis, Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("0"));
        p.drawText(axis, Qt::AlignHCenter | Qt::AlignVCenter, QStringLiteral("128"));
        p.drawText(axis, Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("255"));
    }

private:
    int m_r[64] = {};
    int m_g[64] = {};
    int m_b[64] = {};
    int m_l[64] = {};
};

// ---------------------------------------------------------------------------
// Apple 分段控件（信息｜性能）：轨道卡片底 + 中性高亮胶囊（#110 同源）。
// ---------------------------------------------------------------------------
class PageSegments : public QWidget
{
public:
    explicit PageSegments(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(28);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
    }

    QSize sizeHint() const override { return QSize(160, 28); }
    QSize minimumSizeHint() const override { return QSize(120, 28); }

    std::function<void(int)> onPicked;
    void setCurrent(int index)
    {
        if (m_current != index) {
            m_current = index;
            update();
        }
    }
    QRect segmentRect(int index) const
    {
        const int w = width() / 2;
        return QRect(qBound(0, index, 1) * w, 0, w, height());
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF track(0.5, 0.5, width() - 1.0, height() - 1.0);
        p.setPen(QPen(HudStyle::cardBorder(), 1));
        p.setBrush(HudStyle::cardBg());
        p.drawRoundedRect(track, 8, 8);

        const QStringList labels{ QCoreApplication::translate("MetadataPanel", "信息"),
                                  QCoreApplication::translate("MetadataPanel", "性能") };
        for (int i = 0; i < 2; ++i) {
            const QRectF seg = QRectF(segmentRect(i)).adjusted(2, 2, -2, -2);
            const bool on = (m_current == i);
            if (on) {
                p.setPen(QPen(HudStyle::light() ? QColor(0, 0, 0, 18)
                                                : QColor(255, 255, 255, 22), 1));
                p.setBrush(HudStyle::light() ? QColor(255, 255, 255)
                                             : QColor(255, 255, 255, 36));
                p.drawRoundedRect(seg.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
            } else if (m_hover == i) {
                p.setPen(Qt::NoPen);
                p.setBrush(HudStyle::hover());
                p.drawRoundedRect(seg, 6, 6);
            }
            QFont f = UiStyle::font(12);
            f.setWeight(on ? QFont::DemiBold : QFont::Normal);
            p.setFont(f);
            p.setPen(on ? HudStyle::text() : HudStyle::secondary());
            p.drawText(seg, Qt::AlignCenter, labels.at(i));
        }
        if (hasFocus() && property("kbFocus").toBool()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(HudStyle::accentRing(), 2));
            p.drawRoundedRect(track.adjusted(-1, -1, 1, 1), 9, 9);
        }
    }

    void mousePressEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && onPicked) {
            onPicked(segmentRect(0).contains(event->pos()) ? 0 : 1);
            event->accept();
            return;
        }
        QWidget::mousePressEvent(event);
    }

    void mouseMoveEvent(QMouseEvent *event) override
    {
        const int hover = segmentRect(0).contains(event->pos()) ? 0 : 1;
        if (hover != m_hover) {
            m_hover = hover;
            update();
        }
        QWidget::mouseMoveEvent(event);
    }

    void leaveEvent(QEvent *event) override
    {
        if (m_hover != -1) {
            m_hover = -1;
            update();
        }
        QWidget::leaveEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        int next = m_current;
        if (event->key() == Qt::Key_Left) {
            next = 0;
        } else if (event->key() == Qt::Key_Right) {
            next = 1;
        } else {
            QWidget::keyPressEvent(event);
            return;
        }
        if (next != m_current && onPicked) {
            onPicked(next);
        }
        event->accept();
    }

private:
    int m_current = 0;
    int m_hover = -1;
};

// ---------------------------------------------------------------------------
// 四色链路耗时条（信息探测 蓝 / 图像解码 绿 / 色彩转换 琥珀 / 渲染上屏 紫）。
// ---------------------------------------------------------------------------
class PerfBar : public QWidget
{
public:
    explicit PerfBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(8);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void setValues(double infoMs, double decodeMs, double colorMs, double renderMs)
    {
        m_values = { infoMs, decodeMs, colorMs, renderMs };
        update();
    }
    void clearValues() { m_values.clear(); update(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box(0.0, 0.0, width(), height());
        QPainterPath clip;
        clip.addRoundedRect(box, 4, 4);
        p.fillPath(clip, QColor(128, 128, 136, HudStyle::light() ? 33 : 41));

        double total = 0.0;
        for (double v : m_values) {
            if (v > 0.0) {
                total += v;
            }
        }
        if (total <= 0.0 || m_values.size() != 4) {
            return;
        }
        p.save();
        p.setClipPath(clip);
        const QColor colors[4] = { HudStyle::blue(), HudStyle::green(),
                                   HudStyle::amber(), HudStyle::purple() };
        const qreal gap = 1.5;
        const qreal avail = qMax<qreal>(0.0, width() - gap * 3);
        qreal x = 0.0;
        for (int i = 0; i < 4; ++i) {
            const double v = qMax(0.0, m_values[i]);
            if (v <= 0.0) {
                continue;
            }
            const qreal w = avail * v / total;
            p.fillRect(QRectF(x, 0, qMax<qreal>(1.0, w - (i < 3 ? gap : 0.0)), height()),
                       colors[i]);
            x += w;
        }
        p.restore();
    }

private:
    QList<double> m_values;
};

// 资源占用进度条（主缓存池 used / limit）。
class MemBar : public QWidget
{
public:
    explicit MemBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setFixedHeight(5);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    void setRatio(qreal ratio)
    {
        m_ratio = qBound<qreal>(0.0, ratio, 1.0);
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF box(0.0, 0.0, width(), height());
        QPainterPath clip;
        clip.addRoundedRect(box, 2.5, 2.5);
        p.fillPath(clip, QColor(128, 128, 136, HudStyle::light() ? 42 : 56));
        if (m_ratio > 0.0) {
            QRectF fill(0.0, 0.0, width() * m_ratio, height());
            QPainterPath fillPath;
            fillPath.addRoundedRect(fill, 2.5, 2.5);
            p.fillPath(fillPath, HudStyle::accent());
        }
    }

private:
    qreal m_ratio = 0.0;
};

// ---------------------------------------------------------------------------
// 38×22 Apple Blue 开关（性能检测）：轨道 38×22、滑块 18、内边距 2；
// 外部热区 48×30 以便命中，保持原有 QCheckBox* 探针接口。
// ---------------------------------------------------------------------------
class HudSwitch : public QCheckBox
{
public:
    explicit HudSwitch(QWidget *parent = nullptr) : QCheckBox(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        m_anim = new QVariantAnimation(this);
        m_anim->setDuration(160);
        m_anim->setEasingCurve(QEasingCurve::OutCubic);
        connect(m_anim, &QVariantAnimation::valueChanged, this,
                [this](const QVariant &v) { m_pos = v.toReal(); update(); });
        connect(this, &QCheckBox::toggled, this, [this](bool on) {
            const qreal target = on ? 1.0 : 0.0;
            if (!isVisible() || qFuzzyCompare(m_pos, target)) {
                m_anim->stop();
                m_pos = target;
                update();
                return;
            }
            m_anim->stop();
            m_anim->setStartValue(m_pos);
            m_anim->setEndValue(target);
            m_anim->start();
        });
    }
    QSize sizeHint() const override { return QSize(48, 30); }
    QSize minimumSizeHint() const override { return sizeHint(); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF track((width() - 38) / 2.0, (height() - 22) / 2.0, 38, 22);
        const bool on = isChecked();
        p.setPen(Qt::NoPen);
        p.setBrush(on ? HudStyle::accent() : HudStyle::switchOff());
        p.drawRoundedRect(track, 11, 11);
        const qreal knobX = track.left() + 2 + 16.0 * m_pos;
        p.setBrush(QColor(0, 0, 0, 40));
        p.drawEllipse(QRectF(knobX, track.top() + 3, 18, 18));
        p.setBrush(HudStyle::knob());
        p.drawEllipse(QRectF(knobX, track.top() + 2, 18, 18));
        if (hasFocus() && property("kbFocus").toBool()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(HudStyle::accentRing(), 2));
            p.drawRoundedRect(track.adjusted(-4, -4, 4, 4), 15, 15);
        }
    }

    bool hitButton(const QPoint &) const override { return true; }

private:
    QVariantAnimation *m_anim = nullptr;
    qreal m_pos = 0.0;
};

// 信息页卡片底：Apple 卡片（--sv-card）+ 1px 描边 + 10px 圆角。
class HudCard : public QWidget
{
public:
    explicit HudCard(QWidget *parent = nullptr) : QWidget(parent) {}
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        p.setPen(QPen(HudStyle::cardBorder(), 1));
        p.setBrush(HudStyle::cardBg());
        p.drawRoundedRect(r, kCardRadius, kCardRadius);
    }
};

// 单行参数：常态零图标，悬停行底微亮 + 行末浮出复制图标；单击复制该值，
// 1.2s 绿色「✓ 已复制」反馈。
namespace {

class CopyRow : public QWidget
{
public:
    CopyRow(const QString &key, const QString &value, int fontPx, QWidget *parent)
        : QWidget(parent), m_key(key), m_value(value), m_px(fontPx)
    {
        setFixedHeight(kRowH);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        setToolTip(value);
        setAccessibleName(QStringLiteral("%1: %2").arg(key, value));
        m_timer = new QTimer(this);
        m_timer->setSingleShot(true);
        m_timer->setInterval(1200);
        connect(m_timer, &QTimer::timeout, this, [this]() {
            m_copied = false;
            update();
        });
    }

    std::function<void(const QString &)> onCopied;

protected:
    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton && rect().contains(event->pos())) {
            QApplication::clipboard()->setText(m_value);
            m_copied = true;
            m_timer->start();
            update();
            if (onCopied) {
                onCopied(m_value);
            }
            event->accept();
            return;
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
        if (m_hover || m_copied) {
            p.setPen(Qt::NoPen);
            p.setBrush(HudStyle::hover());
            p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
        }
        const QFont kf = panelFont(m_px);
        const QFont vf = panelFont(m_px);
        const QFontMetrics fmk(kf);
        const int padX = 5;
        int keyW = fmk.horizontalAdvance(m_key);
        keyW = qMin(keyW, qMax(20, int(width() * 0.46)));
        p.setFont(kf);
        p.setPen(HudStyle::secondary());
        p.drawText(QRectF(padX, 0, keyW, height()), Qt::AlignLeft | Qt::AlignVCenter, m_key);

        const QFont bf = panelFont(10, QFont::DemiBold);
        const QString copiedText = tr("✓ 已复制");
        const int copiedW = QFontMetrics(bf).horizontalAdvance(copiedText);
        const int slotW = m_copied ? copiedW : 14;
        const int rightPad = 5;
        const int valueLeft = padX + keyW + 8;
        const int valueRight = int(width()) - rightPad - slotW - 6;
        const int valueW = qMax(0, valueRight - valueLeft);
        p.setFont(vf);
        p.setPen(HudStyle::text());
        const QString shown = QFontMetrics(vf).elidedText(m_value, Qt::ElideRight, valueW);
        p.drawText(QRectF(valueLeft, 0, valueW, height()),
                   Qt::AlignRight | Qt::AlignVCenter, shown);

        const QRectF slotRect(width() - rightPad - slotW, 0, slotW, height());
        if (m_copied) {
            p.setFont(bf);
            p.setPen(HudStyle::green());
            p.drawText(slotRect, Qt::AlignRight | Qt::AlignVCenter, copiedText);
        } else if (m_hover) {
            AppIcon::paint(p, QStringLiteral("copy"),
                           QRectF(slotRect.center().x() - 6, slotRect.center().y() - 6, 12, 12),
                           HudStyle::accentHi());
        }
    }

private:
    QString m_key;
    QString m_value;
    int m_px = 12;
    bool m_hover = false;
    bool m_copied = false;
    QTimer *m_timer = nullptr;
};

QString formatPerfMs(double ms)
{
    if (ms < 0.0) {
        return QStringLiteral("—");
    }
    return QStringLiteral("%1 ms").arg(QString::number(ms, 'f', 1));
}

QString formatPerfBytes(qint64 bytes)
{
    if (bytes < 0) {
        return QStringLiteral("—");
    }
    if (bytes >= 1024LL * 1024 * 1024) {
        return QStringLiteral("%1 GB").arg(QString::number(bytes / 1073741824.0, 'f', 2));
    }
    if (bytes >= 1024 * 1024) {
        return QStringLiteral("%1 MB").arg(QString::number(bytes / 1048576.0, 'f', 1));
    }
    if (bytes >= 1024) {
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 0));
    }
    return QStringLiteral("%1 B").arg(bytes);
}

QString formatDms(double deg, QChar positive, QChar negative)
{
    const QChar hem = deg >= 0 ? positive : negative;
    qreal a = qAbs(deg);
    const int d = int(a);
    a = (a - d) * 60.0;
    const int m = int(a);
    const qreal s = (a - m) * 60.0;
    return QStringLiteral("%1 %2°%3'%4\"")
        .arg(hem).arg(d).arg(m).arg(s, 0, 'f', 2);
}

} // namespace

// ---------------------------------------------------------------------------

MetadataPanel::MetadataPanel(QWidget *parent) : QWidget(parent)
{
}

QSize MetadataPanel::sizeHint() const
{
    return QSize(m_contentWidth > 0 ? m_contentWidth : PanelWidth, m_fixedHeight);
}

void MetadataPanel::buildUi()
{
    setObjectName(QStringLiteral("infoPanel"));
    setStyleSheet(panelQss());

    m_backdrop = new HudBackdrop(this);
    m_backdrop->setSource(m_backdropSource);
    m_backdrop->setGeometry(rect());
    m_backdrop->lower();

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    m_body = new QWidget(this);
    m_bodyLayout = new QVBoxLayout(m_body);
    m_bodyLayout->setContentsMargins(0, 0, 0, 0);
    m_bodyLayout->setSpacing(0);
    root->addWidget(m_body);

    // —— 标题栏（44px）：全宽分段控件 + 复制全部 28×28 + 关闭 28×28 ——
    m_header = new QWidget(m_body);
    m_header->setFixedHeight(kHeaderH);
    auto *hl = new QHBoxLayout(m_header);
    hl->setContentsMargins(kPagePadX, 8, kPagePadX, 8);
    hl->setSpacing(6);
    m_segments = new PageSegments(m_header);
    m_segments->onPicked = [this](int index) { setPage(index); };
    m_segments->installEventFilter(this);
    hl->addWidget(m_segments, 1);

    m_copyBtn = new HudToolButton(HudToolButton::Copy, QString(), m_header);
    updateCopyButton();
    connect(m_copyBtn, &QPushButton::clicked, this, [this]() {
        const bool perf = m_page == 1;
        const QString text = perf ? performanceText() : copyText();
        if (text.isEmpty())
            return;
        QApplication::clipboard()->setText(text);
        updateCopyButton(true);
        emit copied(perf);
    });
    m_copyBtn->installEventFilter(this);
    hl->addWidget(m_copyBtn);
    auto *closeBtn = new HudToolButton(HudToolButton::Close, tr("关闭 (Tab)"), m_header);
    connect(closeBtn, &QPushButton::clicked, this, [this]() { dismiss(); });
    closeBtn->installEventFilter(this);
    hl->addWidget(closeBtn);
    m_bodyLayout->addWidget(m_header);

    m_scroller = new QScrollArea(m_body);
    m_scroller->setFrameShape(QFrame::NoFrame);
    m_scroller->setFocusPolicy(Qt::NoFocus);
    m_scroller->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_scroller->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scroller->setStyleSheet(QStringLiteral(
        "QScrollArea{background:transparent;border:none;}"
        "QScrollBar:vertical{background:transparent;width:5px;margin:6px 0;}"
        "QScrollBar::handle:vertical{background:rgba(128,128,128,130);border-radius:2px;min-height:22px;}"
        "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0;}"
        "QScrollBar::add-page:vertical,QScrollBar::sub-page:vertical{background:none;}"));
    m_scroller->viewport()->setAutoFillBackground(false);
    m_pageHost = new QWidget;
    m_scroller->setWidget(m_pageHost);
    m_pageHost->setAutoFillBackground(false);
    auto *ph = new QVBoxLayout(m_pageHost);
    ph->setContentsMargins(0, 0, 0, 0);
    ph->setSpacing(0);
    m_bodyLayout->addWidget(m_scroller, 1);

    buildInfoPage();
    buildPerfPage();
    ph->addWidget(m_infoPage);
    ph->addWidget(m_perfPage);
    syncPageVisibility();

    m_copyFlashTimer = new QTimer(this);
    m_copyFlashTimer->setSingleShot(true);
    m_copyFlashTimer->setInterval(1200);
    connect(m_copyFlashTimer, &QTimer::timeout, this, [this]() {
        updateCopyButton();
    });

    m_effect = new HudEffect(this);
    setGraphicsEffect(m_effect);
}

void MetadataPanel::buildInfoPage()
{
    m_infoPage = new QWidget(m_pageHost);
    auto *il = new QVBoxLayout(m_infoPage);
    il->setContentsMargins(kPagePadX, kPagePadTop, kPagePadX, kPagePadBottom);
    il->setSpacing(kPageGap);

    // —— 直方图卡片（可折叠：保留 histtoggle 探针链路）——
    m_histCard = new HudCard(m_infoPage);
    auto *hcl = new QVBoxLayout(m_histCard);
    hcl->setContentsMargins(kCardPadX, kCardPadY, kCardPadX, kCardPadY);
    hcl->setSpacing(0);

    auto *histHead = new QWidget(m_histCard);
    histHead->setFixedHeight(kHistHeadH);
    auto *hhl = new QHBoxLayout(histHead);
    hhl->setContentsMargins(0, 0, 0, 0);
    hhl->setSpacing(6);
    m_histToggle = new QPushButton(tr("▾ 直方图"), histHead);
    m_histToggle->setObjectName(QStringLiteral("histToggle"));
    m_histToggle->setFlat(true);
    m_histToggle->setCursor(Qt::PointingHandCursor);
    m_histToggle->setFocusPolicy(Qt::NoFocus);
    m_histToggle->setFixedHeight(kHistHeadH);
    m_histToggle->setFont(panelFont(11, QFont::DemiBold));
    connect(m_histToggle, &QPushButton::clicked, this, [this]() {
        m_histExpanded = !m_histExpanded;
        m_histToggle->setText(m_histExpanded ? tr("▾ 直方图") : tr("▸ 直方图"));
        if (m_histBody) {
            m_histBody->setVisible(m_histExpanded);
        }
        updateHeights();
        emit heightChanged();
    });
    hhl->addWidget(m_histToggle);
    hhl->addStretch(1);
    auto *histSub = new QLabel(tr("RGB · 亮度"), histHead);
    histSub->setObjectName(QStringLiteral("infoSectionSub"));
    histSub->setFont(UiStyle::font(10));
    hhl->addWidget(histSub);
    hcl->addWidget(histHead);

    m_histBody = new QWidget(m_histCard);
    m_histBody->setFixedHeight(kHistBodyH);
    auto *hbl = new QVBoxLayout(m_histBody);
    hbl->setContentsMargins(0, kHistBodyTop, 0, 0);
    hbl->setSpacing(0);
    m_histogram = new HistogramView(m_histBody);
    hbl->addWidget(m_histogram);
    hcl->addWidget(m_histBody);
    il->addWidget(m_histCard);

    // —— 动态 EXIF 卡片容器 ——
    m_cardsHost = new QWidget(m_infoPage);
    m_gridHolder = m_cardsHost;
    m_cardsLayout = new QVBoxLayout(m_cardsHost);
    m_cardsLayout->setContentsMargins(0, 0, 0, 0);
    m_cardsLayout->setSpacing(kPageGap);
    il->addWidget(m_cardsHost);

    // 地图入口：Apple 蓝轻链接，放进「拍摄时间与位置」卡片内。
    m_mapBtn = new QPushButton(tr("在地图中查看 ↗"), m_infoPage);
    m_mapBtn->setObjectName(QStringLiteral("mapLink"));
    m_mapBtn->setCursor(Qt::PointingHandCursor);
    m_mapBtn->setFlat(true);
    m_mapBtn->setFocusPolicy(Qt::NoFocus);
    QFont mapFont = UiStyle::font(11);
    mapFont.setUnderline(true);
    m_mapBtn->setFont(mapFont);
    m_mapBtn->setFixedHeight(kMapRowH);
    connect(m_mapBtn, &QPushButton::clicked, this, [this]() {
        if (!m_mapUrl.isEmpty()) {
            QDesktopServices::openUrl(QUrl(m_mapUrl));
        }
    });
    m_mapBtn->hide();

    rebuildGrid();
}

void MetadataPanel::buildPerfPage()
{
    m_perfPage = new QWidget(m_pageHost);
    auto *root = new QVBoxLayout(m_perfPage);
    root->setContentsMargins(kPagePadX, kPagePadTop, kPagePadX, kPagePadBottom);
    root->setSpacing(kPageGap);

    auto styleLabel = [](QLabel *label, int px, bool strong, const char *role, int height = 0) {
        QFont f = UiStyle::font(px);
        if (strong) {
            f.setWeight(QFont::DemiBold);
        }
        label->setFont(f);
        label->setObjectName(QString::fromLatin1(role));
        if (height > 0) {
            label->setFixedHeight(height);
        }
    };
    auto makeLabel = [this, &styleLabel](const QString &text, int px, bool strong,
                                         const char *role, int height = 0) {
        auto *label = new QLabel(text, m_perfPage);
        styleLabel(label, px, strong, role, height);
        return label;
    };
    auto makeKeyValueRow = [this, &makeLabel](QWidget *parent, const QString &key,
                                             int rowH, const char *valueRole) {
        auto *row = new QWidget(parent);
        row->setFixedHeight(rowH);
        auto *l = new QHBoxLayout(row);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(8);
        auto *k = new QLabel(key, row);
        k->setObjectName(QStringLiteral("perfKey"));
        k->setFont(UiStyle::font(11));
        k->setFixedWidth(76);
        l->addWidget(k);
        l->addStretch(1);
        auto *v = new QLabel(QStringLiteral("—"), row);
        v->setObjectName(QString::fromLatin1(valueRole));
        v->setFont(UiStyle::font(11));
        v->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        v->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        l->addWidget(v);
        return qMakePair(row, v);
    };

    // —— 卡片 1：性能检测开关 + 清理缓存 / 重新测速 ——
    auto *card1 = new HudCard(m_perfPage);
    card1->setFixedHeight(81);
    auto *c1 = new QVBoxLayout(card1);
    c1->setContentsMargins(10, kCardPadY, 10, kCardPadY);
    c1->setSpacing(0);
    auto *switchHead = new QWidget(card1);
    switchHead->setFixedHeight(30);
    auto *shl = new QHBoxLayout(switchHead);
    shl->setContentsMargins(0, 0, 0, 0);
    shl->setSpacing(8);
    auto *titles = new QWidget(switchHead);
    auto *tl = new QVBoxLayout(titles);
    tl->setContentsMargins(0, 0, 0, 0);
    tl->setSpacing(0);
    auto *perfTitle = new QLabel(tr("性能检测"), titles);
    perfTitle->setObjectName(QStringLiteral("perfVal"));
    perfTitle->setFont(panelFont(12, QFont::DemiBold));
    perfTitle->setFixedHeight(16);
    auto *perfDesc = new QLabel(tr("实时统计解码与上屏链路耗时"), titles);
    perfDesc->setObjectName(QStringLiteral("perfKey"));
    perfDesc->setFont(UiStyle::font(10));
    perfDesc->setFixedHeight(14);
    tl->addWidget(perfTitle);
    tl->addWidget(perfDesc);
    shl->addWidget(titles, 1);
    m_perfSwitch = new HudSwitch(switchHead);
    m_perfSwitch->setFixedSize(48, 30);
    m_perfSwitch->setChecked(m_perfOn);
    m_perfSwitch->setAccessibleName(tr("性能检测"));
    m_perfSwitch->installEventFilter(this);
    connect(m_perfSwitch, &QCheckBox::toggled, this, [this](bool on) {
        m_perfOn = on;
        renderPerformance();
        emit perfSamplingChanged(on);
    });
    shl->addWidget(m_perfSwitch, 0, Qt::AlignVCenter);
    c1->addWidget(switchHead);
    c1->addSpacing(8);

    auto *btnRow = new QWidget(card1);
    btnRow->setFixedHeight(27);
    auto *bl = new QHBoxLayout(btnRow);
    bl->setContentsMargins(0, 0, 0, 0);
    bl->setSpacing(7);
    m_perfClearBtn = new QPushButton(tr("清理缓存"), btnRow);
    m_perfClearBtn->setObjectName(QStringLiteral("hudActionBtn"));
    m_perfClearBtn->setFixedHeight(27);
    m_perfClearBtn->setCursor(Qt::PointingHandCursor);
    m_perfClearBtn->setToolTip(tr("清空主帧缓存（当前画面保留，可重新解码恢复）"));
    m_perfClearBtn->installEventFilter(this);
    m_perfRetestBtn = new QPushButton(tr("重新测速"), btnRow);
    m_perfRetestBtn->setObjectName(QStringLiteral("hudActionBtn"));
    m_perfRetestBtn->setFixedHeight(27);
    m_perfRetestBtn->setCursor(Qt::PointingHandCursor);
    m_perfRetestBtn->setToolTip(tr("绕过缓存重新解码本图并刷新耗时明细"));
    m_perfRetestBtn->installEventFilter(this);
    bl->addWidget(m_perfClearBtn, 1);
    bl->addWidget(m_perfRetestBtn, 1);
    connect(m_perfClearBtn, &QPushButton::clicked, this, &MetadataPanel::clearCacheRequested);
    connect(m_perfRetestBtn, &QPushButton::clicked, this, &MetadataPanel::retestRequested);
    c1->addWidget(btnRow);
    root->addWidget(card1);

    // —— 卡片 2：链路耗时分布（四色耗时条 + 2×2 图例）——
    auto *card2 = new HudCard(m_perfPage);
    card2->setFixedHeight(92);
    auto *c2 = new QVBoxLayout(card2);
    c2->setContentsMargins(10, kCardPadY, 10, kCardPadY);
    c2->setSpacing(0);
    auto *barHead = new QWidget(card2);
    barHead->setFixedHeight(kSectionH);
    auto *bhl = new QHBoxLayout(barHead);
    bhl->setContentsMargins(0, 0, 0, 0);
    bhl->setSpacing(6);
    auto *barTitle = new QLabel(tr("链路耗时分布"), barHead);
    barTitle->setObjectName(QStringLiteral("infoSection"));
    barTitle->setFont(panelFont(11, QFont::DemiBold));
    bhl->addWidget(barTitle);
    bhl->addStretch(1);
    m_perfTotalVal = new QLabel(QStringLiteral("—"), barHead);
    m_perfTotalVal->setObjectName(QStringLiteral("perfVal"));
    m_perfTotalVal->setFont(panelFont(12, QFont::DemiBold));
    bhl->addWidget(m_perfTotalVal);
    c2->addWidget(barHead);
    c2->addSpacing(6);
    m_perfBar = new PerfBar(card2);
    c2->addWidget(m_perfBar);
    c2->addSpacing(8);

    auto *legend = new QWidget(card2);
    legend->setFixedHeight(36);
    auto *grid = new QGridLayout(legend);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(2);
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    const char *legendKeys[4] = { "信息探测", "图像解码", "色彩转换", "渲染上屏" };
    const int legendIdx[4] = { 0, 2, 3, 4 };
    for (int i = 0; i < 4; ++i) {
        auto *cell = new QWidget(legend);
        auto *cl = new QHBoxLayout(cell);
        cl->setContentsMargins(0, 0, 0, 0);
        cl->setSpacing(5);
        auto *dot = new QLabel(cell);
        dot->setFixedSize(7, 7);
        m_perfDots.append(dot);
        cl->addWidget(dot, 0, Qt::AlignVCenter);
        auto *lab = new QLabel(QCoreApplication::translate("MetadataPanel", legendKeys[i]), cell);
        lab->setObjectName(QStringLiteral("perfLegend"));
        lab->setFont(UiStyle::font(10));
        cl->addWidget(lab);
        cl->addStretch(1);
        auto *val = new QLabel(QStringLiteral("—"), cell);
        val->setObjectName(QStringLiteral("perfVal"));
        val->setFont(UiStyle::font(10));
        val->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_perfLinkVal[legendIdx[i]] = val;
        cl->addWidget(val);
        grid->addWidget(cell, i / 2, i % 2);
    }
    c2->addWidget(legend);
    root->addWidget(card2);

    // —— 卡片 3：概览（缓存状态 / 加载路径 / 首帧预览）——
    auto *card3 = new HudCard(m_perfPage);
    card3->setFixedHeight(16 + kSectionH + 3 * 20);
    auto *c3 = new QVBoxLayout(card3);
    c3->setContentsMargins(10, kCardPadY, 10, kCardPadY);
    c3->setSpacing(0);
    auto *ovTitle = makeLabel(tr("概览"), 11, true, "perfSection", kSectionH);
    c3->addWidget(ovTitle);
    {
        auto row = makeKeyValueRow(card3, tr("缓存状态"), 20, "perfVal");
        m_perfCacheVal = row.second;
        c3->addWidget(row.first);
    }
    {
        auto row = makeKeyValueRow(card3, tr("加载路径"), 20, "perfVal");
        m_perfRouteVal = row.second;
        c3->addWidget(row.first);
    }
    {
        auto row = makeKeyValueRow(card3, tr("首帧预览"), 20, "perfVal");
        m_perfLinkVal[1] = row.second;
        c3->addWidget(row.first);
    }
    root->addWidget(card3);

    // —— 卡片 4：资源占用（主缓存池 / 图像内存 + 进程资源）——
    auto *card4 = new HudCard(m_perfPage);
    card4->setFixedHeight(16 + kSectionH + 6 + 5 + 6 + 5 * 20);
    auto *c4 = new QVBoxLayout(card4);
    c4->setContentsMargins(10, kCardPadY, 10, kCardPadY);
    c4->setSpacing(0);
    auto *resHead = new QWidget(card4);
    resHead->setFixedHeight(kSectionH);
    auto *rhl = new QHBoxLayout(resHead);
    rhl->setContentsMargins(0, 0, 0, 0);
    rhl->setSpacing(6);
    auto *resTitle = new QLabel(tr("资源占用"), resHead);
    resTitle->setObjectName(QStringLiteral("perfSection"));
    resTitle->setFont(panelFont(11, QFont::DemiBold));
    rhl->addWidget(resTitle);
    rhl->addStretch(1);
    m_perfMemTotal = new QLabel(QStringLiteral("—"), resHead);
    m_perfMemTotal->setObjectName(QStringLiteral("perfMemTotal"));
    m_perfMemTotal->setFont(UiStyle::font(10));
    rhl->addWidget(m_perfMemTotal);
    c4->addWidget(resHead);
    c4->addSpacing(6);
    m_memBar = new MemBar(card4);
    c4->addWidget(m_memBar);
    c4->addSpacing(6);
    {
        auto row = makeKeyValueRow(card4, tr("主缓存池"), 20, "perfVal");
        m_perfCachePoolVal = row.second;
        c4->addWidget(row.first);
    }
    {
        auto row = makeKeyValueRow(card4, tr("图像内存"), 20, "perfVal");
        m_perfResVal[0] = row.second;
        c4->addWidget(row.first);
    }
    {
        auto row = makeKeyValueRow(card4, tr("加载峰值"), 20, "perfVal");
        m_perfResVal[1] = row.second;
        c4->addWidget(row.first);
    }
    {
        auto row = makeKeyValueRow(card4, tr("进程占用"), 20, "perfVal");
        m_perfResVal[2] = row.second;
        c4->addWidget(row.first);
    }
    {
        auto row = makeKeyValueRow(card4, tr("CPU 占用"), 20, "perfVal");
        m_perfResVal[3] = row.second;
        c4->addWidget(row.first);
    }
    root->addWidget(card4);

    auto *statusWrap = new QWidget(m_perfPage);
    auto *sl = new QVBoxLayout(statusWrap);
    sl->setContentsMargins(2, 0, 2, 0);
    sl->setSpacing(0);
    m_perfStatus = new QLabel(statusWrap);
    m_perfStatus->setWordWrap(true);
    m_perfStatus->setFont(UiStyle::font(10));
    m_perfStatus->setObjectName(QStringLiteral("perfStatus"));
    m_perfStatus->setMinimumHeight(28);
    sl->addWidget(m_perfStatus);
    root->addWidget(statusWrap);

    // 注意：m_perfPage 已在 buildUi 里加入 m_pageHost 布局，这里只更新状态。
    applyPerfTheme();
    renderPerformance();
}

void MetadataPanel::applyPerfTheme()
{
    if (!m_perfPage) {
        return;
    }
    const QColor dots[4] = { HudStyle::blue(), HudStyle::green(),
                             HudStyle::amber(), HudStyle::purple() };
    for (int i = 0; i < m_perfDots.size() && i < 4; ++i) {
        m_perfDots[i]->setStyleSheet(QStringLiteral("background: %1; border-radius: 3px;")
                                         .arg(dots[i].name()));
    }
    if (m_perfBar) {
        m_perfBar->update();
    }
    if (m_memBar) {
        m_memBar->update();
    }
    if (m_perfSwitch) {
        m_perfSwitch->update();
    }
    if (m_segments) {
        m_segments->update();
    }
    if (m_histogram) {
        m_histogram->update();
    }
}

QString MetadataPanel::panelQss() const
{
    return QStringLiteral(R"(
QWidget#infoPanel { background: transparent; }
QLabel#infoSection { color: %1; }
QLabel#infoSectionSub { color: %2; }
QLabel#perfKey, QLabel#perfLegend { color: %1; }
QLabel#perfVal, QLabel#perfSection { color: %3; }
QLabel#perfStatus, QLabel#perfMemTotal { color: %1; }
QPushButton#hudToolBtn { min-height: 0; max-height: 28px; min-width: 28px;
    max-width: 28px; padding: 0; background: transparent; border: 0; }
QPushButton#histToggle { background: transparent; border: 0; padding: 0;
    text-align: left; color: %3; font-size: 11px; font-weight: 600; }
QPushButton#histToggle:hover { color: %4; }
QPushButton#mapLink { background: transparent; border: 0; padding: 0;
    text-align: left; color: %4; font-size: 11px; }
QPushButton#mapLink:hover { color: %5; }
QPushButton#mapLink[kbdFocus="true"] { border: 1px solid %6; border-radius: 4px; }
QPushButton#hudActionBtn { background: %7; color: %3; border: 1px solid %8;
    border-radius: 7px; padding: 0 8px; min-height: 0; max-height: 27px;
    min-width: 0; font-size: 11px; font-weight: 500; }
QPushButton#hudActionBtn:hover { background: %9; }
QPushButton#hudActionBtn:pressed { background: %10; }
QPushButton#hudActionBtn:disabled { color: %2; }
QPushButton#hudActionBtn[kbdFocus="true"] { border-color: %6; }
)")
        .arg(cssColor(HudStyle::secondary()), cssColor(HudStyle::tertiary()),
             cssColor(HudStyle::text()), cssColor(HudStyle::accentHi()),
             cssColor(HudStyle::accent()), cssColor(HudStyle::accentRing()),
             cssColor(HudStyle::cardBg()), cssColor(HudStyle::cardBorder()),
             cssColor(HudStyle::hover()), cssColor(HudStyle::press()));
}

void MetadataPanel::updateCopyButton(bool copied)
{
    if (!m_copyBtn)
        return;
    auto *btn = static_cast<HudToolButton *>(m_copyBtn);
    const bool perf = m_page == 1;
    const QString action = perf ? tr("复制性能数据") : tr("复制全部图片参数");
    btn->setAccessibleName(action);
    btn->setGlyph(copied ? HudToolButton::Check : HudToolButton::Copy);
    btn->setToolTip(copied ? (perf ? tr("已复制性能数据") : tr("已复制全部参数")) : action);
    if (m_copyFlashTimer) {
        if (copied)
            m_copyFlashTimer->start();
        else
            m_copyFlashTimer->stop();
    }
}

void MetadataPanel::syncPageVisibility()
{
    const bool perf = (m_page == 1);
    if (m_infoPage) {
        m_infoPage->setVisible(!perf);
    }
    if (m_perfPage) {
        m_perfPage->setVisible(perf);
    }
}

void MetadataPanel::setPage(int index)
{
    index = qBound(0, index, 1);
    if (m_page == index) {
        return;
    }
    m_page = index;
    updateCopyButton();
    if (m_scroller)
        m_scroller->verticalScrollBar()->setValue(0);
    if (m_segments) {
        m_segments->setCurrent(index);
    }
    syncPageVisibility();
    updateHeights();
    emit heightChanged();
}

QRect MetadataPanel::segmentGeometry(int index) const
{
    if (!m_segments) {
        return QRect();
    }
    const QRect local = m_segments->segmentRect(index);
    return QRect(m_segments->mapTo(this, local.topLeft()), local.size());
}

void MetadataPanel::clickSegment(int index)
{
    if (!m_segments) {
        return;
    }
    const QPoint pos = m_segments->segmentRect(index).center();
    const QPoint global = m_segments->mapToGlobal(pos);
    QMouseEvent press(QEvent::MouseButtonPress, pos, global, Qt::LeftButton, Qt::LeftButton,
                      Qt::NoModifier);
    QApplication::sendEvent(m_segments, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, pos, global, Qt::LeftButton, Qt::NoButton,
                        Qt::NoModifier);
    QApplication::sendEvent(m_segments, &release);
}

QString MetadataPanel::routeText(ImagePerf::Route route) const
{
    QString base;
    switch (route) {
    case ImagePerf::Route::CacheHit: base = tr("主缓存命中"); break;
    case ImagePerf::Route::Normal: base = tr("常规解码"); break;
    case ImagePerf::Route::Raw: base = tr("RAW 解码"); break;
    case ImagePerf::Route::Heif: base = tr("HEIF 解码"); break;
    case ImagePerf::Route::Psd: base = tr("PSD 合成预览"); break;
    case ImagePerf::Route::Svg: base = tr("SVG 栅格化"); break;
    case ImagePerf::Route::Archive: base = tr("压缩包解码"); break;
    case ImagePerf::Route::Extra: base = tr("扩展格式解码"); break;
    case ImagePerf::Route::BootReuse: base = tr("启动预解码复用"); break;
    case ImagePerf::Route::Overview: base = tr("大图总览降采样"); break;
    case ImagePerf::Route::Pyramid: base = tr("TIFF 快帧"); break;
    case ImagePerf::Route::None: return QStringLiteral("—");
    }
    if (m_perf.previewMs >= 0.0 && route != ImagePerf::Route::CacheHit) {
        return tr("快帧预览 → %1").arg(base);
    }
    return base;
}

void MetadataPanel::setPerformance(const ImagePerf::Snapshot &snapshot)
{
    m_perf = snapshot;
    renderPerformance();
}

void MetadataPanel::renderPerformance()
{
    if (!m_perfPage) {
        return;
    }
    const bool on = m_perfOn;
    const bool sampled = m_perf.sampled;

    m_perfTotalVal->setText(sampled ? formatPerfMs(m_perf.totalMs) : QStringLiteral("—"));
    const int valW = qMax(24, m_contentWidth - kPagePadX * 2 - 20 - 76 - 8);
    const QString routeTextValue = sampled ? routeText(m_perf.route) : QStringLiteral("—");
    m_perfRouteVal->setText(m_perfRouteVal->fontMetrics().elidedText(
        routeTextValue, Qt::ElideRight, valW));
    m_perfRouteVal->setToolTip(routeTextValue);

    QString cacheText;
    if (m_perf.cacheCleared) {
        cacheText = tr("已清理（主缓存 %1）")
                        .arg(formatPerfBytes(qMax<qint64>(0, m_perf.cacheUsedBytes)));
    } else if (!sampled) {
        cacheText = QStringLiteral("—");
    } else if (m_perf.cacheHit) {
        cacheText = tr("命中（主缓存）");
    } else if (m_perf.cacheMarked) {
        cacheText = tr("未命中（本次解码）");
    } else {
        cacheText = tr("未采样");
    }
    m_perfCacheVal->setText(m_perfCacheVal->fontMetrics().elidedText(
        cacheText, Qt::ElideRight, valW));
    m_perfCacheVal->setToolTip(cacheText);

    const double link[5] = { sampled ? m_perf.infoMs : -1.0, sampled ? m_perf.previewMs : -1.0,
                             sampled ? m_perf.decodeMs : -1.0, sampled ? m_perf.colorMs : -1.0,
                             sampled ? m_perf.renderMs : -1.0 };
    for (int i = 0; i < 5; ++i) {
        if (m_perfLinkVal[i]) {
            m_perfLinkVal[i]->setText(formatPerfMs(link[i]));
            m_perfLinkVal[i]->setToolTip(formatPerfMs(link[i]));
        }
    }

    // 资源占用：真实进程/图像读数，采样关闭时仍显示。
    const qint64 pixelBytes = m_perf.pixelBytes;
    const qint64 cacheUsed = m_perf.cacheUsedBytes >= 0 ? m_perf.cacheUsedBytes : 0;
    const qint64 cacheLimit = m_perf.cacheLimitBytes;
    m_perfCachePoolVal->setText(formatPerfBytes(m_perf.cacheUsedBytes));
    m_perfResVal[0]->setText(formatPerfBytes(pixelBytes));
    m_perfResVal[1]->setText(formatPerfBytes(m_perf.peakRssBytes));
    m_perfResVal[2]->setText(formatPerfBytes(m_perf.rssBytes));
    if (m_perf.cpuPercent < 0.0) {
        m_perfResVal[3]->setText(QStringLiteral("—"));
    } else if (m_perf.coresUsed <= 1.05) {
        m_perfResVal[3]->setText(tr("%1% (单核)").arg(QString::number(m_perf.cpuPercent, 'f', 1)));
    } else {
        m_perfResVal[3]->setText(tr("%1% (%2 核)")
                                     .arg(QString::number(m_perf.cpuPercent, 'f', 1),
                                          QString::number(m_perf.coresUsed, 'f', 1)));
    }
    if (m_perfMemTotal) {
        m_perfMemTotal->setText(cacheLimit > 0
            ? tr("%1 / %2").arg(formatPerfBytes(cacheUsed), formatPerfBytes(cacheLimit))
            : formatPerfBytes(cacheUsed));
    }
    if (m_memBar) {
        m_memBar->setRatio(cacheLimit > 0 ? qreal(cacheUsed) / qreal(cacheLimit) : 0.0);
    }

    if (sampled) {
        m_perfBar->setValues(qMax(0.0, link[0]), qMax(0.0, link[2]),
                             qMax(0.0, link[3]), qMax(0.0, link[4]));
    } else {
        m_perfBar->clearValues();
    }

    if (!on && sampled) {
        m_perfStatus->setText(tr("性能检测已关闭（当前为单次测速数据）"));
    } else if (!on) {
        m_perfStatus->setText(tr("性能检测已关闭：耗时未采样"));
    } else if (!m_perf.sampled) {
        m_perfStatus->setText(tr("尚未采集：打开图片或点「重新测速」"));
    } else {
        m_perfStatus->setText(tr("主缓存 %1 / %2")
                                  .arg(formatPerfBytes(cacheUsed),
                                       formatPerfBytes(qMax<qint64>(0, cacheLimit))));
    }

    // 加载路径折行会改内容高度：只在本页可见时重排，并让宿主重定位浮层。
    if (m_page == 1 && isVisible()) {
        const int before = height();
        updateHeights();
        if (height() != before) {
            emit heightChanged();
        }
    }
}

QString MetadataPanel::performanceText() const
{
    // 复用性能页格式化后的同一份读数。概览里可能省略的两项取完整值。
    QStringList lines;
    const auto add = [&lines](const QString &key, const QString &value) {
        lines << key + QStringLiteral(": ") + value;
    };
    lines << tr("性能检测") << m_perfStatus->text() << QString();
    add(tr("链路耗时分布"), m_perfTotalVal->text());
    add(tr("信息探测"), m_perfLinkVal[0]->text());
    add(tr("图像解码"), m_perfLinkVal[2]->text());
    add(tr("色彩转换"), m_perfLinkVal[3]->text());
    add(tr("渲染上屏"), m_perfLinkVal[4]->text());
    lines << QString() << tr("概览");
    add(tr("缓存状态"), m_perfCacheVal->toolTip());
    add(tr("加载路径"), m_perfRouteVal->toolTip());
    add(tr("首帧预览"), m_perfLinkVal[1]->text());
    lines << QString();
    add(tr("资源占用"), m_perfMemTotal->text());
    add(tr("主缓存池"), m_perfCachePoolVal->text());
    add(tr("图像内存"), m_perfResVal[0]->text());
    add(tr("加载峰值"), m_perfResVal[1]->text());
    add(tr("进程占用"), m_perfResVal[2]->text());
    add(tr("CPU 占用"), m_perfResVal[3]->text());
    return lines.join(QLatin1Char('\n'));
}

QString MetadataPanel::perfProbeText() const
{
    auto ms = [](double v) { return v < 0.0 ? QStringLiteral("-1") : QString::number(v, 'f', 1); };
    auto sampledMs = [this, &ms](double v) {
        return m_perf.sampled ? ms(v) : QStringLiteral("-1");
    };
    QStringList parts;
    parts << QStringLiteral("page=%1").arg(m_page)
          << QStringLiteral("sampling=%1").arg(m_perfOn ? 1 : 0)
          << QStringLiteral("sampled=%1").arg(m_perf.sampled ? 1 : 0)
          << QStringLiteral("total=%1").arg(sampledMs(m_perf.totalMs))
          << QStringLiteral("info=%1").arg(sampledMs(m_perf.infoMs))
          << QStringLiteral("preview=%1").arg(sampledMs(m_perf.previewMs))
          << QStringLiteral("decode=%1").arg(sampledMs(m_perf.decodeMs))
          << QStringLiteral("color=%1").arg(sampledMs(m_perf.colorMs))
          << QStringLiteral("render=%1").arg(sampledMs(m_perf.renderMs))
          << QStringLiteral("route=%1").arg(m_perfRouteVal
                                                ? m_perfRouteVal->toolTip()
                                                : QStringLiteral("-"))
          << QStringLiteral("cache=%1").arg(m_perfCacheVal
                                                ? m_perfCacheVal->toolTip()
                                                : QStringLiteral("-"))
          << QStringLiteral("pixelBytes=%1").arg(m_perf.pixelBytes)
          << QStringLiteral("rssBytes=%1").arg(m_perf.rssBytes)
          << QStringLiteral("peakRssBytes=%1").arg(m_perf.peakRssBytes)
          << QStringLiteral("cpuPercent=%1").arg(ms(m_perf.cpuPercent))
          << QStringLiteral("cacheUsed=%1").arg(m_perf.cacheUsedBytes)
          << QStringLiteral("cacheLimit=%1").arg(m_perf.cacheLimitBytes)
          << QStringLiteral("status=%1").arg(m_perfStatus ? m_perfStatus->text()
                                                          : QStringLiteral("-"));
    for (int i = 0; i < 2; ++i) {
        const QRect geo = segmentGeometry(i);
        parts << QStringLiteral("seg%1=%2,%3,%4,%5")
                     .arg(i).arg(geo.x()).arg(geo.y()).arg(geo.width()).arg(geo.height());
    }
    return parts.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

void MetadataPanel::rebuildGrid()
{
    if (m_cardsLayout) {
        while (m_cardsLayout->count() > 0) {
            QLayoutItem *it = m_cardsLayout->takeAt(0);
            if (it->widget()) {
                it->widget()->hide();
                it->widget()->deleteLater();
            }
            delete it;
        }
    }
    if (m_mapBtn) {
        m_mapBtn->hide();
        m_mapBtn->setParent(m_body);
    }
    m_cardHeights.clear();
    m_gridHolder = m_cardsHost;
    if (m_cardsHost) {
        m_cardsHost->setFixedHeight(0);
        m_cardsHost->setVisible(false);
    }
}

void MetadataPanel::clear()
{
    m_copyLines.clear();
    m_mapUrl.clear();
    if (m_mapBtn) {
        m_mapBtn->hide();
        m_mapBtn->setParent(m_body);
    }
    if (m_histogram) {
        m_histogram->clearBins();
    }
    rebuildGrid();
}

int MetadataPanel::addCard(const QString &title, const QList<Row> &rows,
                           const QString &hint, bool withMap)
{
    QList<Row> live;
    for (const Row &r : rows) {
        const QString v = r.value.trimmed();
        if (v.isEmpty() || v == QLatin1String("-") || v == tr("未知")
            || v.compare(QLatin1String("unknown"), Qt::CaseInsensitive) == 0) {
            continue;
        }
        live.append(r);
    }
    if (live.isEmpty()) {
        return 0;
    }
    if (!m_copyLines.isEmpty() && !m_copyLines.last().isEmpty()) {
        m_copyLines.append(QString());
    }

    auto *card = new HudCard(m_cardsHost);
    auto *cl = new QVBoxLayout(card);
    cl->setContentsMargins(kCardPadX, kCardPadY, kCardPadX, kCardPadY);
    cl->setSpacing(0);

    auto *head = new QWidget(card);
    head->setFixedHeight(kSectionH);
    auto *hl = new QHBoxLayout(head);
    hl->setContentsMargins(0, 0, 0, 0);
    hl->setSpacing(6);
    auto *titleLabel = new QLabel(title, head);
    titleLabel->setObjectName(QStringLiteral("infoSection"));
    titleLabel->setFont(panelFont(11, QFont::DemiBold));
    hl->addWidget(titleLabel);
    hl->addStretch(1);
    if (!hint.isEmpty()) {
        auto *hintLabel = new QLabel(hint, head);
        hintLabel->setObjectName(QStringLiteral("infoSectionSub"));
        hintLabel->setFont(UiStyle::font(10));
        hl->addWidget(hintLabel);
    }
    cl->addWidget(head);

    const int rowPx = m_smallFont ? 10 : 12;
    for (const Row &r : live) {
        auto *row = new CopyRow(r.key, r.value, rowPx, card);
        row->onCopied = [this](const QString &v) { emit valueCopied(v); };
        cl->addWidget(row);
        m_copyLines.append(r.key + QStringLiteral(": ") + r.value);
    }

    bool hasMap = false;
    if (withMap && !m_mapUrl.isEmpty() && m_mapBtn) {
        m_mapBtn->setParent(card);
        cl->addWidget(m_mapBtn);
        m_mapBtn->show();
        hasMap = true;
    }
    const int cardH = kCardPadY * 2 + kSectionH + live.size() * kRowH
                      + (hasMap ? kMapRowH : 0);
    card->setFixedHeight(cardH);
    m_cardsLayout->addWidget(card);
    m_cardHeights.append(cardH);
    return cardH;
}

void MetadataPanel::showImage(const QString &path, const QImage &image,
                              qint64 knownBytes, const QDateTime &knownModified,
                              const QSize &declaredSize)
{
    m_lastPath = path;
    m_lastImage = image;
    m_lastDeclaredSize = declaredSize;
    m_lastKnownBytes = knownBytes;
    m_lastKnownModified = knownModified;
    m_contentPending = true;
    // #53：每次换图都是新的内容代次——同路径被外部替换后再次显示必须重取，
    // 旧代次的在飞结果回来也一律丢弃。
    m_metaGen->fetch_add(1, std::memory_order_acq_rel);
    if (isVisible() && !m_closing)
        ensureContent();
}

QString MetadataPanel::copyText()
{
    ensureContent();
    return m_copyLines.join(QLatin1Char('\n'));
}

void MetadataPanel::ensureContent()
{
    if (!m_body)
        buildUi();
    else if (!m_contentPending)
        return;
    m_contentPending = false;
    clear();

    const QString &path = m_lastPath;
    if (path.isEmpty()) {
        finishLayout();
        return;
    }
    const QImage &image = m_lastImage;
    const QSize declaredSize = m_lastDeclaredSize;
    const qint64 knownBytes = m_lastKnownBytes;
    const QDateTime &knownModified = m_lastKnownModified;
    const QFileInfo info(path);

    // #53：网络路径的大小/时间/DPI/EXIF 一律不在 GUI 线程取；本地路径同步读。
    FileMeta meta;
    if (PathNormalize::isUncPath(path)) {
        if (m_metaPath == path && m_meta.valid
            && m_metaGenAtFetch == m_metaGen->load(std::memory_order_acquire)) {
            meta = m_meta;
        } else {
            requestFileMeta(path);
        }
    } else {
        meta = FileMetaProbe::read(path);
    }

    // —— 卡片 1：文件 ——
    QList<Row> fileRows;
    fileRows.append({ tr("文件名"), info.fileName(), true });
    const qint64 bytes = knownBytes >= 0 ? knownBytes : meta.bytes;
    if (bytes < 0) {
        fileRows.append({ tr("图片大小"), QStringLiteral("—") });
    } else if (bytes >= 1024 * 1024) {
        fileRows.append({ tr("图片大小"), tr("%1 MB").arg(QString::number(bytes / 1048576.0, 'f', 1)) });
    } else if (bytes >= 1024) {
        fileRows.append({ tr("图片大小"), tr("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 0)) });
    } else {
        fileRows.append({ tr("图片大小"), tr("%1 B").arg(bytes) });
    }
    const QDateTime modified = knownModified.isValid() ? knownModified : meta.modified;
    fileRows.append({ tr("修改日期"),
                      modified.isValid() ? modified.toString(QStringLiteral("yyyy/MM/dd HH:mm:ss"))
                                         : QStringLiteral("—") });

    const QColorSpace space = image.colorSpace();
    QString colorSpaceText;
    if (space.isValid()) {
        colorSpaceText = space.description();
        if (int cut = colorSpaceText.indexOf(QLatin1Char(' ')); cut > 0) {
            colorSpaceText.truncate(cut);
        }
        if (colorSpaceText.isEmpty()) {
            colorSpaceText = tr("未知");
        }
    } else {
        colorSpaceText = QStringLiteral("sRGB");
    }
    const QSize imageSize = declaredSize.isValid() ? declaredSize : image.size();
    QString imageInfo = image.isNull()
        ? tr("未知")
        : tr("%1 × %2 (%3, %4)").arg(imageSize.width()).arg(imageSize.height())
              .arg(info.suffix().toUpper(), colorSpaceText);
    fileRows.append({ tr("图片信息"), imageInfo });

    int depth = image.depth();
    if (depth == 32 && !image.hasAlphaChannel()) {
        depth = 24;
    }
    fileRows.append({ tr("位深"), tr("%1 bit").arg(depth) });

    if (!image.isNull() && meta.valid) {
        const ExifParser::Dpi dpi = meta.dpi;
        const bool assumed = dpi.x <= 0.0 || dpi.y <= 0.0;
        const double dpiX = assumed ? 96.0 : dpi.x;
        const double dpiY = assumed ? 96.0 : (dpi.y > 0.0 ? dpi.y : dpiX);
        QString printSize = tr("%1 × %2 cm").arg(
            QString::number(image.width() * 2.54 / dpiX, 'f', 1),
            QString::number(image.height() * 2.54 / dpiY, 'f', 1));
        if (assumed) {
            printSize += QStringLiteral(" @96");
        }
        fileRows.append({ tr("打印尺寸"), printSize });
    }
    // 地图 URL 先就位，后续位置卡片直接挂地图入口。
    const ExifParser::Result exif = meta.exif;
    if (exif.hasGps) {
        m_mapUrl = QStringLiteral("https://maps.google.com/maps?q=%1,%2&z=15")
                       .arg(QString::number(exif.lat, 'f', 6), QString::number(exif.lng, 'f', 6));
    }
    addCard(tr("文件"), fileRows, tr("点击任意行复制"));

    // —— 卡片 2：相机与参数 ——
    QMap<QString, QString> rest = exif.tags;
    QList<Row> cameraRows;
    const QStringList cameraKeys = {
        QStringLiteral("相机制造商"), QStringLiteral("相机型号"), QStringLiteral("镜头"),
        QStringLiteral("软件"), QStringLiteral("作者"), QStringLiteral("版权") };
    for (const QString &key : cameraKeys) {
        if (rest.contains(key)) {
            cameraRows.append({ exifDisplayLabel(key), rest.take(key) });
        }
    }
    const QStringList paramKeys = {
        QStringLiteral("ISO"), QStringLiteral("曝光时间"), QStringLiteral("光圈"),
        QStringLiteral("焦距"), QStringLiteral("曝光补偿") };
    for (const QString &key : paramKeys) {
        if (rest.contains(key)) {
            cameraRows.append({ exifDisplayLabel(key), rest.take(key) });
        }
    }
    if (!cameraRows.isEmpty()) {
        addCard(tr("相机与参数"), cameraRows);
    }

    // —— 卡片 3：拍摄时间与位置（GPS 行下方挂「在地图中查看 ↗」）——
    QList<Row> timeRows;
    if (rest.contains(QStringLiteral("拍摄时间"))) {
        timeRows.append({ exifDisplayLabel(QStringLiteral("拍摄时间")),
                          rest.take(QStringLiteral("拍摄时间")) });
    }
    if (exif.hasGps) {
        timeRows.append({ tr("GPS 信息"),
                          formatDms(exif.lat, 'N', 'S') + QStringLiteral(", ")
                              + formatDms(exif.lng, 'E', 'W') });
        rest.remove(QStringLiteral("GPS 纬度"));
        rest.remove(QStringLiteral("GPS 经度"));
    }
    if (!timeRows.isEmpty()) {
        addCard(tr("拍摄时间与位置"), timeRows, QString(), exif.hasGps);
    }

    if (!rest.isEmpty()) {
        QList<Row> other;
        for (auto it = rest.constBegin(); it != rest.constEnd(); ++it) {
            other.append({ exifDisplayLabel(it.key()), it.value() });
        }
        addCard(tr("其他"), other);
    }

    renderHistogram(image);
    finishLayout();
}

// #53：面板要的四个文件字段一次读齐——本地同步路径与 UNC 后台路径共用同一口径。
void MetadataPanel::requestFileMeta(const QString &path)
{
    if (path.isEmpty()) {
        return;
    }
    if (m_metaFetchPath == path
        && m_metaFetchGen == m_metaGen->load(std::memory_order_acquire)) {
        return;
    }
    m_metaFetchPath = path;
    const quint64 token = m_metaGen->fetch_add(1, std::memory_order_acq_rel) + 1;
    m_metaFetchGen = token;
    auto *watcher = new QFutureWatcher<FileMeta>(this);
    connect(watcher, &QFutureWatcher<FileMeta>::finished, this,
            [this, watcher, token, path]() {
        const FileMeta meta = watcher->result();
        watcher->deleteLater();
        if (m_closing || token != m_metaGen->load(std::memory_order_acquire)) {
            return;
        }
        m_metaFetchPath.clear();
        applyFileMeta(path, token, meta);
    });
    watcher->setFuture(QtConcurrent::run(NetworkIo::pool(),
        [gen = m_metaGen, token, path]() -> FileMeta {
        if (gen->load(std::memory_order_acquire) != token) {
            return FileMeta{};
        }
        return FileMetaProbe::read(path);
    }));
}

void MetadataPanel::applyFileMeta(const QString &path, quint64 gen, const FileMeta &meta)
{
    if (path != m_lastPath || gen != m_metaGen->load(std::memory_order_acquire)) {
        return;
    }
    m_metaPath = path;
    m_meta = meta;
    m_metaGenAtFetch = gen;
    m_contentPending = true;
    if (isVisible() && !m_closing) {
        ensureContent();
    }
}

void MetadataPanel::invalidateFileMeta()
{
    m_metaGen->fetch_add(1, std::memory_order_acq_rel);
    m_meta = FileMeta{};
    m_metaPath.clear();
    m_contentPending = true;
    if (isVisible() && !m_closing) {
        ensureContent();
    }
}

void MetadataPanel::setSmallFont(bool small)
{
    if (m_smallFont == small) {
        return;
    }
    m_smallFont = small;
    m_contentPending = true;
    if (isVisible() && !m_closing)
        ensureContent();
}

void MetadataPanel::refreshThemeStyle()
{
    if (!m_body)
        return;
    setStyleSheet(panelQss());
    applyPerfTheme();
    if (m_backdrop) {
        m_backdrop->invalidate();
    }
    update();
}

void MetadataPanel::setBackdropSource(QWidget *canvasViewport)
{
    m_backdropSource = canvasViewport;
    if (m_backdrop) {
        m_backdrop->setSource(canvasViewport);
    }
}

void MetadataPanel::setAvailableSize(int w, int h)
{
    if (m_availW == w && m_availH == h) {
        return;
    }
    m_availW = w;
    m_availH = h;
    finishLayout();
}

void MetadataPanel::finishLayout()
{
    // 目标宽 292px（原型 .sv-hud）；极窄窗口只把面板压进可用区但不越界。
    int w = PanelWidth;
    if (m_availW > 0) {
        w = qMin(w, qMax(232, m_availW));
    }
    m_contentWidth = w;
    setFixedWidth(w);
    if (m_infoPage) {
        m_infoPage->setFixedWidth(w);
    }
    if (m_perfPage) {
        m_perfPage->setFixedWidth(w);
    }
    syncPageVisibility();
    updateHeights();
}

void MetadataPanel::updateHeights()
{
    if (!m_body) {
        return;
    }
    const int histH = m_histExpanded ? kHistCardExpanded : kHistCardFolded;
    if (m_histCard) {
        m_histCard->setFixedHeight(histH);
    }
    if (m_histBody) {
        m_histBody->setVisible(m_histExpanded);
    }
    int cardsH = 0;
    for (int h : m_cardHeights) {
        cardsH += h;
    }
    if (m_cardHeights.size() > 1) {
        cardsH += kPageGap * (m_cardHeights.size() - 1);
    }
    if (m_cardsHost) {
        m_cardsHost->setFixedHeight(cardsH);
        m_cardsHost->setVisible(!m_cardHeights.isEmpty());
    }
    int infoH = kPagePadTop + histH + (m_cardHeights.isEmpty() ? 0 : kPageGap + cardsH)
                + kPagePadBottom;
    if (m_infoPage) {
        m_infoPage->setFixedHeight(infoH);
    }
    int perfH = 0;
    if (m_perfPage) {
        m_perfPage->setFixedWidth(m_contentWidth);
        if (m_perfPage->layout()) {
            m_perfPage->layout()->activate();
        }
        perfH = m_perfPage->sizeHint().height();
        m_perfPage->setFixedHeight(perfH);
    }
    const int pageH = (m_page == 1) ? perfH : infoH;
    const int visibleH = m_availH > 0 ? qMin(pageH, qMax(48, m_availH - kHeaderH)) : pageH;
    const int bodyWidth = m_contentWidth - (visibleH < pageH ? m_scroller->verticalScrollBar()->sizeHint().width() : 0);
    m_infoPage->setFixedWidth(bodyWidth);
    m_perfPage->setFixedWidth(bodyWidth);
    m_pageHost->setFixedSize(bodyWidth, pageH);
    m_scroller->setFixedHeight(visibleH);
    m_fixedHeight = kHeaderH + visibleH;
    setFixedHeight(m_fixedHeight);
    if (layout()) {
        layout()->invalidate();
    }
    updateGeometry();
}

void MetadataPanel::dumpHeights(const QString &path, const QString &tag) const
{
    QFile f(path);
    if (!f.open(QIODevice::Append | QIODevice::Text)) {
        return;
    }
    QTextStream ts(&f);
    ts << (tag.isEmpty() ? QStringLiteral("DUMP") : tag) << " hint=" << sizeHint().height()
       << " actual=" << height() << " width=" << width()
       << " bodyHint=" << (m_body ? m_body->sizeHint().height() : -1)
       << " bodyActual=" << (m_body ? m_body->height() : -1)
       << " gridHolderHint=" << (m_cardsHost ? m_cardsHost->sizeHint().height() : -1)
       << " gridHolderActual=" << (m_cardsHost ? m_cardsHost->height() : -1)
       << " zombie=" << (m_body ? m_body->findChildren<QWidget *>().count() : -1)
       << " rowMins=-"
       << " labels=" << m_copyLines.size()
       << " rows=" << m_cardHeights.size()
       << " rootHint=" << (layout() ? layout()->sizeHint().height() : -1)
       << " histVis=" << (m_histBody ? m_histBody->isVisibleTo(this) : -1)
       << " histH=" << (m_histBody ? m_histBody->height() : -1)
       << " mapBtn=" << (m_mapBtn && m_mapBtn->isVisibleTo(this) ? 1 : 0)
       << " mapUrl=" << (m_mapUrl.isEmpty() ? QStringLiteral("-") : m_mapUrl)
       << " copyLines=" << m_copyLines.size()
       << " closing=" << (m_closing ? 1 : 0)
       << "\n";
}

void MetadataPanel::renderHistogram(const QImage &image)
{
    if (!m_histogram) {
        return;
    }
    if (image.isNull() || image.width() * image.height() > 24 * 1000 * 1000) {
        m_histogram->clearBins();
        return;
    }
    const QImage rgb = image.convertToFormat(QImage::Format_RGB32);
    int rb[64] = {};
    int gb[64] = {};
    int bb[64] = {};
    int lb[64] = {};
    const int step = qMax(1, rgb.width() * rgb.height() / 400000);
    for (int y = 0; y < rgb.height(); y += step) {
        const QRgb *line = reinterpret_cast<const QRgb *>(rgb.constScanLine(y));
        for (int x = 0; x < rgb.width(); x += step) {
            const QRgb px = line[x];
            const int r = qRed(px);
            const int g = qGreen(px);
            const int b = qBlue(px);
            rb[qMin(63, r >> 2)]++;
            gb[qMin(63, g >> 2)]++;
            bb[qMin(63, b >> 2)]++;
            lb[qMin(63, int(0.299 * r + 0.587 * g + 0.114 * b) >> 2)]++;
        }
    }
    m_histogram->setBins(rb, gb, bb, lb);
}

// ---------------------------------------------------------------------------
// 显隐语义与动效（开/关动画与图层浮层共用 HudShell 同一套）
// ---------------------------------------------------------------------------

void MetadataPanel::showHud()
{
    ensureContent();
    setVisible(true);
    raise();
}

void MetadataPanel::dismiss()
{
    if (m_closing || !isVisible()) {
        return;
    }
    m_closing = true;
    emit closed();
    hudAnimateDismiss(this, m_effect, [this]() { m_closing = false; });
}

void MetadataPanel::hideNow()
{
    const bool wasVisible = isVisible();
    m_closing = false;
    hudStopAnimations(this);
    if (m_effect) {
        m_effect->setScaleOn(false);
        m_effect->setProgress(1.0);
    }
    setVisible(false);
    if (wasVisible) {
        emit closed();
    }
}

bool MetadataPanel::histFolded() const
{
    return !m_histExpanded;
}

void MetadataPanel::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_backdrop) {
        m_backdrop->invalidate();
    }
    hudAnimateShow(this, m_effect);
}

void MetadataPanel::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (m_backdrop) {
        m_backdrop->setGeometry(rect());
        m_backdrop->invalidate();
    }
}

bool MetadataPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut) {
        updateFocusProperty(watched, event);
    }
    return QWidget::eventFilter(watched, event);
}

void MetadataPanel::updateFocusProperty(QObject *watched, QEvent *event)
{
    auto *w = qobject_cast<QWidget *>(watched);
    if (!w) {
        return;
    }
    bool kbd = false;
    if (event->type() == QEvent::FocusIn) {
        const Qt::FocusReason reason = static_cast<QFocusEvent *>(event)->reason();
        kbd = reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason
              || reason == Qt::ShortcutFocusReason;
    }
    if (w->property("kbdFocus").toBool() != kbd) {
        w->setProperty("kbdFocus", kbd);
        w->style()->unpolish(w);
        w->style()->polish(w);
        w->update();
    }
}
