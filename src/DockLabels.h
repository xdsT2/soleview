#pragma once

#include "DockLayout.h"

#include <QCoreApplication>

// 预览条、选中栏、拖动浮标和可用按钮共用编辑名称。
inline QString dockKeyLabel(const QString &key)
{
    using namespace DockLayout;
    if (key == QLatin1String(Key::Open))         return QCoreApplication::translate("SettingsDialog", "打开");
    if (key == QLatin1String(Key::Overview))     return QCoreApplication::translate("SettingsDialog", "图片总览");
    if (key == QLatin1String(Key::List))         return QCoreApplication::translate("SettingsDialog", "缩略图栏");
    if (key == QLatin1String(Key::ZoomOut))      return QCoreApplication::translate("SettingsDialog", "缩小");
    if (key == QLatin1String(Key::ZoomValue))    return QCoreApplication::translate("SettingsDialog", "适合 / 100%");
    if (key == QLatin1String(Key::ZoomIn))       return QCoreApplication::translate("SettingsDialog", "放大");
    if (key == QLatin1String(Key::Rotate))       return QCoreApplication::translate("SettingsDialog", "向左旋转");
    if (key == QLatin1String(Key::RotateRight))  return QCoreApplication::translate("SettingsDialog", "向右旋转");
    if (key == QLatin1String(Key::SaveLossless)) return QCoreApplication::translate("SettingsDialog", "无损保存");
    if (key == QLatin1String(Key::Fullscreen))   return QCoreApplication::translate("SettingsDialog", "全屏");
    if (key == QLatin1String(Key::Delete))       return QCoreApplication::translate("SettingsDialog", "删除");
    if (key == QLatin1String(Key::Copy))         return QCoreApplication::translate("SettingsDialog", "复制图片");
    if (key == QLatin1String(Key::SaveAs))       return QCoreApplication::translate("SettingsDialog", "另存为");
    if (key == QLatin1String(Key::Print))        return QCoreApplication::translate("SettingsDialog", "打印");
    if (key == QLatin1String(Key::Info))         return QCoreApplication::translate("SettingsDialog", "图片信息");
    if (key == QLatin1String(Key::Reveal))       return QCoreApplication::translate("SettingsDialog", "定位文件");
    if (key == QLatin1String(Key::Resize))       return QCoreApplication::translate("SettingsDialog", "调整大小");
    if (key == QLatin1String(Key::Pin))          return QCoreApplication::translate("SettingsDialog", "窗口置顶");
    if (key == QLatin1String(Key::Borderless))   return QCoreApplication::translate("SettingsDialog", "无边框查看");
    if (key == QLatin1String(Key::Bookmark))     return QCoreApplication::translate("SettingsDialog", "添加书签");
    if (key == QLatin1String(Key::OpenWith))     return QCoreApplication::translate("SettingsDialog", "用图像编辑器打开");
    if (key == QLatin1String(Key::Separator))    return QCoreApplication::translate("SettingsDialog", "分隔线");
    if (key == QLatin1String(Key::Pager))        return QCoreApplication::translate("SettingsDialog", "翻页与进度");
    if (key == QLatin1String(Key::Lock))         return QCoreApplication::translate("SettingsDialog", "底栏锁");
    return key;
}
