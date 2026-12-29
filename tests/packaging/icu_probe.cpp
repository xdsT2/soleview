// 输出可逐字节比较的 Qt 行为样本。两次运行分别从进程目录加载原始与精简的数据。
#include <QCollator>
#include <QCoreApplication>
#include <QFileInfo>
#include <QLocale>
#include <QStringConverter>
#include <QTimeZone>

#include <windows.h>
#include <algorithm>
#include <cstdio>

using namespace Qt::StringLiterals;

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 2)
        return 1;
    const QString name = app.arguments().at(1);
    HMODULE loaded = GetModuleHandleW(reinterpret_cast<LPCWSTR>(name.utf16()));
    wchar_t path[32768]{};
    if (!loaded || !GetModuleFileNameW(loaded, path, 32768)
        || QFileInfo(QString::fromWCharArray(path)) != QFileInfo(app.applicationDirPath() + "/" + name))
        return 2;

    const auto print = [](const QString &s) { std::puts(s.toUtf8().toHex().constData()); };
    const QStringList files{u"图10.jpg"_s, u"图2.jpg"_s, u"重庆.png"_s, u"重阳.png"_s,
        u"〇日.heic"_s, u"日本語.jpg"_s, u"가.jpg"_s, u"ß.tif"_s, u"İ.webp"_s,
        u"ё.exr"_s, u"Άλφα.hdr"_s, u"مجلد.avif"_s, u"🖼️.png"_s, u"แม่.jpg"_s};
    const QList<QByteArray> zones{"Asia/Shanghai", "America/New_York", "Europe/Paris", "Australia/Sydney"};
    for (const auto *locale : {"zh_CN", "zh_TW", "en_US", "de_DE", "es_ES", "fr_FR", "ja_JP",
                               "ko_KR", "ru_RU", "tr_TR", "ar_EG", "th_TH", "pl_PL", "el_GR"}) {
        const QLocale lang(locale);
        QCollator collator(lang);
        collator.setNumericMode(true);
        collator.setCaseSensitivity(Qt::CaseInsensitive);
        if (collator.compare(files[0], files[1]) <= 0)
            return 3;
        QStringList sorted = files;
        std::stable_sort(sorted.begin(), sorted.end(), collator);
        print(sorted.join(u'|'));
        print(lang.toLower(lang.toUpper(files.join(u'|'))));
        for (const QByteArray &id : zones) {
            const QTimeZone zone(id);
            if (!zone.isValid())
                return 4;
            print(zone.displayName(QTimeZone::StandardTime, QTimeZone::LongName, lang));
            print(zone.displayName(QTimeZone::DaylightTime, QTimeZone::LongName, lang));
        }
    }
    const auto roundTrip = [&print](const char *codec, const QString &s) {
        QStringEncoder write(codec);
        QStringDecoder read(codec);
        if (!write.isValid() || !read.isValid())
            return false;
        const QByteArray bytes = write(s);
        const QString result = read(bytes);
        print(result);
        return result == s && !write.hasError() && !read.hasError();
    };
    return roundTrip("GB18030", u"图像与相册"_s) && roundTrip("Big5", u"繁體中文"_s)
        && roundTrip("Shift_JIS", u"日本語"_s) && roundTrip("windows-1251", u"Фото"_s)
        && roundTrip("windows-1252", u"Größe"_s) ? 0 : 5;
}
