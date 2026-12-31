#pragma once

#include "ExtensionInstaller.h"
#include "PanoMetadata.h"

namespace PanoExt {

using ExtPackage::State;
using ExtPackage::Status;

class Manager : public ExtPackage::Installer
{
    Q_OBJECT
public:
    static Manager &instance();
    static QString exePath();
    static QString versionFilePath();

    // 启动组件进程：分参数传递（--image / --heading / --pitch / --fov），
    // 中文与带空格路径不靠引号拼接。失败返回 false 并填 error，调用方保留原图状态。
    bool launch(const QString &imagePath, const Pano::Info &view, QString *error);

private:
    explicit Manager(QObject *parent = nullptr);
    QString message(Message id) const override;
};

} // namespace PanoExt
