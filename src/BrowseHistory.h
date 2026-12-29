#pragma once

#include <QStringList>

// 翻过的图片和滑条跳转仅留在内存。跨会话仍沿用已有的最近打开列表。
class BrowseHistory
{
public:
    void enter(const QString &source, bool transient)
    {
        if (source != m_source || transient != m_transient)
            m_jumps.clear();
        m_source = source;
        m_transient = transient;
    }

    void visit(const QString &path)
    {
        if (!m_transient && !path.isEmpty())
            remember(m_visited, path, 10);
    }

    QStringList recent(const QStringList &opened) const
    {
        auto result = m_visited;
        for (const auto &path : opened) {
            if (result.size() >= 10)
                break;
            if (!path.isEmpty() && !result.contains(path))
                result.append(path);
        }
        return result;
    }

    void jump(const QString &from, const QString &to)
    {
        if (from.isEmpty() || to.isEmpty() || from == to)
            return;
        m_jumps.removeAll(to);
        remember(m_jumps, from, 6);
    }

    const QStringList &jumps() const { return m_jumps; }
    void clear()
    {
        m_visited.clear();
        m_jumps.clear();
    }

private:
    static void remember(QStringList &paths, const QString &path, int limit)
    {
        paths.removeAll(path);
        paths.prepend(path);
        if (paths.size() > limit)
            paths.removeLast();
    }

    QString m_source;
    QStringList m_visited;
    QStringList m_jumps;
    bool m_transient = false;
};
