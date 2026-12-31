#pragma once

#include "ExtensionInstaller.h"

namespace LivePhotoExt {

using ExtPackage::State;
using ExtPackage::Status;

class Manager : public ExtPackage::Installer
{
    Q_OBJECT
public:
    static Manager &instance();
    static QString exePath();
    static QString versionFilePath();

private:
    explicit Manager(QObject *parent = nullptr);
    QString message(Message id) const override;
};

} // namespace LivePhotoExt
