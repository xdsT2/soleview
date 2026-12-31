#pragma once

#include "AppIcon.h"
#include "UiStyle.h"

#include <QCoreApplication>
#include <QEnterEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QPushButton>
#include <QStyleOptionButton>
#include <QStylePainter>

// 设置导航的图标映射、选中态和文字布局。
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

// 导航栏尺寸只在此定义，紧凑模式和普通模式共用。
class NavItemButton : public QPushButton
{
public:
    static constexpr int RailWidth = 232;
    static constexpr int RowHeight = 32;
    static constexpr int RowSpacing = 1;
    static constexpr int GroupSpacing = 10;

    NavItemButton(const QString &text, NavGlyph glyph, QWidget *parent)
        : QPushButton(text, parent), m_glyph(glyph)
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
        const auto shown = QFontMetrics(f).elidedText(label, Qt::ElideRight, available);
        m_elided = shown != label;
        p.drawText(QRect(textX, 0, available, height()), Qt::AlignVCenter | Qt::AlignLeft, shown);
    }

    void enterEvent(QEnterEvent *e) override
    {
        setToolTip(m_elided ? text() : QString());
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
    bool m_elided = false;
};
