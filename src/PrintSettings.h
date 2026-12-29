#pragma once

#include <QStringList>

class QPrinter;
class QSettings;

namespace PrintSettings {

struct Device {
    QString name;
    bool fallback = false;
};

// available 仅含可用设备。名称按驱动返回的原文保存，不保存列表序号或系统默认值。
Device choose(const QString &saved, const QString &systemDefault, const QStringList &available);
Device prepare(QPrinter &printer, const QSettings &settings);
bool grayscale(const QSettings &settings);
QString lastPrinter(const QSettings &settings);
void remember(QSettings &settings, const QString &printerName, bool gray);

} // namespace PrintSettings
