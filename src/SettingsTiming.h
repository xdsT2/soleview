#pragma once

#include <QByteArray>
#include <QElapsedTimer>

#include <cstdio>

namespace SettingsTiming {

// 设置窗构建分段计时（验收探针）：SOLEVIEW_SETTINGS_PROBE=<path>（兼容 QUIKVIEW_SETTINGS_PROBE）时
// 每次构建追加一行 "stage,ms"。未设置环境变量时每个打点只做一次静态判断，零开销。
inline QElapsedTimer &clock()
{
    static QElapsedTimer t;
    static bool started = false;
    if (!started) {
        t.start();
        started = true;
    }
    return t;
}

inline void mark(const char *stage, qint64 us)
{
    static const QByteArray probePath = []() {
        QByteArray p = qgetenv("SOLEVIEW_SETTINGS_PROBE");
        return p.isEmpty() ? qgetenv("QUIKVIEW_SETTINGS_PROBE") : p;
    }();
    if (probePath.isEmpty())
        return;
    if (FILE *f = std::fopen(probePath.constData(), "a")) {
        std::fprintf(f, "%s,%.1f\n", stage, us / 1000.0);
        std::fclose(f);
    }
}

} // namespace SettingsTiming
