#pragma once

// SettingsDialog 自定义控件：底栏样式卡/预览条/调色板 + 键盘行区/按键序列控件。
// 从 SettingsDialog.cpp 原样搬出，供页面拆分后的多个 TU 共用。

#include "PopupComboBox.h"
#include "SettingsDialog.h"

#include "AppMenuPreview.h"
#include "Chrome.h"
#include "CommandCatalog.h"
#include "DecodeService.h"
#include "DockLayout.h"
#include "DirectoryLoader.h"
#include "LanguageRuntime.h"
#include "PanoExtension.h"
#include "LivePhotoExtension.h"
#include "PerfBudget.h"
#include "TileStore.h"

#include "sole_config_keys.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QFileInfo>
#include <QTextStream>
#include <QToolTip>
#include <QCursor>
#include <QDateTime>
#include <QTime>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QFontMetrics>
#include <QFrame>
#include <QGridLayout>
#include <QElapsedTimer>

#include <cstdio>
#include <functional>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QMessageBox>
#include <QMouseEvent>
#include <QDrag>
#include <QMimeData>
#include <QToolButton>
#include <QPalette>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QScreen>
#include <QSet>
#include <QSizePolicy>
#include <QShowEvent>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QAbstractItemView>
#include <QFont>
#include <QStyle>
#include <QStyleHints>
#include <QStyleOptionButton>
#include <QStylePainter>
#include <QTimer>
#include <QUrl>
#include <QVersionNumber>
#include <QVBoxLayout>
#include <QWidget>
#include <QWheelEvent>
#include <functional>
#include <algorithm>
#include <memory>
#include <cmath>
#include <shobjidl.h>
#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

#include "Config.h"
#include "MainWindow.h"
#include "MenuCatalog.h"
#include "MenuIcons.h"
#include "PillToggle.h"
#include "Theme.h"
#include "UpdateChecker.h"
#include "UiStyle.h"
#include "AppIcon.h"

#include <QOperatingSystemVersion>

// ---------------------------------------------------------------------------
// DOCK-2 底栏样式预览卡：QPainter 自绘缩略示意图 + 标题/说明，选中态高亮边框
// 与右上勾选徽标；点击回调由宿主接到隐藏数据孪生下拉，复用既有即时预览链路。
// ---------------------------------------------------------------------------
class DockStyleCard : public QWidget
{
public:
    QString key;        // floating | capsule | edge
    QString title;
    QString desc;
    std::function<void()> onClick;

    explicit DockStyleCard(QWidget *parent = nullptr) : QWidget(parent)
    {
        setCursor(Qt::PointingHandCursor);
        // 120px 按中文单行说明定高；英文说明会折成两行（如 "long track and
        // large thumb"），底部降部会被卡片边框裁掉。增高 12px 给两行留呼吸位。
        setMinimumSize(150, 132);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAttribute(Qt::WA_Hover);
    }

    void setSelected(bool on)
    {
        if (m_selected == on)
            return;
        m_selected = on;
        update();
    }
    bool isSelected() const { return m_selected; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const QRectF r = rect().adjusted(0.5, 0.5, -0.5, -0.5);

        // #110：原型 .ap-dock-card —— card-sub 底 + 1px 发丝描边 + 10px 圆角，
        // 选中时 1.5px 主题蓝描边 + 外发光；不再用整块白色底。
        p.setPen(Qt::NoPen);
        p.setBrush(m_selected ? UiStyle::apple::accentSoftColor() : UiStyle::apple::cardSubColor());
        p.drawRoundedRect(r, 10, 10);

        if (m_selected) {
            p.setPen(QPen(UiStyle::apple::accentSoftColor(), 3));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r.adjusted(-0.5, -0.5, 0.5, 0.5), 10.5, 10.5);
            p.setPen(QPen(UiStyle::apple::accentColor(), 1.5));
        } else {
            p.setPen(QPen(UiStyle::apple::cardBorderColor(), 1));
        }
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 10, 10);

        // 上半：底栏缩略示意图（原型内缩 11，示意高度 62）
        const QRectF glyph(rect().left() + 11, 11, rect().width() - 22, 62);
        drawGlyph(p, glyph);

        // 下半：标题（12.5/600）+ 说明（11/次要色）
        const QColor ink = UiStyle::apple::textColor();
        const QColor muted = UiStyle::apple::mutedColor();
        const QRectF textRect(rect().left() + 11, glyph.bottom() + 8,
                               rect().width() - 22, rect().bottom() - glyph.bottom() - 11);
        QFont f = font();
        f.setPixelSize(12.5);
        f.setWeight(QFont::DemiBold);
        p.setFont(f);
        p.setPen(ink);
        const QRectF titleRect = QRectF(textRect.left(), textRect.top(),
                                        textRect.width(), 18);
        p.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, title);
        f.setPixelSize(11);
        f.setWeight(QFont::Normal);
        p.setFont(f);
        p.setPen(muted);
        const QRectF descRect = QRectF(textRect.left(), titleRect.bottom() + 2,
                                       textRect.width(), textRect.bottom() - titleRect.bottom() - 2);
        p.drawText(descRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, desc);

        // 选中勾选徽标（右上圆形底 + 白色对勾）
        if (m_selected) {
            const qreal d = 18;
            const QRectF badge(rect().right() - 12 - d, 10, d, d);
            p.setPen(Qt::NoPen);
            p.setBrush(UiStyle::apple::accentColor());
            p.drawEllipse(badge);
            const QPointF c = badge.center();
            p.setPen(QPen(QColor(255, 255, 255), 1.8, Qt::SolidLine,
                          Qt::RoundCap, Qt::RoundJoin));
            p.drawLine(QPointF(c.x() - 4.5, c.y() + 0.5), QPointF(c.x() - 1.2, c.y() + 3.8));
            p.drawLine(QPointF(c.x() - 1.2, c.y() + 3.8), QPointF(c.x() + 4.5, c.y() - 3.2));
        }
    }

    void mouseReleaseEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton && rect().contains(e->pos()) && onClick)
            onClick();
    }

private:
    void drawGlyph(QPainter &p, const QRectF &area) const
    {
        // The style cards show both the image canvas and its control bar.
        p.setPen(QPen(UiStyle::apple::lineColor(), 1));
        p.setBrush(UiStyle::apple::cardSubColor());
        p.drawRoundedRect(area, 6, 6);
        const QRectF canvas(area.center().x() - area.width() * 0.34,
                            area.top() + 10, area.width() * 0.68, 25);
        QLinearGradient image(canvas.topLeft(), canvas.bottomRight());
        image.setColorAt(0, QColor(55, 105, 132, 145));
        image.setColorAt(1, QColor(83, 73, 142, 145));
        p.setPen(QPen(QColor(120, 145, 169, 85), 1));
        p.setBrush(image);
        p.drawRoundedRect(canvas, 3, 3);
        // 窗台基线（窗口下缘示意）
        const QColor line(QString::fromLatin1(UiStyle::pick("#43464b", "#d4d7db")));
        p.setPen(QPen(line, 1, Qt::SolidLine, Qt::RoundCap));
        const qreal baseY = area.bottom() - 2;
        if (key == QLatin1String("edge"))
            p.drawLine(QPointF(area.left(), baseY - 15), QPointF(area.right(), baseY - 15));

        const QColor bar(QString::fromLatin1(UiStyle::pick("#26282b", "#3a3d42")));
        const QColor track(QString::fromLatin1(UiStyle::pick("#55585e", "#8a8e94")));
        const QColor thumb(245, 245, 245);
        const qreal barH = 12;
        const qreal barY = baseY - barH - 4;

        if (key == QLatin1String("edge")) {
            // 贴底扁平条：铺满示意宽度；操作钮 + 滑条整组水平居中。
            p.setPen(Qt::NoPen);
            p.setBrush(bar);
            p.drawRect(QRectF(area.left(), barY, area.width(), barH));
            const qreal btn = 8;
            const qreal trackW = 56;
            const qreal groupW = 3 * btn + 2 * 3 + 10 + trackW;
            qreal gx = area.center().x() - groupW / 2;
            p.setBrush(QColor(255, 255, 255, 40));
            for (int i = 0; i < 3; ++i) {
                p.drawRoundedRect(QRectF(gx, barY + 2, btn, btn), 2, 2);
                gx += btn + 3;
            }
            gx += 7;
            p.setPen(QPen(track, 3, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(gx, barY + barH / 2), QPointF(gx + trackW, barY + barH / 2));
            p.setPen(Qt::NoPen);
            p.setBrush(thumb);
            p.drawEllipse(QPointF(gx + trackW * 0.4, barY + barH / 2), 4, 4);
            return;
        }

        // 两套悬浮：短圆角岛 / 全圆长胶囊，居中悬于基线之上。
        const bool capsule = (key == QLatin1String("capsule"));
        const qreal barW = capsule ? area.width() - 24 : area.width() * 0.62;
        const QRectF barRect(area.center().x() - barW / 2, barY, barW, barH);
        p.setPen(Qt::NoPen);
        p.setBrush(bar);
        p.drawRoundedRect(barRect, capsule ? barH / 2.0 : 4.0, capsule ? barH / 2.0 : 4.0);
        // 左侧小钮组
        p.setBrush(QColor(255, 255, 255, 40));
        qreal gx = barRect.left() + 5;
        for (int i = 0; i < 3; ++i) {
            p.drawRoundedRect(QRectF(gx, barY + 2, 8, 8), 2, 2);
            gx += 11;
        }
        // 轨道 + 滑块（Capsule：原型 20261216 的凹槽长胶囊轨道 + 白色大圆球）
        const qreal trackL = gx + 4;
        const qreal trackR = barRect.right() - 12;
        if (capsule) {
            const qreal th = 5.5;
            const QRectF groove(trackL, barY + barH / 2.0 - th / 2.0, trackR - trackL, th);
            p.setPen(QPen(QColor(255, 255, 255, 26), 0.6));
            p.setBrush(UiStyle::isLight() ? QColor(214, 216, 221, 235)
                                          : QColor(14, 15, 18, 235));
            p.drawRoundedRect(groove, th / 2.0, th / 2.0);
            const QPointF c(trackL + (trackR - trackL) * 0.35, groove.center().y());
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(0, 0, 0, 110));
            p.drawEllipse(c + QPointF(0, 0.6), 4.0, 4.0);
            p.setBrush(QColor(0xF5, 0xF5, 0xF7));
            p.drawEllipse(c, 3.6, 3.6);
        } else {
            p.setPen(QPen(track, 2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(trackL, barY + barH / 2), QPointF(trackR, barY + barH / 2));
            p.setPen(Qt::NoPen);
            p.setBrush(thumb);
            p.drawEllipse(QPointF(trackL + (trackR - trackL) * 0.35, barY + barH / 2), 3.5, 3.5);
        }
    }

    bool m_selected = false;
};

// ---------------------------------------------------------------------------
// #9 底栏自定义（2026-11-29 定稿）：预览条 + 可用按钮区。
// 两处共用同一份 key 顺序表（DockLayout），拖入 / 拖动换位 / 拖回移除都只改这份
// 顺序；图标一律走 DockLayout → AppIcon 的同一映射，不在这里另存图标表。
// ---------------------------------------------------------------------------
inline QString dockKeyLabel(const QString &key)
{
    using namespace DockLayout;
    if (key == QLatin1String(Key::Open))         return QCoreApplication::translate("SettingsDialog", "打开");
    if (key == QLatin1String(Key::Overview))     return QCoreApplication::translate("SettingsDialog", "图片总览");
    if (key == QLatin1String(Key::List))         return QCoreApplication::translate("SettingsDialog", "缩略图栏");
    if (key == QLatin1String(Key::ZoomOut))      return QCoreApplication::translate("SettingsDialog", "缩小");
    if (key == QLatin1String(Key::ZoomValue))    return QCoreApplication::translate("SettingsDialog", "适合 / 100%");
    if (key == QLatin1String(Key::ZoomIn))       return QCoreApplication::translate("SettingsDialog", "放大");
    if (key == QLatin1String(Key::Rotate))       return QCoreApplication::translate("SettingsDialog", "向左旋转");
    if (key == QLatin1String(Key::RotateRight))  return QCoreApplication::translate("SettingsDialog", "向右旋转");
    if (key == QLatin1String(Key::SaveLossless)) return QCoreApplication::translate("SettingsDialog", "无损保存");
    if (key == QLatin1String(Key::Fullscreen))   return QCoreApplication::translate("SettingsDialog", "全屏");
    if (key == QLatin1String(Key::Delete))       return QCoreApplication::translate("SettingsDialog", "删除");
    if (key == QLatin1String(Key::Copy))         return QCoreApplication::translate("SettingsDialog", "复制图片");
    if (key == QLatin1String(Key::SaveAs))       return QCoreApplication::translate("SettingsDialog", "另存为");
    if (key == QLatin1String(Key::Print))        return QCoreApplication::translate("SettingsDialog", "打印");
    if (key == QLatin1String(Key::Info))         return QCoreApplication::translate("SettingsDialog", "图片信息");
    if (key == QLatin1String(Key::Reveal))       return QCoreApplication::translate("SettingsDialog", "定位文件");
    if (key == QLatin1String(Key::Resize))       return QCoreApplication::translate("SettingsDialog", "调整大小");
    if (key == QLatin1String(Key::Pin))          return QCoreApplication::translate("SettingsDialog", "窗口置顶");
    if (key == QLatin1String(Key::Borderless))   return QCoreApplication::translate("SettingsDialog", "无边框查看");
    if (key == QLatin1String(Key::Bookmark))     return QCoreApplication::translate("SettingsDialog", "添加书签");
    if (key == QLatin1String(Key::OpenWith))     return QCoreApplication::translate("SettingsDialog", "用图像编辑器打开");
    if (key == QLatin1String(Key::Separator))    return QCoreApplication::translate("SettingsDialog", "分隔线");
    if (key == QLatin1String(Key::Pager))        return QCoreApplication::translate("SettingsDialog", "翻页与进度");
    if (key == QLatin1String(Key::Lock))         return QCoreApplication::translate("SettingsDialog", "底栏锁");
    return key;
}

// #69：「适合 / 100%」是文字胶囊，不再和「无边框查看」共用 frame 图标。
// 预览条与可用区共用同一段绘制，深浅主题都走 UiStyle::dockPreview 令牌。
inline void drawDockZoomCapsule(QPainter &p, const QRectF &r, const QString &text)
{
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(UiStyle::dockPreview::capsuleBg());
    p.drawRoundedRect(r.adjusted(0.5, 0.5, -0.5, -0.5), 6, 6);
    p.setFont(UiStyle::font(10));
    p.setPen(UiStyle::dockPreview::capsuleInk());
    p.drawText(r, Qt::AlignCenter, text);
    p.restore();
}

inline QPixmap dockZoomCapsulePixmap(const QString &text)
{
    QPixmap pm(56, 20);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    drawDockZoomCapsule(p, QRectF(0, 0, pm.width(), pm.height()), text);
    return pm;
}

// 分隔线单独摆放：可用区里画成竖线，和普通功能按钮的方框图标明显区分。
inline QPixmap dockSeparatorPixmap(const QColor &ink)
{
    QPixmap pm(20, 20);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(ink, 1.5, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(10, 3), QPointF(10, 17));
    return pm;
}

namespace {
constexpr int kDockBtn = 30;
constexpr int kDockGap = 3;
constexpr int kDockSep = 13;
constexpr int kDockPad = 8;
const char *kDockMime = "application/x-soleview-dockkey";
// 拖动载荷由 DockLayout 严格解析（#80）：可用区 = "add:<key>"，预览内 =
// "move:<下标>:<key>"。格式不对或 key 不在表内一律 invalid，落点必须拒绝，
// 不能退回成「按 key 插入 / 删除」。
DockLayout::DragPayload dockMimePayload(const QMimeData *m)
{
    DockLayout::DragPayload p;
    if (!m || !m->hasFormat(QLatin1String(kDockMime)))
        return p;
    return DockLayout::parseDragPayload(QString::fromUtf8(m->data(QLatin1String(kDockMime))));
}
// 可信来源：预览条内拖动的 QDrag 源就是预览条本身；可用区拖动的源是设置对话框
// （可用区的 QDrag 在 SettingsDialog 上创建）。外部伪造的 MIME 没有这两个 source。
inline bool dockDragFromPalette(const QDropEvent *e)
{
    return e && qobject_cast<SettingsDialog *>(e->source()) != nullptr;
}
inline bool dockDragFromPreview(const QDropEvent *e, const QWidget *preview)
{
    return e && e->source() == preview;
}
inline int dockEntryWidth(const QString &key)
{
    if (key == QLatin1String(DockLayout::Key::Separator))
        return kDockSep;
    if (key == QLatin1String(DockLayout::Key::Pager))
        return kDockBtn * 2 + 8 + 40;   // 预览里滑条画 40px 示意
    if (key == QLatin1String(DockLayout::Key::ZoomValue))
        return 74;
    return kDockBtn;
}
} // namespace

// 预览条：一条横向工具栏，图标按钮 + 竖分隔线 + 翻页组。
class DockPreviewBar : public QWidget
{
public:
    QStringList keys;
    std::function<void(const QStringList &)> onChanged;
    std::function<void(int)> onSelect;   // 选中格变化（-1 = 未选中）
    QScrollArea *scrollHost = nullptr;
    // #110：预览条跟随「底栏自定义」的样式联动（悬浮 / 胶囊 / 贴底）。
    QString styleKey = QStringLiteral("floating");
    int selected = -1;                   // 原型 .ap-dk-cell.selected

    explicit DockPreviewBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setAcceptDrops(true);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumHeight(44);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setObjectName(QStringLiteral("dockPreviewBar"));
        setToolTip(QCoreApplication::translate("SettingsDialog",
                                               "拖动按钮调整顺序；拖到下方可用区可移除。"));
    }

    void setKeys(const QStringList &k)
    {
        keys = k;
        focused = keys.isEmpty() ? -1 : qBound(0, focused, keys.size() - 1);
        selected = keys.isEmpty() ? -1 : qBound(-1, selected, keys.size() - 1);
        setMinimumWidth(sizeHint().width());
        updateGeometry();
        update();
    }

    void setStyleKey(const QString &key)
    {
        if (styleKey == key)
            return;
        styleKey = key;
        setMinimumWidth(sizeHint().width());
        updateGeometry();
        update();
    }

    QSize sizeHint() const override
    {
        int w = horizontalPad() * 2;
        for (const QString &k : keys)
            w += dockEntryWidth(k) + kDockGap;
        return QSize(w, 44);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        const int barWidth = styleKey == QLatin1String("edge") ? width() : qMin(width(), sizeHint().width() + 32);
        const QRectF r((width() - barWidth) / 2.0 + 0.5, 0.5, barWidth - 1.0, height() - 1.0);
        // #110：原型 .ap-dock-bar-live —— card-solid 底 + 强发丝描边 + 44 高，
        // 胶囊档全圆角、贴底档只留下方圆角。
        const qreal radius = styleKey == QLatin1String("capsule") ? r.height() / 2.0
                        : styleKey == QLatin1String("edge")    ? 9.0
                                                               : 10.0;
        QPainterPath shape;
        if (styleKey == QLatin1String("edge")) {
            shape.addRoundedRect(r, radius, radius);
            QPainterPath squareTop;
            squareTop.addRect(QRectF(r.left(), r.top(), r.width(), radius));
            shape = shape.united(squareTop);
        } else {
            shape.addRoundedRect(r, radius, radius);
        }
        p.setPen(QPen(UiStyle::apple::lineStrongColor(), 1));
        p.setBrush(UiStyle::isLight() ? QColor(255, 255, 255, 235) : QColor(0x28, 0x28, 0x2b));
        p.drawPath(shape);

        const QColor ink(QString::fromLatin1(UiStyle::pick("#d7d9dc", "#26282a")));
        const QColor selInk = UiStyle::apple::accentColor();
        int x = contentStart();
        int idx = 0;
        for (const QString &key : keys) {
            const int w = dockEntryWidth(key);
            const QRect cell(x, (height() - kDockBtn) / 2, w, kDockBtn);
            if (key == QLatin1String(DockLayout::Key::Separator)) {
                // 竖线走语义令牌：浅色下不再隐身（#80 排查 §19）。
                p.setPen(QPen(UiStyle::dockPreview::separator(), 1.5));
                p.drawLine(QPointF(cell.center().x() + 0.5, cell.top() + 5),
                           QPointF(cell.center().x() + 0.5, cell.bottom() - 5));
                x += w + kDockGap;
                ++idx;
                continue;
            }
            if (idx == selected) {
                // 原型 .ap-dk-cell.selected：强调色淡染 + 强调色描边 + 图标转蓝。
                p.setPen(QPen(selInk, 1.2));
                p.setBrush(UiStyle::apple::accentSoftColor());
                p.drawRoundedRect(QRectF(cell), 7, 7);
            } else if (idx == hovered) {
                p.setPen(Qt::NoPen);
                p.setBrush(UiStyle::apple::hoverColor());
                p.drawRoundedRect(QRectF(cell), 7, 7);
            }
            if (idx == focused && hasFocus()) {
                p.setPen(QPen(UiStyle::hud::focusRing(), 2));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(QRectF(cell).adjusted(1, 1, -1, -1), 7, 7);
            }
            const QColor cellInk = idx == selected ? selInk : ink;
            if (key == QLatin1String(DockLayout::Key::Pager)) {
                // #124 小细节：预览条与主窗口真实底栏一致，`<` `>` 并排放在
                // 进度滑条左侧（原先是 `<` 左、`>` 右把滑条夹在中间）。
                const QRectF left(cell.left(), cell.center().y() - 9, 18, 18);
                const QRectF right(cell.left() + 19, cell.center().y() - 9, 18, 18);
                AppIcon::paint(p, QStringLiteral("chevron-left"), left, cellInk);
                AppIcon::paint(p, QStringLiteral("chevron-right"), right, cellInk);
                const qreal trackL = cell.left() + 42;
                const qreal trackR = cell.right() - 4;
                if (styleKey == QLatin1String("capsule")) {
                    // #124：长胶囊预览同步为 20px（示意）凹槽长胶囊轨迹 + 白色圆球。
                    const qreal th = 20.0;
                    const QRectF groove(trackL, cell.center().y() - th / 2.0 + 0.5,
                                        trackR - trackL, th);
                    p.setPen(QPen(UiStyle::isLight() ? QColor(0, 0, 0, 36)
                                                     : QColor(255, 255, 255, 24), 0.8));
                    p.setBrush(UiStyle::isLight() ? QColor(214, 216, 221, 235)
                                                  : QColor(14, 15, 18, 235));
                    p.drawRoundedRect(groove, th / 2.0, th / 2.0);
                    const QPointF c(trackL + 8 + (trackR - trackL - 16) * 0.35,
                                    groove.center().y());
                    p.setPen(Qt::NoPen);
                    p.setBrush(QColor(0, 0, 0, 90));
                    p.drawEllipse(c + QPointF(0, 1.0), 6.0, 6.0);
                    p.setBrush(QColor(0xF5, 0xF5, 0xF7));
                    p.drawEllipse(c, 5.5, 5.5);
                } else {
                    const qreal trackHeight = 3;
                    const QRectF track(trackL, cell.center().y() - trackHeight / 2,
                                       trackR - trackL, trackHeight);
                    p.setPen(Qt::NoPen);
                    p.setBrush(UiStyle::dockPreview::track());
                    p.drawRoundedRect(track, 1.5, 1.5);
                    p.setBrush(Qt::white);
                    p.setPen(QPen(QColor(0, 0, 0, 55), 1));
                    p.drawEllipse(QPointF(track.center().x() - track.width() * 0.15,
                                          track.center().y()), 5, 5);
                }
            } else if (key == QLatin1String(DockLayout::Key::Lock)) {
                const bool locked = Config::instance().dockLocked();
                AppIcon::paint(p, QLatin1String(locked ? "lock-closed" : "lock-open"),
                               QRectF(cell.left() + 6, cell.top() + 6, 18, 18), cellInk,
                               locked ? AppIcon::Style::Filled : AppIcon::Style::Regular);
            } else if (key == QLatin1String(DockLayout::Key::ZoomValue)) {
                drawDockZoomCapsule(p, QRectF(cell.left(), cell.center().y() - 10, w, 20),
                                    dockKeyLabel(key));
            } else {
                const QString id = DockLayout::iconId(key);
                if (!id.isEmpty())
                    AppIcon::paint(p, id, QRectF(cell.left() + 6, cell.top() + 6, 18, 18), cellInk);
            }
            x += w + kDockGap;
            ++idx;
        }
    }

    void mousePressEvent(QMouseEvent *e) override
    {
        if (e->button() != Qt::LeftButton)
            return;
        pressed = indexAt(e->position().toPoint());
        if (pressed >= 0) {
            focused = pressed;
        }
        // 原型：点格子 = 选中（右侧选中栏显示名称 + 移出底栏），点空白 = 取消选中。
        if (selected != pressed) {
            selected = pressed;
            update();
            if (onSelect)
                onSelect(selected);
        }
        pressPos = e->position().toPoint();
    }

    void mouseReleaseEvent(QMouseEvent *event) override
    {
        if (event->button() == Qt::LeftButton)
            pressed = -1;
        QWidget::mouseReleaseEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (!scrollHost || keys.isEmpty()) {
            QWidget::keyPressEvent(event);
            return;
        }
        switch (event->key()) {
        case Qt::Key_Left: focused = qMax(0, focused - 1); break;
        case Qt::Key_Right: focused = qMin(keys.size() - 1, focused + 1); break;
        case Qt::Key_Home: focused = 0; break;
        case Qt::Key_End: focused = keys.size() - 1; break;
        default: QWidget::keyPressEvent(event); return;
        }
        int left = contentStart();
        for (int index = 0; index < focused; ++index) {
            left += dockEntryWidth(keys.at(index)) + kDockGap;
        }
        auto *bar = scrollHost->horizontalScrollBar();
        const int right = left + dockEntryWidth(keys.at(focused));
        const int visibleWidth = scrollHost->viewport()->width();
        if (left < bar->value()) {
            bar->setValue(left);
        } else if (right > bar->value() + visibleWidth) {
            bar->setValue(right - visibleWidth);
        }
        update();
        event->accept();
    }

    void mouseMoveEvent(QMouseEvent *e) override
    {
        const QPoint pos = e->position().toPoint();
        const int idx = indexAt(pos);
        if (idx != hovered) {
            hovered = idx;
            if (idx >= 0 && idx < keys.size())
                QToolTip::showText(e->globalPosition().toPoint(),
                                   dockKeyLabel(keys.at(idx)), this);
            update();
        }
        if (pressed >= 0 && (e->buttons() & Qt::LeftButton)
            && (pos - pressPos).manhattanLength() >= QApplication::startDragDistance()) {
            const int sourceIndex = pressed;
            const QString key = keys.value(sourceIndex);
            // 锁固定在末端，不允许拖走。
            if (key == QLatin1String(DockLayout::Key::Lock)) {
                pressed = -1;
                return;
            }
            auto *drag = new QDrag(this);
            auto *mime = new QMimeData;
            // 带上源下标：落回预览时只移动这一条。分隔线可重复，不能按 key 全删（#80）。
            mime->setData(QLatin1String(kDockMime),
                          DockLayout::makeDragPayload(key, sourceIndex).toUtf8());
            drag->setMimeData(mime);
            const QColor ink(230, 231, 234);
            if (key == QLatin1String(DockLayout::Key::Separator)) {
                drag->setPixmap(dockSeparatorPixmap(ink));
            } else if (key == QLatin1String(DockLayout::Key::ZoomValue)) {
                drag->setPixmap(dockZoomCapsulePixmap(dockKeyLabel(key)));
            } else {
                const QString id = DockLayout::iconId(key);
                drag->setPixmap(AppIcon::pixmap(id.isEmpty() ? QStringLiteral("dots") : id,
                                               18, ink, AppIcon::Style::Regular, 2.0));
            }
            pressed = -1;
            drag->exec(Qt::MoveAction, Qt::MoveAction);
            update();
        }
    }

    void leaveEvent(QEvent *) override
    {
        hovered = -1;
        update();
    }

    void dragEnterEvent(QDragEnterEvent *e) override
    {
        if (acceptsDrag(e))
            e->acceptProposedAction();
        else
            e->ignore();
    }

    void dragMoveEvent(QDragMoveEvent *e) override
    {
        if (acceptsDrag(e))
            e->acceptProposedAction();
        else
            e->ignore();
    }

    void dropEvent(QDropEvent *e) override
    {
        if (!acceptsDrag(e)) {
            e->ignore();   // 格式/来源/下标不匹配：整次拒绝，不插也不删
            return;
        }
        const DockLayout::DragPayload drag = dockMimePayload(e->mimeData());
        const int at = insertIndexAt(e->position().toPoint());
        // 预览内拖动只移动源下标那一条；从可用区拖入的分隔线是新增一条，
        // 其它动作仍按 key 去重（原规则）。语义集中在 DockLayout::insertAt。
        const QStringList next = DockLayout::insertAt(
            keys, drag.key, at, drag.fromPalette ? -1 : drag.sourceIndex);
        e->acceptProposedAction();
        if (next != keys && onChanged)
            onChanged(next);
    }

private:
    int horizontalPad() const
    {
        return kDockPad + (styleKey == QLatin1String("capsule") ? 6 : 0);
    }

    int contentStart() const
    {
        return qMax(0, (width() - sizeHint().width()) / 2) + horizontalPad();
    }

    bool acceptsDrag(const QDropEvent *e) const
    {
        const DockLayout::DragPayload p = dockMimePayload(e->mimeData());
        if (!p.valid)
            return false;
        if (p.fromPalette)
            return dockDragFromPalette(e);
        if (!dockDragFromPreview(e, this))
            return false;
        // 带源下标的 move 必须指向当前表里的同一条；越界/错项视为伪造或过期。
        return p.sourceIndex >= 0 && p.sourceIndex < keys.size()
               && keys.at(p.sourceIndex) == p.key;
    }
    int indexAt(const QPoint &pos) const
    {
        int x = contentStart();
        for (int i = 0; i < keys.size(); ++i) {
            const int w = dockEntryWidth(keys.at(i)) + kDockGap;
            if (pos.x() >= x && pos.x() < x + w && pos.y() >= 0 && pos.y() <= height())
                return i;
            x += w;
        }
        return -1;
    }
    int insertIndexAt(const QPoint &pos) const
    {
        int x = contentStart();
        for (int i = 0; i < keys.size(); ++i) {
            const int w = dockEntryWidth(keys.at(i)) + kDockGap;
            if (pos.x() < x + w / 2)
                return i;
            x += w;
        }
        return keys.size();
    }

    int pressed = -1;
    int hovered = -1;
    int focused = -1;
    QPoint pressPos;
};

// 可用按钮区：网格按钮，拖出即加入；双击加到末尾。
class DockPaletteButton : public QToolButton
{
public:
    QString key;
    std::function<void(const QString &)> onDragStart;
    std::function<void(const QString &)> onActivate;

    explicit DockPaletteButton(QWidget *parent = nullptr) : QToolButton(parent)
    {
        setObjectName(QStringLiteral("dockPaletteTile"));
        setAutoRaise(false);
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::OpenHandCursor);
        setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        setIconSize(QSize(16, 16));
        setMinimumWidth(84);
        setFixedHeight(34);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(this, &QToolButton::clicked, this, [this]() {
            if (onActivate)
                onActivate(key);
        });
    }

protected:
    void mouseDoubleClickEvent(QMouseEvent *e) override
    {
        if (e->button() == Qt::LeftButton) {
            e->accept();
            return;
        }
        QToolButton::mouseDoubleClickEvent(e);
    }
    void keyPressEvent(QKeyEvent *e) override
    {
        if (onActivate && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter
                           || e->key() == Qt::Key_Space)) {
            if (!e->isAutoRepeat())
                onActivate(key);
            e->accept();
            return;
        }
        QToolButton::keyPressEvent(e);
    }

    void mousePressEvent(QMouseEvent *e) override
    {
        pressPos = e->position().toPoint();
        QToolButton::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent *e) override
    {
        if (e->buttons() & Qt::LeftButton
            && (e->position().toPoint() - pressPos).manhattanLength() >= QApplication::startDragDistance()) {
            setDown(false);
            if (onDragStart)
                onDragStart(key);
            e->accept();
            return;
        }
        QToolButton::mouseMoveEvent(e);
    }
private:
    QPoint pressPos;
};

// 可用区容器：在确认接受预览条的放置事件后，按源下标移除单个条目。
class DockPaletteGrid : public QWidget
{
public:
    DockPreviewBar *preview = nullptr;

    explicit DockPaletteGrid(QWidget *parent = nullptr) : QWidget(parent)
    {
        setAcceptDrops(true);
    }

protected:
    void dragEnterEvent(QDragEnterEvent *e) override
    {
        if (acceptsPreviewMove(e))
            e->acceptProposedAction();
        else
            e->ignore();
    }
    void dragMoveEvent(QDragMoveEvent *e) override
    {
        if (acceptsPreviewMove(e))
            e->acceptProposedAction();
        else
            e->ignore();
    }
    void dropEvent(QDropEvent *e) override
    {
        if (!acceptsPreviewMove(e) || !preview->onChanged) {
            e->ignore();
            return;
        }
        const DockLayout::DragPayload drag = dockMimePayload(e->mimeData());
        const QStringList next = DockLayout::removeAt(preview->keys, drag.sourceIndex, drag.key);
        e->acceptProposedAction();
        if (next != preview->keys)
            preview->onChanged(next);
    }

private:
    // 只接「预览条把某一条拖回可用区」：来源必须是预览条、格式必须是 move、
    // 下标必须指向同一条。翻页组与锁不从这里移除（翻页组删掉会被 sanitize
    // 补回锁前，等于漂移）。
    bool acceptsPreviewMove(const QDropEvent *e) const
    {
        if (!preview || !dockDragFromPreview(e, preview))
            return false;
        const DockLayout::DragPayload p = dockMimePayload(e->mimeData());
        if (!p.valid || p.fromPalette)
            return false;
        if (p.key == QLatin1String(DockLayout::Key::Pager)
            || p.key == QLatin1String(DockLayout::Key::Lock))
            return false;
        return p.sourceIndex >= 0 && p.sourceIndex < preview->keys.size()
               && preview->keys.at(p.sourceIndex) == p.key;
    }
};


// ---------------------------------------------------------------------------
// 键盘页行区：高度按整行吸附（行 32 + 分隔线 1），自己滚。
// 起因（2026-11-04 09:44 用户截图）：表格直接放页面里时，内容区底边会把最后
// 一行「删除」切成半行，看上去像被裁坏。改成整行数高度后，要么完整显示某一行，
// 要么整行藏起来等滚动，不会再出现半行。
// ---------------------------------------------------------------------------
class KeyRowsArea : public QScrollArea
{
public:
    explicit KeyRowsArea(QWidget *parent = nullptr) : QScrollArea(parent)
    {
        setFrameShape(QFrame::NoFrame);
        setWidgetResizable(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        // sizeHint 跟随内容：行区不再吃 stretch（M-05），若仍用 QScrollArea 的默认
        // sizeHint（与内容无关的预置值），表格只按 360 高分配、键盘行会被逼出滚动条。
        setSizeAdjustPolicy(QAbstractScrollArea::AdjustToContents);
    }

    // hint / head 是行区之外、同样占据纵向空间的固定部件。
    // extra：行区之外新增的部件（键盘页状态图例），也要从可用高度里扣掉，
    // 否则键盘行会算出过高、表格底部越出页面。其余页不传，行为不变。
    void snapTo(QWidget *hint, QWidget *head, int rowStep, QWidget *extra = nullptr,
                int fixedContent = 0)
    {
        m_hint = hint;
        m_head = head;
        m_extra = extra;
        m_step = rowStep;
        m_fixedContent = fixedContent;
        QWidget *w = parentWidget();
        while (w && !qobject_cast<QScrollArea *>(w)) {
            w = w->parentWidget();
        }
        if (auto *outer = qobject_cast<QScrollArea *>(w)) {
            m_outer = outer;
            m_page = outer->widget();
            outer->viewport()->installEventFilter(this);
            outer->installEventFilter(this);
            if (m_page)
                m_page->installEventFilter(this);
        }
        apply();
        // showEvent 时布局还没激活，viewport 高度常是旧值；等一轮事件循环再算一次。
        QTimer::singleShot(0, this, [this]() { apply(); });
    }

protected:
    bool eventFilter(QObject *o, QEvent *e) override
    {
        // 页面在 QStackedWidget 里时，隐藏页的 geometry 会先被清空、显示时才重排；
        // 只监听 viewport 的 Resize 会读到旧高度。这里把外层滚动区、viewport、页面
        // 本体一起监听，统一走 queued 重算，等布局激活后再取最终几何。
        if (e->type() == QEvent::Resize || e->type() == QEvent::Show) {
            if (m_outer && (o == m_outer || o == m_outer->viewport() || o == m_page))
                scheduleApply();
        }
        return QScrollArea::eventFilter(o, e);
    }

    void showEvent(QShowEvent *e) override
    {
        QScrollArea::showEvent(e);
        scheduleApply();
    }

    // 高度直接由内容 sizeHint 决定：QScrollArea 默认 sizeHint 是固定值（360），
    // 与 AdjustToContents 无关——stretch=0 时布局按 sizeHint 给高度，所以必须自己重写。
    // NoFrame 时 frameWidth()=0，高度 = 内容 sizeHint 高度。宽度沿用父类（跟随外层表格）。
    // stretch 模式（键盘页 2026-11-11 起）：表格吃满页面剩余高度，行区可压缩，
    // sizeHint 必须给一个小值；否则 QBoxLayout 先按内容自然高分配，页面被撑出
    // 外层滚动条。滚动范围仍由 widget 内容决定，不受这里影响。
    QSize sizeHint() const override
    {
        return QSize(QScrollArea::sizeHint().width(), 120);
    }

private:
    void scheduleApply()
    {
        // 重算放到下一轮事件循环：等页面/视口布局激活完，读到的才是最终高度。
        if (m_applyQueued)
            return;
        m_applyQueued = true;
        QTimer::singleShot(0, this, [this]() {
            m_applyQueued = false;
            apply();
        });
    }

    void apply()
    {
        if (!m_hint || !m_head || !m_outer) {
            return;
        }
        // 内容自然高 = 13 行 + 12 条分隔线 + 底部 12px 安全留白（在 rowsBox margin 里）
        const int natural = widget() ? qMax(1, widget()->sizeHint().height())
                                     : m_step * 13;
        // 可用高 = 外层可视高 − 提示行 − 表头 − 表格上下 1px 边框。
        // 页面 layout 在这三段之外已无其它纵向占用（margins/spacing 均 0，
        // 表格外 spacing 已随 M-05 删除），不再重复扣减。
        constexpr int kTableBorder = 2;
        // 分组头等固定内容也占纵向空间：先扣掉，再按整行数封顶。
        const int avail = m_outer->viewport()->height() - m_hint->height()
                          - m_head->height() - (m_extra ? m_extra->height() : 0)
                          - kTableBorder - m_fixedContent;

        // 高度两步走：
        // 1) 窗口够高 → 就取内容自然高，表格不再吃满页面，剩余纵向空间由页面底部弹簧吸收；
        // 2) 窗口不够高 → 封顶到「k 整行」= k*33−1（k 行 + (k−1) 条线），仅行区内部滚动，
        //    页面不出现外层滚动条；k 下限 1，避免极矮窗口算出 0。
        // 统一用固定高度而不是只设 maximumHeight：表格已不再是 stretch 项，
        // 只设 max 时布局仍按 sizeHint 撑开，封顶不会真正生效。
        int target = natural;
        if (avail < natural) {
            const int k = qBound(1, avail / m_step, 14);
            target = k * m_step - 1;
        }
        if (maximumHeight() != target) {
            setFixedHeight(target);
            updateGeometry();
        }
    }

    QWidget *m_hint = nullptr;
    QWidget *m_head = nullptr;
    QWidget *m_extra = nullptr;
    QWidget *m_page = nullptr;
    QScrollArea *m_outer = nullptr;
    int m_step = 33;
    int m_fixedContent = 0;   // 分组头等不参与整行吸附的固定内容高
    bool m_applyQueued = false;
};

// ---------------------------------------------------------------------------
// v2 checkbox（2026-11-11 修订）：表格内逐项启用用它，16×16 外框、勾选为
// 中性填充 + 对比色勾（不是蓝色）。自绘而不用 QSS ::indicator，原因有二：
//   1) 深/浅主题的勾色需要跟随填充色反转，QSS 只能靠两张位图；
//   2) 焦点环只在键盘导航时出现（kbFocus），和 PillToggle 用同一套规则。
// 命中区 24×24：16 外框 + 2px 环 + 2px 外距，正好满足规格的外距要求。
// ---------------------------------------------------------------------------
class V2CheckBox : public QCheckBox
{
public:
    explicit V2CheckBox(QWidget *parent = nullptr) : QCheckBox(parent)
    {
        setText(QString());
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setFixedSize(24, 24);
    }

    QSize sizeHint() const override { return QSize(24, 24); }
    QSize minimumSizeHint() const override { return QSize(24, 24); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF box((width() - 16) / 2.0, (height() - 16) / 2.0, 16, 16);
        const bool on = isChecked();
        QColor fill = on ? UiStyle::fluent::switchOffColor() : QColor(0, 0, 0, 0);
        QColor line = on ? UiStyle::fluent::switchOffColor()
                         : (underMouse() ? UiStyle::fluent::descColor()
                                         : UiStyle::fluent::borderColor());
        if (!isEnabled())
            p.setOpacity(0.45);

        p.setPen(QPen(line, 1));
        p.setBrush(fill);
        p.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);

        if (on) {
            const QColor mark(Qt::white);
            QPainterPath path;
            path.moveTo(box.left() + 3.6, box.center().y() + 0.2);
            path.lineTo(box.left() + 6.4, box.bottom() - 3.8);
            path.lineTo(box.right() - 3.2, box.top() + 4.0);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(mark, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(path);
        }

        if (isEnabled())
            p.setOpacity(1.0);
        if (hasFocus() && property("kbFocus").toBool()) {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(UiStyle::fluent::accentColor(), 2));
            p.drawRoundedRect(box.adjusted(-2, -2, 2, 2), 5, 5);
        }
    }

    bool hitButton(const QPoint &pos) const override { return rect().contains(pos); }
};

// ---------------------------------------------------------------------------
// v2 pop-up（2026-11-11 修订）：持续显示互斥值的字段。
// 规格：行内左文右箭头、当前值、选中项有勾 + 中性底、禁用项灰显并把原因写在
// 次行、菜单宽度按最长值扩展（上限 290）、方向键跳过禁用项、Enter 提交、
// Esc 取消并恢复触发器焦点。QComboBox 本身已提供键盘语义与焦点恢复，
// 这里只替换弹出项绘制与几何。
// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// 导航图标：语义 id 交给 AppIcon（图标统一派单 2026-11-18）。
// 历史实现是「不依赖 Qt6::Svg，用 QPainter 画 16px 线性几何图形」；方案 A 落地后
// 那条限制不成立，手绘分支随之删除，只保留语义映射，避免两套真源。
// 颜色仍由调用方给（底板上的白色 / 禁用态半透明），与文字间距保持 9px。
// ---------------------------------------------------------------------------
enum class NavGlyph { Gear, Eye, Image, Dock, Picture, Doc, Cache, Link, Keyboard, Mouse,
                     Bookmark, ContextMenu, Menu, More, Globe, Info };

// 语义 → AppIcon id。顺序沿用历史枚举，避免调用点大改。
inline const char *navGlyphId(NavGlyph glyph)
{
    switch (glyph) {
    case NavGlyph::Gear:        return "settings";        // 一般
    case NavGlyph::Eye:         return "eye";             // 浏览
    case NavGlyph::Image:       return "color";           // 主题与材质：配色/主题
    case NavGlyph::Dock:        return "monitor";         // 底栏与工具栏
    case NavGlyph::Picture:     return "image";           // 画面信息
    case NavGlyph::Doc:         return "sparkle";         // 渲染与画质
    case NavGlyph::Cache:       return "stack";           // 缓存与载入：缓存层
    case NavGlyph::Link:        return "apps";            // Windows 集成
    case NavGlyph::Keyboard:    return "keyboard";        // 键盘
    case NavGlyph::Mouse:       return "cursor";          // 鼠标
    case NavGlyph::Bookmark:    return "bookmark";        // 书签
    case NavGlyph::Menu:        return "text-bullet-list";// 上下文菜单
    case NavGlyph::ContextMenu: return "text-bullet-list";// 查看器右键菜单
    case NavGlyph::More:        return "options";         // 杂项
    case NavGlyph::Globe:       return "language";        // 语言
    case NavGlyph::Info:        return "info";            // 关于
    }
    return "settings";
}

inline void paintNavGlyph(QPainter &p, NavGlyph glyph, const QRect &box, const QColor &color,
                   AppIcon::Style style)
{
    AppIcon::paint(p, QLatin1String(navGlyphId(glyph)), QRectF(box), color, style);
}

// navItem：QSS 负责背景/边框，图标与文字自绘（图标 16px + 间距 9px + 左内边距 11px）
class NavItemButton : public QPushButton
{
public:
    NavItemButton(const QString &text, NavGlyph glyph, QWidget *parent = nullptr,
                  bool muted = false, int categoryIndex = -1)
        : QPushButton(text, parent), m_glyph(glyph), m_muted(muted),
          m_category(categoryIndex)
    {
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QStyleOptionButton opt;
        initStyleOption(&opt);
        const QString label = opt.text;
        opt.text.clear();

        QStylePainter p(this);
        // 整行选中 / 悬停底色由 QSS 的 #navItem:checked / :hover 绘制。
        p.drawControl(QStyle::CE_PushButton, opt);

        // #110 定稿「苹果极简线标」（原型 .ap-stage.nav-pro）：18×18 图标位、
        // 线标本体 15×15、左内缩 9px、图标与文字间距 9px；不画彩色方块底板。
        const int glyphSize = 15;
        const int iconBox = 18;
        const int pad = 9;
        const QRect glyphBox(pad + (iconBox - glyphSize) / 2,
                             (height() - glyphSize) / 2, glyphSize, glyphSize);
        QColor glyphColor = UiStyle::apple::mutedColor();
        if (!isEnabled())
            glyphColor = UiStyle::color(UiStyle::apple::disabled());
        else if (isChecked())
            glyphColor = UiStyle::apple::accentColor();
        p.setRenderHint(QPainter::Antialiasing, true);
        paintNavGlyph(p, m_glyph, glyphBox, glyphColor, AppIcon::Style::Regular);

        QFont f = font();
        if (isChecked())
            f.setWeight(QFont::DemiBold);
        p.setFont(f);
        QColor labelColor = UiStyle::apple::textColor();
        if (!isEnabled())
            labelColor = UiStyle::apple::mutedColor();
        p.setPen(labelColor);
        const int gap = 9;
        const int textX = pad + iconBox + gap;
        int right = width() - 8;
        const int quickCount = property("quickSlotCount").toInt();
        if (quickCount > 0) {
            QFont small = f;
            small.setPixelSize(11);
            small.setWeight(QFont::Medium);
            const QString badgeText = QCoreApplication::translate("SettingsDialog", "%1 格").arg(quickCount);
            const int badgeW = QFontMetrics(small).horizontalAdvance(badgeText) + 10;
            const QRect badge(right - badgeW, (height() - 17) / 2, badgeW, 17);
            p.setPen(Qt::NoPen);
            p.setBrush(UiStyle::apple::hoverColor());
            p.drawRoundedRect(badge, 8, 8);
            p.setFont(small);
            p.setPen(UiStyle::apple::mutedColor());
            p.drawText(badge, Qt::AlignCenter, badgeText);
            right = badge.left() - 6;
            p.setFont(f);
            p.setPen(labelColor);
        }
        const int available = qMax(0, right - textX);
        p.drawText(QRect(textX, 0, available, height()), Qt::AlignVCenter | Qt::AlignLeft,
                   QFontMetrics(f).elidedText(label, Qt::ElideRight, available));
    }

    void enterEvent(QEnterEvent *e) override
    {
        QPushButton::enterEvent(e);
        update();
    }
    void leaveEvent(QEvent *e) override
    {
        QPushButton::leaveEvent(e);
        update();
    }

private:
    NavGlyph m_glyph;
    bool m_muted = false;
    int m_category = -1;
};

// 空热键占位修正：QKeySequenceEdit 内部的 QLineEdit 在构造后才挂上，
// 构造期 findChild 拿不到；在 Polish/Show 时再把占位文案换成中文「未设置」（Muted 色）。
class KeySeqPlaceholderFixer : public QObject
{
public:
    explicit KeySeqPlaceholderFixer(QKeySequenceEdit *edit) : QObject(edit)
    {
        edit->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject *, QEvent *ev) override
    {
        if (ev->type() == QEvent::Polish || ev->type() == QEvent::Show) {
            if (auto *le = static_cast<QKeySequenceEdit *>(parent())->findChild<QLineEdit *>()) {
                apply(le);
                // QKeySequenceEdit::clear()/resetState() 会把占位重置回英文
                // "Press shortcut"；文本重新变空时（含 Esc 清空）补回中文占位。
                if (!m_watchingEmpty) {
                    m_watchingEmpty = true;
                    // 延迟到事件循环：resetState() 里 setText 之后紧接着会写回英文占位，
                    // 必须等它写完再覆盖，否则又被冲掉。编辑结束（焦点离开也走
                    // finishEditing→resetState）同样要补一次。
                    auto *edit = static_cast<QKeySequenceEdit *>(parent());
                    auto reapply = [le]() {
                        QTimer::singleShot(0, le, [le]() {
                            if (le->text().isEmpty())
                                apply(le);
                        });
                    };
                    connect(le, &QLineEdit::textChanged, this, [reapply](const QString &t) {
                        if (t.isEmpty())
                            reapply();
                    });
                    connect(edit, &QKeySequenceEdit::editingFinished, this, reapply);
                }
            }
        }
        return false;
    }
private:
    bool m_watchingEmpty = false;
    static void apply(QLineEdit *le)
    {
        // QKeySequenceEdit 不会替内部编辑框保留完整高度；明确固定到键帽的
        // 26px 外形，避免全局 QLineEdit 最小高度把它压成一条矮槽。
        le->setFixedHeight(26);
        const bool editing = le->parentWidget()
            && le->parentWidget()->property("state").toString()
                   == QLatin1String("editing");
        le->setPlaceholderText(editing
            ? QCoreApplication::translate("SettingsDialog", "按下组合键…")
            : QCoreApplication::translate("SettingsDialog", "未设置"));
        QPalette pal = le->palette();
        pal.setBrush(QPalette::PlaceholderText, UiStyle::muted());
        le->setPalette(pal);
    }
};

// Qt 6.11 的 QKeySequenceEdit 会把 Esc 本身记成键位（只有「全选文本后按 Backspace」
// 才清空），而键盘页提示承诺「Esc 清空」。这里在编辑框上补一个过滤器：焦点在热键
// 编辑框内按 Esc → 清空为「未设置」，不再把 Esc 存成快捷键；其余情况 Esc 仍照常
// 交给对话框（关闭设置）。
class KeySeqEscClearFilter : public QObject
{
public:
    explicit KeySeqEscClearFilter(QKeySequenceEdit *edit) : QObject(edit), m_edit(edit)
    {
        edit->installEventFilter(this);
        hookInner();
        // 内部 QLineEdit 在构造后才由 QKeySequenceEdit 挂上；补一次延迟安装，
        // 否则 Esc 会漏到 QDialog::reject 把整个设置窗口关掉（2026-11-11 实测）。
        QTimer::singleShot(0, this, [this]() { hookInner(); });
    }

protected:
    bool eventFilter(QObject *, QEvent *ev) override
    {
        if (ev->type() == QEvent::Show || ev->type() == QEvent::Polish)
            hookInner();
        if (ev->type() == QEvent::KeyPress) {
            auto *ke = static_cast<QKeyEvent *>(ev);
            if (ke->key() == Qt::Key_Escape && !ke->isAutoRepeat()) {
                m_edit->clear();
                return true;   // 吃掉 Esc：不再向上冒泡关闭对话框
            }
        }
        return false;
    }

private:
    void hookInner()
    {
        if (m_hooked)
            return;
        // 焦点实际落在内部 QLineEdit（QKeySequenceEdit 设了 focusProxy），键事件先到它。
        if (auto *le = m_edit->findChild<QLineEdit *>()) {
            le->installEventFilter(this);
            m_hooked = true;
        }
    }

    QKeySequenceEdit *m_edit;
    bool m_hooked = false;
};

// 键盘页热键框状态（2026-11-09 样板）：把「已设置 / 未设置 / 正在录入」写成动态
// 属性 state，交给 QSS 属性选择器；冲突态由整行 [conflict="true"] 级联，不在这里判。
// 属性变化后必须对容器和内部 QLineEdit 都重新 polish，否则后代选择器不会重算。
class KeySeqStateFilter : public QObject
{
public:
    explicit KeySeqStateFilter(QKeySequenceEdit *edit,
                               std::function<void()> onStateChanged = {})
        : QObject(edit), m_edit(edit), m_onStateChanged(onStateChanged)
    {
        edit->installEventFilter(this);
        if (auto *le = edit->findChild<QLineEdit *>())
            le->installEventFilter(this);
        connect(edit, &QKeySequenceEdit::keySequenceChanged, this,
                [this]() { schedule(); });
        schedule();
    }

    void schedule()
    {
        QTimer::singleShot(0, m_edit, [this]() { refresh(); });
    }

    void refresh()
    {
        const bool editing = m_edit->hasFocus()
            || (m_edit->focusProxy() && m_edit->focusProxy()->hasFocus());
        const QString state = editing ? QStringLiteral("editing")
            : (m_edit->keySequence().isEmpty() ? QStringLiteral("empty")
                                               : QStringLiteral("set"));
        if (m_edit->property("state").toString() != state) {
            m_edit->setProperty("state", state);
            m_edit->style()->unpolish(m_edit);
            m_edit->style()->polish(m_edit);
            if (auto *le = m_edit->findChild<QLineEdit *>()) {
                le->style()->unpolish(le);
                le->style()->polish(le);
            }
            m_edit->update();
        }
        // 录入时把旧值从显示上拿掉，键帽直接写「按下组合键…」（设计图 05）。
        // Qt 内部仍保留原序列：直接点走会走 finishEditing→resetState 恢复旧值，
        // 不会把「没按键就离开」误判成清空。
        if (auto *le = m_edit->findChild<QLineEdit *>()) {
            if (editing && !m_wasEditing && !le->text().isEmpty())
                le->clear();
            const QString want = editing ? tr("按下组合键…")
                : (m_edit->keySequence().isEmpty() ? tr("未设置") : QString());
            if (le->placeholderText() != want)
                le->setPlaceholderText(want);
            QPalette pal = le->palette();
            pal.setBrush(QPalette::PlaceholderText, UiStyle::muted());
            le->setPalette(pal);
            if (!editing && !m_edit->keySequence().isEmpty()) {
                QString shown = m_edit->keySequence().toString(QKeySequence::PortableText);
                shown.replace(QStringLiteral("Ctrl+"), QStringLiteral("Ctrl + "));
                shown.replace(QStringLiteral("Shift+"), QStringLiteral("Shift + "));
                shown.replace(QStringLiteral("Alt+"), QStringLiteral("Alt + "));
                shown.replace(QStringLiteral("Meta+"), QStringLiteral("Meta + "));
                shown.replace(QStringLiteral("Right"), QStringLiteral("→"));
                shown.replace(QStringLiteral("Left"), QStringLiteral("←"));
                if (le->text() != shown)
                    le->setText(shown);
            }
        }
        m_wasEditing = editing;

        // 行内「正在录入」与页首说明都靠这一次回调同步（含焦点进出）。
        if (m_onStateChanged)
            m_onStateChanged();
    }

protected:
    bool eventFilter(QObject *, QEvent *ev) override
    {
        const QEvent::Type t = ev->type();
        if (t == QEvent::FocusIn || t == QEvent::FocusOut
            || t == QEvent::Show || t == QEvent::Polish)
            schedule();
        return false;
    }

private:
    QKeySequenceEdit *m_edit;
    std::function<void()> m_onStateChanged;
    bool m_wasEditing = false;
};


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
