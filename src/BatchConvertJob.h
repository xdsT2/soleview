#pragma once

#include <QImage>
#include <QSize>
#include <QString>

// 预览和导出只接收值对象。工作线程不接触对话框、配置或当前选择。
namespace BatchConvert {

struct Options
{
    int rotation = 0;          // 原方向、逆时针 90°、顺时针 90°、180°、按 EXIF
    QSize bounds{0, 0};        // 0 为未指定；两边均为 0 时各自保留原尺寸
    bool keepRatio = true;
    QString extension;
    int quality = -1;
    QString directory;         // 留空仅代表明确选择了「原文件夹」
    QString prefix;
};

struct Preview
{
    QImage image;
    QSize original;
};

enum class Error { None, Read, Size, Transform, Folder, Write, NameConflict };
struct Result
{
    QString path;
    Error error;
};

Preview preview(const QString &path, bool autoRotate);
QImage rotated(const QImage &image, int rotation);
QSize outputSize(QSize oriented, const Options &options);
QString outputName(const QString &source, const Options &options);
Result convert(const QString &source, const Options &options);

} // namespace BatchConvert
