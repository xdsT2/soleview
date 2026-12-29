#pragma once

#include <QString>
#include <utility>

// #120 目录索引始终跟随输入。解码跟不上时最多留下一个同方向的目标，
// 既不饿死正在解的画面，也不在松键后按队列回放。
class RepeatNavigation
{
public:
    struct Target {
        QString path;
        int direction = 0;
    };

    // 每次真正发起加载都调用。0 包括单击、拖动、开图等非长按操作。
    void begin(int direction)
    {
        m_waitingDirection = direction;
        m_next = {};
    }

    bool defer(const QString &path, int direction)
    {
        if (!direction || m_waitingDirection != direction)
            return false;
        m_next = {path, direction};
        return true;
    }

    bool waiting() const { return m_waitingDirection != 0; }
    bool hasNext() const { return !m_next.path.isEmpty(); }
    void arrived() { m_waitingDirection = 0; }
    Target takeNext() { return std::exchange(m_next, {}); }

private:
    int m_waitingDirection = 0;
    Target m_next;
};
