#include "PrintSettings.h"

#include <QPrinter>
#include <QPrinterInfo>
#include <QSettings>

#ifdef Q_OS_WIN
#include <windows.h>
#include <winspool.h>
#endif

namespace PrintSettings {
namespace {

bool online(const QString &name)
{
    const auto info = QPrinterInfo::printerInfo(name);
    if (info.isNull() || info.state() == QPrinter::Error)
        return false;
#ifdef Q_OS_WIN
    // 离线队列往往仍在 availablePrinterNames 中。只探测候选项，不改动队列。
    HANDLE device = nullptr;
    auto nativeName = name.toStdWString();
    if (!OpenPrinterW(nativeName.data(), &device, nullptr))
        return false;
    PRINTER_INFO_6 status{};
    DWORD size = 0;
    const bool known = GetPrinterW(device, 6, reinterpret_cast<LPBYTE>(&status),
                                   sizeof(status), &size);
    ClosePrinter(device);
    if (known && (status.dwStatus & (PRINTER_STATUS_OFFLINE | PRINTER_STATUS_NOT_AVAILABLE
                                     | PRINTER_STATUS_PENDING_DELETION)))
        return false;
#endif
    return true;
}

} // namespace

Device choose(const QString &saved, const QString &systemDefault, const QStringList &available)
{
    if (!saved.isEmpty() && available.contains(saved))
        return {saved, false};
    const QString fallback = available.contains(systemDefault) ? systemDefault : available.value(0);
    return {fallback, !saved.isEmpty()};
}

Device prepare(QPrinter &printer, const QSettings &settings)
{
    const QString saved = lastPrinter(settings);
    const QString preferred = QPrinterInfo::defaultPrinterName();
    auto names = QPrinterInfo::availablePrinterNames();
    while (!names.isEmpty()) {
        const Device device = choose(saved, preferred, names);
        if (online(device.name)) {
            if (printer.printerName() != device.name)
                printer.setPrinterName(device.name);
            if (printer.isValid() && printer.printerName() == device.name)
                return device;
        }
        names.removeAll(device.name);
    }
    // 保留可用的纸面预览，不让无设备的 QPrinter 尝试向默认设备发作业。
    printer.setOutputFormat(QPrinter::PdfFormat);
    return {{}, !saved.isEmpty()};
}

bool grayscale(const QSettings &settings)
{
    return settings.value(QStringLiteral("config/print/grayscale"), false).toBool();
}

QString lastPrinter(const QSettings &settings)
{
    return settings.value(QStringLiteral("config/print/last_printer")).toString();
}

void remember(QSettings &settings, const QString &printerName, bool gray)
{
    if (!printerName.isEmpty())
        settings.setValue(QStringLiteral("config/print/last_printer"), printerName);
    settings.setValue(QStringLiteral("config/print/grayscale"), gray);
    settings.sync();
}

} // namespace PrintSettings
