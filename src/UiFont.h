#pragma once

#include <QFont>
#include <QFontInfo>
#include <QString>
#include <QStringList>

// ---------------------------------------------------------------------------
// 界面字体族栈（#57）。
//
// 背景：Chrome（工具栏 / 状态行 / 空状态 / 消息条）原来只写 QFont("Segoe UI")。
// Segoe UI 不含 CJK，「具」「信」这类字全交给系统字体回退，回退结果随系统区域
// 走——日文 Windows 上就取到日文字形（「具」下部是否相连、「信」右上是点还是
// 横）。菜单 / 设置页用的是 "Microsoft YaHei UI"，所以只有铬件错形。
//
// 口径：按界面语言显式点名 CJK 字体，与 UiStyle::font 的族名对齐；第二顺位放
// Segoe UI，保证拉丁字母与数字仍是 Windows 11 的默认观感（该字体族缺字时由
// 后面的族兜住）。
// ---------------------------------------------------------------------------
namespace UiFont {

// uiLanguageCode：LanguageRuntime::Manager::effectiveCode()（zh_CN / zh_TW / ja_JP / en_US …）
inline QStringList familiesFor(const QString &uiLanguageCode)
{
    if (uiLanguageCode == QLatin1String("zh_CN")) {
        return {QStringLiteral("Microsoft YaHei UI"), QStringLiteral("Segoe UI")};
    }
    if (uiLanguageCode == QLatin1String("zh_TW")) {
        return {QStringLiteral("Microsoft JhengHei UI"), QStringLiteral("Segoe UI")};
    }
    if (uiLanguageCode == QLatin1String("ja_JP")) {
        // 日文界面保持日文字形：Yu Gothic UI 是 Windows 10+ 的日文 UI 字体。
        return {QStringLiteral("Yu Gothic UI"), QStringLiteral("Segoe UI")};
    }
    // en / 其它语种：原行为不变，只留 Segoe UI。
    return {QStringLiteral("Segoe UI")};
}

inline QFont font(int pixelSize, QFont::Weight weight, const QString &uiLanguageCode)
{
    const QStringList families = familiesFor(uiLanguageCode);
    QFont f;
    f.setPixelSize(pixelSize);
    f.setWeight(weight);
#ifdef Q_OS_WIN
    // Windows 的首次多族匹配会枚举大量备用字体，阻塞缩放浮标和顶栏的首次度量。
    // 主字体能直接匹配时只指定这一族，仍让 Qt 为缺失字符选字。系统缺字库或
    // 返回了其它字体时保留完整候选顺序，不能改用系统默认 CJK 字形代替指定语言。
    if (families.size() > 1) {
        f.setFamily(families.first());
        if (QFontInfo(f).family().compare(families.first(), Qt::CaseInsensitive) == 0)
            return f;
    }
#endif
    f.setFamilies(families);
    return f;
}

} // namespace UiFont
