#pragma once

#include <QFileInfo>
#include <QHash>
#include <QStringList>

// 总览与胶片栏共用角标规则。宿主提供的文字优先，缺省时只按后缀推断 PSD / HDR。
class ThumbnailBadges
{
public:
    void clear() { m_values.clear(); }

    bool set(int index, const QString &text)
    {
        if (index < 0)
            return false;
        const QString clean = text.trimmed();
        if (clean.isEmpty())
            return m_values.remove(index) > 0;
        if (m_values.value(index) == clean)
            return false;
        m_values.insert(index, clean);
        return true;
    }

    bool replace(const QHash<int, QString> &badges)
    {
        if (m_values == badges)
            return false;
        m_values = badges;
        return true;
    }

    QString textFor(const QStringList &files, int index) const
    {
        if (index < 0 || index >= files.size())
            return {};
        const QString label = m_values.value(index).trimmed();
        if (!label.isEmpty())
            return label;
        const QString suffix = QFileInfo(files.at(index)).suffix().toLower();
        if (suffix == QLatin1String("psd") || suffix == QLatin1String("psb"))
            return QStringLiteral("PSD");
        if (suffix == QLatin1String("exr") || suffix == QLatin1String("hdr"))
            return QStringLiteral("HDR");
        return {};
    }

private:
    QHash<int, QString> m_values;
};
