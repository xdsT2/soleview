// 设置页「Windows 集成」实现与 Shell 注册探针（从 SettingsDialog.cpp 原样搬出）。

#include "SettingsDialog.h"
#include "Config.h"
#include "DirectoryLoader.h"
#include "PillToggle.h"
#include "SettingsDialogWidgets.h"
#include "UiStyle.h"
#include "sole_config_keys.h"

#include <QCoreApplication>
#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QStyle>
#include <QVersionNumber>

#ifdef Q_OS_WIN
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#  include <shellapi.h>
#endif

// 右键命令处理器与 WebP/PSD/PSB 缩略图分开检查；核对 InprocServer32 的完整
// DLL 路径（不再只比文件名），区分 未安装 / 未注册 / 指向其他安装 / 当前
// 安装已注册。右键命令核对 64 与 32 位两个视图（安装器把 solethumb-<ver>.dll
// 写 64 位视图、solethumb32-<ver>.dll 写 WOW6432Node；兼容旧版 quikthumb*.dll）。
// ---------------------------------------------------------------------------
// 壳扩展 DLL 定位。0.5.4 起安装的是带版本号的文件名（64 位 solethumb-<ver>.dll、
// 32 位 solethumb32-<ver>.dll，兼容旧版 quikthumb*.dll）：升级换新文件名，旧文件
// 即使被资源管理器占用删不掉也会留在目录里，所以同目录可能同时存在多个版本 ——
// 按版本号取最高的一份。只有一份带版本号的都没有时，才回退到无版本号 DLL。
// ---------------------------------------------------------------------------
// 壳扩展注册探测（2026-11-13 修订，上下文菜单派单 §3）：
// 右键命令处理器与 WebP/PSD/PSB 缩略图分开检查；核对 InprocServer32 记录的
// DLL 路径（不再只比文件名），区分未安装 / 未注册 / 指向旧目录 / 当前安装已注册。
// 右键命令核对 64 与 32 位两个视图（安装器把 solethumb-<ver>.dll 写 64 位视图、
// solethumb32-<ver>.dll 写 WOW6432Node；兼容旧版 quikthumb*.dll）。
// ---------------------------------------------------------------------------
QString qvShellDllInDir(const QString &appDir, bool is32)
{
    const QStringList prefixes = is32
        ? QStringList{ QStringLiteral("solethumb32-"), QStringLiteral("quikthumb32-") }
        : QStringList{ QStringLiteral("solethumb-"), QStringLiteral("quikthumb-") };
    QString bestName;
    QVersionNumber bestVer;
    const QFileInfoList entries = QDir(appDir).entryInfoList(QDir::Files);
    for (const QFileInfo &fi : entries) {
        const QString name = fi.fileName();
        if (!name.endsWith(QStringLiteral(".dll"), Qt::CaseInsensitive))
            continue;
        for (const QString &prefix : prefixes) {
            if (!name.startsWith(prefix, Qt::CaseInsensitive))
                continue;
            const QVersionNumber ver = QVersionNumber::fromString(
                name.mid(prefix.size(), name.size() - prefix.size() - 4));
            if (ver.isNull())
                continue;
            const bool isNew = prefix.startsWith(QStringLiteral("solethumb"));
            const bool bestIsNew = bestName.startsWith(QStringLiteral("solethumb"), Qt::CaseInsensitive);
            const int cmp = QVersionNumber::compare(ver, bestVer);
            if (bestName.isEmpty() || cmp > 0 || (cmp == 0 && isNew && !bestIsNew)) {
                bestName = name;
                bestVer = ver;
            }
            break;
        }
    }
    if (!bestName.isEmpty())
        return appDir + QLatin1Char('/') + bestName;
    const QStringList legacys = is32
        ? QStringList{ appDir + QStringLiteral("/solethumb32.dll"), appDir + QStringLiteral("/quikthumb32.dll") }
        : QStringList{ appDir + QStringLiteral("/solethumb.dll"), appDir + QStringLiteral("/quikthumb.dll") };
    for (const QString &legacy : legacys) {
        if (QFileInfo::exists(legacy))
            return legacy;
    }
    return QString();
}

bool shellExtDllPresent()
{
    const QString appDir = QCoreApplication::applicationDirPath();
    return !qvShellDllInDir(appDir, false).isEmpty()
        || !qvShellDllInDir(appDir, true).isEmpty();
}

namespace {

enum ShellRegState {
    ShellNotInstalled,   // 本机没有可用的注册记录，本安装也没有壳扩展文件
    ShellNotRegistered,  // 本安装带壳扩展文件，但注册表没有指向它的记录
    ShellOtherInstall,   // 注册表指向另一处安装的 solethumb*.dll / quikthumb*.dll
    ShellRegistered      // 注册表指向本安装的 DLL（当前安装已注册）
};

struct ShellComponent {
    ShellRegState state = ShellNotInstalled;
    int menuFormats = 0;    // 资源管理器可按扩展名解析的绑定数
    QString boundPath;   // 注册表当前指向的 DLL（「指向其他安装」详情展示用）
};

// 右键菜单 Handler 的注册位置。0.5.4 起逐扩展名一份；与 shell-ext/src/module.cpp
// 的 kSupportedExts 保持一致（菜单本来就只在这些格式上出现）。
const char *const kShellMenuExts[] = {".png", ".jpg",  ".jpeg", ".bmp", ".gif",
                                      ".webp", ".tif", ".tiff", ".psd", ".psb"};

// 归一化路径比较（分隔符与大小写不敏感）
bool qvSamePath(const QString &a, const QString &b)
{
    const QString na = QDir::fromNativeSeparators(a).trimmed();
    const QString nb = QDir::fromNativeSeparators(b).trimmed();
    return !na.isEmpty() && na.compare(nb, Qt::CaseInsensitive) == 0;
}

// 读注册表键的默认值。keyPath 形如
// HKEY_LOCAL_MACHINE\Software\Classes\...\InprocServer32；32 位视图用
// 字面 WOW6432Node 路径（64 位进程直接可读）。先查 HKLM 再查 HKCU
//（regsvr32 /i 按用户注册时写 HKCU）。
QString qvRegDefault(const QString &keyPath)
{
    const QString roots[] = {
        QStringLiteral("HKEY_LOCAL_MACHINE"),
        QStringLiteral("HKEY_CURRENT_USER"),
    };
    for (const QString &root : roots) {
        QSettings reg(root + QLatin1Char('\\') + keyPath,
                      QSettings::NativeFormat);
        const QString v = reg.value(QStringLiteral(".")).toString();
        if (!v.isEmpty())
            return v;
    }
    return QString();
}

// 只读 HKEY_CURRENT_USER 下的默认值：Explorer 取缩略图时按用户注册优先，
// 「被别家占用」必须按 HKCU 判断，不能只看 HKLM 写的是谁。
QString qvRegDefaultUser(const QString &keyPath)
{
    QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\") + keyPath,
                  QSettings::NativeFormat);
    return reg.value(QStringLiteral(".")).toString();
}

// 由「注册表指向的 DLL 路径 + 本安装 DLL 是否在」推导四态。
// appDir 用来识别「指向本安装目录里的另一份 solethumb*.dll / quikthumb*.dll」——
// 那是同一套安装的旧版本号文件（升级后才换成当前版本），仍算本安装已注册，不能误报。
ShellRegState qvStateFromPath(const QString &bound, const QString &ourDll,
                              const QString &appDir, bool dllFilePresent)
{
    if (bound.isEmpty())
        return dllFilePresent ? ShellNotRegistered : ShellNotInstalled;
    if (qvSamePath(bound, ourDll))
        return ShellRegistered;
    const bool isOurDllName = bound.contains(QStringLiteral("solethumb"), Qt::CaseInsensitive)
                              || bound.contains(QStringLiteral("quikthumb"), Qt::CaseInsensitive);
    if (isOurDllName && !QFileInfo::exists(bound))
        return dllFilePresent ? ShellNotRegistered : ShellNotInstalled;
    if (isOurDllName
        && qvSamePath(QFileInfo(QDir::fromNativeSeparators(bound)).absolutePath(),
                      appDir))
        return ShellRegistered;
    if (isOurDllName)
        return ShellOtherInstall;
    return dllFilePresent ? ShellNotRegistered : ShellNotInstalled;
}

} // namespace

// 右键命令处理器注册态：handler 键 + 64/32 位 CLSID 的 InprocServer32 全部
// 指向本安装才算「已注册」；任一指向别处即为「指向其他安装」；位数不全为
// 「部分注册」。partial 返回 true 时 state 是 Registered 但位数不全。
static ShellComponent probeShellMenu()
{
    ShellComponent out;
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString dll64 = qvShellDllInDir(appDir, false);
    const QString dll32 = qvShellDllInDir(appDir, true);

    // 按 Explorer 实际可见的合并视图检查。旧版直接写入 .ext 的
    // ContextMenuHandlers 在存在其他默认 ProgID 时可能完全不可见。
    const auto classesDefault = [](const QString &key) -> QString {
#ifdef Q_OS_WIN
        wchar_t value[64] = {};
        DWORD bytes = sizeof(value);
        if (RegGetValueW(HKEY_CLASSES_ROOT, key.toStdWString().c_str(), nullptr, RRF_RT_REG_SZ,
                         nullptr, value, &bytes) == ERROR_SUCCESS)
            return QString::fromWCharArray(value);
#else
        Q_UNUSED(key);
#endif
        return {};
    };
    const auto hasHandler = [&](const QString &fileClass, const QString &name) {
        return classesDefault(fileClass + QStringLiteral("\\shellex\\ContextMenuHandlers\\") + name)
            .compare(QStringLiteral("{C9FFAFAD-7C1C-4CCC-A37C-A075ED1F27AF}"),
                     Qt::CaseInsensitive) == 0;
    };
    bool legacy = false;
    for (const char *ext : kShellMenuExts) {
        const QString suffix = QLatin1String(ext);
        if (hasHandler(QStringLiteral("SystemFileAssociations\\") + suffix,
                       QStringLiteral("SoleView")))
            ++out.menuFormats;
        else if (!legacy)
            legacy = hasHandler(suffix, QStringLiteral("SoleView"))
                     || hasHandler(suffix, QStringLiteral("QuikView"));
    }
    const bool handlerBound = out.menuFormats > 0 || legacy
        || hasHandler(QStringLiteral("*"), QStringLiteral("SoleView"))
        || hasHandler(QStringLiteral("*"), QStringLiteral("QuikView"));
    const QString clsid64 = classesDefault(QStringLiteral(
        "CLSID\\{C9FFAFAD-7C1C-4CCC-A37C-A075ED1F27AF}\\InprocServer32"));
    const QString clsid32 = classesDefault(QStringLiteral(
        "WOW6432Node\\CLSID\\{C9FFAFAD-7C1C-4CCC-A37C-A075ED1F27AF}\\InprocServer32"));

    const ShellRegState s64 =
        (handlerBound ? qvStateFromPath(clsid64, dll64, appDir, !dll64.isEmpty())
                      : (dll64.isEmpty() ? ShellNotInstalled : ShellNotRegistered));
    const ShellRegState s32 =
        (handlerBound ? qvStateFromPath(clsid32, dll32, appDir, !dll32.isEmpty())
                      : (dll32.isEmpty() ? ShellNotInstalled : ShellNotRegistered));

    // 综合位数：任一指向别处 → 其他安装；两者都已注册 → 已注册（位数全）；
    // 只有一边 → 部分注册（state=Registered + partial 标记由位数比较得出）
    if (s64 == ShellOtherInstall || s32 == ShellOtherInstall) {
        out.state = ShellOtherInstall;
        out.boundPath = s64 == ShellOtherInstall ? clsid64 : clsid32;
        return out;
    }
    const bool ok64 = s64 == ShellRegistered;
    const bool ok32 = s32 == ShellRegistered;
    if (ok64 && ok32) {
        out.state = ShellRegistered;
        out.boundPath = QStringLiteral("64+32");
    } else if (ok64 || ok32) {
        out.state = ShellRegistered;   // 部分注册：boundPath 记录已绑定位数
        out.boundPath = ok64 ? QStringLiteral("64") : QStringLiteral("32");
    } else {
        out.state = (dll64.isEmpty() && dll32.isEmpty()) ? ShellNotInstalled
                                                         : ShellNotRegistered;
    }
    return out;
}

// 文件缩略图注册态（.ext\ShellEx\{类别} → 缩略图 CLSID → 本安装 DLL）
// 被别家缩略图处理器占住时统一报 ShellOtherInstall + 占用方 CLSID：
// 产品语义是「检测到被别人占用就提示、不接管」，所以不覆盖、只如实展示。
static ShellComponent probeShellThumb(const QString &ext)
{
    ShellComponent out;
    const QString appDir = QCoreApplication::applicationDirPath();
    const QString dll64 = qvShellDllInDir(appDir, false);
    const QString ourClsid =
        QStringLiteral("{D8A1C4E2-7B35-4F69-92A4-5C6D7E8F1A2B}");
    const QString extKey = QStringLiteral(
        "Software\\Classes\\%1\\ShellEx\\{e357fccd-a995-4576-b01f-234630154e96}")
                               .arg(ext);

    // 用户级优先：HKCU 写着别家 CLSID 时 Explorer 用的是对方的缩略图，
    // 这时哪怕 HKLM 写着本产品也不能报「已注册」。
    const QString userBound = qvRegDefaultUser(extKey);
    if (!userBound.isEmpty()
        && userBound.compare(ourClsid, Qt::CaseInsensitive) != 0) {
        out.state = ShellOtherInstall;
        out.boundPath = userBound;
        return out;
    }

    const QString bound = qvRegDefault(extKey);
    const bool boundToUs = bound.compare(ourClsid, Qt::CaseInsensitive) == 0;
    if (!bound.isEmpty() && !boundToUs && bound.startsWith(QLatin1Char('{'))) {
        // HKLM 上是别家处理器的 CLSID（不是 DLL 路径）：同样是「被占用」
        out.state = ShellOtherInstall;
        out.boundPath = bound;
        return out;
    }
    const QString clsid = boundToUs
        ? qvRegDefault(QStringLiteral(
            "Software\\Classes\\CLSID\\{D8A1C4E2-7B35-4F69-92A4-5C6D7E8F1A2B}\\InprocServer32"))
        : bound;
    out.state = qvStateFromPath(clsid, dll64, appDir, !dll64.isEmpty());
    out.boundPath = clsid;
    return out;
}

void SettingsDialog::buildWindowsPage(QWidget *page)
{
    // 九页重组（2026-11-21）：Windows 默认应用 + 资源管理器右键菜单（注册状态 /
    // 开关 / 缩略图）+ 可展开的支持格式。本页只处理「Windows 侧的集成」。
    // 查看器自己的右键菜单在「查看器右键菜单」页，两套菜单不混。

    // —— Windows 默认应用（原「格式关联」页）——
    QWidget *secWin = beginSection(page, tr("Windows 默认应用"));
    auto *btnDefault = addButton(nullptr, tr("打开默认应用…"));
    auto partsDefault = addSettingRow(secWin, tr("在 Windows 中设置文件关联"),
                                      tr("打开系统设置，再按扩展名选择默认应用"));
    partsDefault.controls->addWidget(btnDefault, 0, Qt::AlignVCenter);
    connect(btnDefault, &QPushButton::clicked, this, [this]() {
        const HINSTANCE r = ShellExecuteW(nullptr, L"open",
                                          L"ms-settings:defaultapps?registeredAppMachine=SoleView",
                                          nullptr, nullptr, SW_SHOWNORMAL);
        if (reinterpret_cast<INT_PTR>(r) <= 32) {
            QMessageBox::warning(this, tr("格式关联"),
                                 tr("无法打开 Windows 默认应用，请从 Windows 设置手动打开。"));
        }
    });
    addHint(secWin, tr("默认打开方式由 Windows 管理，SoleView 不能直接改写；"
                       "找不到 SoleView 时先运行安装包注册。"));

    // —— 资源管理器右键菜单（注册状态 / 开关 / 缩略图三段）——
    // 原页首的「资源管理器集成」空壳分组已删：它只留标题、没有任何行。
    // 上下文菜单派单（2026-11-13）：注册探测四态 + 把设置页接到真实右键行为。
    // 偏好写 config/ctxmenu/*（与壳扩展读同一份按用户 config.ini），下次右键
    // 弹出时生效；写入失败显示原因并恢复实际值。
    auto addStatusRow = [this](QWidget *section, const QString &label, const QString &visible,
                               const QString &state, const char *color, const QString &tip) {
        SettingRowParts parts = addSettingRow(section, label, visible);
        // #110：状态列改 ● 圆点徽标（原型 .ap-status），颜色沿用注册探测结论。
        const char *kind = qstrcmp(color, UiStyle::fluent::statusOk()) == 0 ? "ok"
                         : qstrcmp(color, UiStyle::fluent::statusWarn()) == 0 ? "warn"
                         : qstrcmp(color, UiStyle::fluent::error()) == 0    ? "danger"
                                                                            : "muted";
        auto *value = makeAppleStatusPill(state, kind, parts.row);
        value->setObjectName(QStringLiteral("rowTag"));
        value->setWordWrap(false);
        const QString hover = tip.isEmpty() ? (visible.isEmpty() ? state : visible) : tip;
        value->setToolTip(hover);
        parts.row->setToolTip(hover);
        parts.controls->addWidget(value, 0, Qt::AlignVCenter);
    };

    // —— 注册探测：右键命令（64+32 位）与 WebP/PSD/PSB/SVG 缩略图分开 ——
    const ShellComponent menu = probeShellMenu();
    const ShellComponent thumbWebp = probeShellThumb(QStringLiteral(".webp"));
    const ShellComponent thumbPsd = probeShellThumb(QStringLiteral(".psd"));
    const ShellComponent thumbPsb = probeShellThumb(QStringLiteral(".psb"));
    // SVG 只做缩略图（主程序打不开 SVG、不注册右键菜单），单独探测一行
    const ShellComponent thumbSvg = probeShellThumb(QStringLiteral(".svg"));

    // boundPath 是带大括号的 CLSID ⇒ 占用方是别家缩略图处理器：用户级（HKCU）
    // 优先，本产品「检测到被占用就不接管」，所以不覆盖、只提示。
    // 是文件路径 ⇒ 本产品的另一个安装目录，沿用原来的「指向其他安装」。
    auto isForeignHandler = [](const ShellComponent &c) {
        return c.state == ShellOtherInstall
               && c.boundPath.startsWith(QLatin1Char('{'));
    };

    auto stateView = [](ShellRegState s, bool partial32) -> QPair<QString, const char *> {
        switch (s) {
        case ShellRegistered:
            return { partial32 ? QCoreApplication::translate("SettingsDialog", "已注册（仅 64 位，32 位视图未绑定）")
                               : QCoreApplication::translate("SettingsDialog", "当前安装已注册"),
                     partial32 ? UiStyle::fluent::statusWarn() : UiStyle::fluent::statusOk() };
        case ShellOtherInstall:
            return { QCoreApplication::translate("SettingsDialog", "指向其他安装"),
                     UiStyle::fluent::statusWarn() };
        case ShellNotRegistered:
            return { QCoreApplication::translate("SettingsDialog", "未注册"),
                     UiStyle::fluent::desc() };
        case ShellNotInstalled:
        default:
            return { QCoreApplication::translate("SettingsDialog", "未安装"),
                     UiStyle::fluent::desc() };
        }
    };

    QWidget *sec = beginSection(page, tr("壳扩展注册状态"));
    // 缩略图行统一构造：被别家处理器占住时文案换成「已被其他程序占用
    // （不接管）」+「占用方：CLSID」，与「指向本产品另一个安装」区分开。
    auto addThumbRow = [&](const QString &label, const ShellComponent &c,
                           const QString &tip) {
        auto view = stateView(c.state, false);
        const bool foreign = isForeignHandler(c);
        addStatusRow(sec, label,
                     foreign ? tr("占用方：%1").arg(c.boundPath)
                             : (c.state == ShellOtherInstall
                                    ? tr("当前指向：%1").arg(c.boundPath)
                                    : QString()),
                     foreign ? tr("已被其他程序占用（不接管）") : view.first,
                     foreign ? UiStyle::fluent::statusWarn() : view.second, tip);
    };
    {
        const bool partial64 = menu.state == ShellRegistered
                               && menu.boundPath == QStringLiteral("64");
        auto view = stateView(menu.state, partial64);
        if (menu.state == ShellRegistered) {
            if (menu.menuFormats == 0)
                view = { tr("旧版注册，需更新"), UiStyle::fluent::statusWarn() };
            else if (menu.menuFormats < int(std::size(kShellMenuExts)))
                view = { tr("部分格式已注册"), UiStyle::fluent::statusWarn() };
            else if (menu.boundPath == QStringLiteral("32"))
                view = { tr("仅注册了 32 位扩展"), UiStyle::fluent::statusWarn() };
        }
        addStatusRow(sec, tr("右键菜单处理器"),
                     menu.state == ShellOtherInstall
                         ? tr("当前指向：%1").arg(menu.boundPath)
                         : QString(),
                     view.first, view.second,
                     tr("64/32 位扩展的 CLSID 与处理器绑定"));
    }
    addThumbRow(tr("WebP 缩略图"), thumbWebp, QString());
    addThumbRow(tr("PSD 缩略图"), thumbPsd, tr("缺少内嵌 JPEG 时回退默认图标"));
    addThumbRow(tr("PSB 缩略图"), thumbPsb, tr("缺少内嵌 JPEG 时回退默认图标"));
    // SVG：只做缩略图，不做文件关联、不挂右键菜单
    addThumbRow(tr("SVG 缩略图"), thumbSvg,
                tr("只注册缩略图（主程序打不开 SVG）；用户级注册优先，被占用时不接管"));
    if (menu.state == ShellRegistered && menu.menuFormats < int(std::size(kShellMenuExts)))
        addHint(sec, tr("部分图片可能缺少右键菜单。请在新版安装程序中勾选“资源管理器集成”。"));

    // —— 开关区：仅当右键菜单处理器注册到本安装时可操作 ——
    const bool menuUsable = menu.state == ShellRegistered;
    sec = beginSection(page, tr("右键菜单开关"));
    struct CtxToggleRow {
        SettingsDialog::ToggleRow row;
        quikcfg::CtxLeaf leaf;
    };
    auto ctxToggle = [this](QWidget *section, const QString &label,
                            const QString &desc, quikcfg::CtxLeaf leaf) -> CtxToggleRow {
        SettingsDialog::ToggleRow row =
            addToggleRow(section, label, desc, label);
        if (row.toggle) {
            // 键名与壳扩展共用 shared/sole_config_keys.h（唯一来源），
            // 这边拼 "config/ctxmenu/<leaf>"，壳扩展读 [config] ctxmenu\<leaf>。
            const QString key =
                QString::fromWCharArray(solecfg::CtxSettingsKey(leaf).c_str());
            row.toggle->setChecked(
                Config::instance().settings().value(key, true).toBool());
            // 验收探针锚点：smoke settingsctx:<leaf> 按这个名字点开关
            row.toggle->setAccessibleName(
                QStringLiteral("ctxmenu.")
                + QString::fromWCharArray(solecfg::CtxLeafName(leaf)));
            connect(row.toggle, &PillToggle::toggled, this,
                    [this, row, key, leaf](bool on) mutable {
                QString err;
                // writeValues() 自己拼 "config/" 前缀，所以这里只给相对键
                // ctxmenu/<leaf>；拼出来的位置必须等于壳扩展读的
                // [config] ctxmenu\<leaf>，否则开关写到一个没人读的键上。
                const QList<QPair<QString, QVariant>> vals = {
                    { QString::fromWCharArray(
                          solecfg::CtxSettingsSubKey(leaf).c_str()), on }
                };
                if (writeValues(vals, false, &err))
                    return;
                // 写入失败：显示原因并恢复到实际值（内存已由 writeValues 回滚）
                const bool actual =
                    Config::instance().settings().value(key, true).toBool();
                if (row.toggle) {
                    QSignalBlocker blocker(row.toggle);
                    row.toggle->setChecked(actual);
                }
                QMessageBox::warning(this, tr("上下文菜单"),
                                     tr("写入失败：%1\n已恢复到当前实际值。").arg(err));
            });
        }
        return { row, leaf };
    };

    const CtxToggleRow masterRow = ctxToggle(
        sec, tr("在资源管理器右键菜单中显示 SoleView"),
        tr("关闭后不再插入菜单项；各细项的选择会保留"),
        solecfg::CtxUseShellMenu);
    const CtxToggleRow browseRow = ctxToggle(
        sec, tr("用 SoleView 浏览图片"), QString(),
        solecfg::CtxShowBrowse);
    if (browseRow.row.row)
        browseRow.row.row->setToolTip(tr("命令行：soleview.exe \"文件\""));
    const CtxToggleRow convertRow = ctxToggle(
        sec, tr("用 SoleView 转换图片"), QString(),
        solecfg::CtxShowConvert);
    if (convertRow.row.row)
        convertRow.row.row->setToolTip(tr("命令行：soleview.exe --batch \"文件\""));
    const CtxToggleRow previewRow = ctxToggle(
        sec, tr("菜单内预览"), QString(),
        quikcfg::CtxShowPreview);
    if (previewRow.row.row)
        previewRow.row.row->setToolTip(
            tr("右键菜单顶部显示 ≤256px 缩略图，解码超时自动省略"));
    const CtxToggleRow infoRow = ctxToggle(
        sec, tr("图片信息"), QString(),
        quikcfg::CtxShowInfo);
    const CtxToggleRow iconRow = ctxToggle(
        sec, tr("软件图标"), QString(),
        quikcfg::CtxShowIcon);

    // 联动与整行灰显：注册态不可用 → 整行灰显；总开关关闭 → 细项行灰显
    // （勾选状态保留，恢复后各自生效）
    const auto applyUsable = [menuUsable, masterRow, browseRow, convertRow,
                              previewRow, infoRow, iconRow]() {
        const bool masterOn = masterRow.row.toggle && masterRow.row.toggle->isChecked();
        const bool subUsable = menuUsable && masterOn;
        auto applyRow = [](const CtxToggleRow &r, bool usable) {
            if (!r.row.toggle)
                return;
            r.row.toggle->setEnabled(usable);
            r.row.row->setEnabled(true);   // 命中过滤器自身判 isEnabled，行不禁用
            // #124：禁用态行（Beta 通道跳过注册时开关不可操作）打上 ctrlUsable=false，
            // QSS 取消其悬停底色，避免首行出现一块比下方行更暗的矩形块。
            if (r.row.row) {
                r.row.row->setProperty("ctrlUsable", usable);
                r.row.row->style()->unpolish(r.row.row);
                r.row.row->style()->polish(r.row.row);
            }
            // QSS 的 rowLabel 颜色会盖掉禁用调色板：灰显必须显式写样式
            const QString grey = QStringLiteral(
                "color:%1;").arg(QLatin1String(UiStyle::fluent::disabled()));
            if (r.row.label)
                r.row.label->setStyleSheet(usable ? QString() : grey);
            if (r.row.desc)
                r.row.desc->setStyleSheet(usable ? QString() : grey);
        };
        applyRow(masterRow, menuUsable);
        applyRow(browseRow, subUsable);
        applyRow(convertRow, subUsable);
        applyRow(previewRow, subUsable);
        applyRow(infoRow, subUsable);
        applyRow(iconRow, subUsable);
    };
    applyUsable();
    if (masterRow.row.toggle) {
        connect(masterRow.row.toggle, &PillToggle::toggled, this,
                [applyUsable]() { applyUsable(); });
    }

    // 不可操作的原因说明（诚实化：灰显必须配原因）
    if (menu.state == ShellOtherInstall) {
        addHint(sec, tr("本机的右键菜单处理器指向另一处安装（%1）。"
                        "运行安装包覆盖安装到该目录，或卸载该安装后重装，"
                        "才能在这里控制右键菜单。")
                    .arg(menu.boundPath));
    } else if (!shellExtDllPresent()) {
        addHint(sec, tr("未检测到壳扩展文件（solethumb-*.dll）。"
                        "运行安装包可修复；便携版不带安装器注册，右键菜单不可用。"));
    } else if (!menuUsable) {
        addHint(sec, tr("壳扩展文件存在，但右键菜单处理器未注册到本安装。"
                        "运行安装包覆盖安装即可完成注册。"));
    }
    addHint(sec, tr("开关在下次右键时生效。Windows 11 可在“显示更多选项”中查看。"));

    // —— 支持的格式（默认收起；显式按钮展开/收起，不点标题不误收起）——
    const QList<DirectoryLoader::Group> formatGroups = DirectoryLoader::imageGroups();
    int formatCount = 0;
    for (const DirectoryLoader::Group &g : formatGroups)
        formatCount += int(g.exts.size());
    sec = beginSection(page, tr("支持的格式（%1 种扩展名）").arg(formatCount));
    {
        SettingRowParts parts = addSettingRow(
            sec, tr("全部支持格式"),
            tr("按解码类别分组，列表只读；随 SoleView 版本更新"));
        m_formatsToggleBtn = addButton(nullptr, tr("展开"));
        m_formatsToggleBtn->setAccessibleName(tr("展开支持的格式"));
        parts.controls->addWidget(m_formatsToggleBtn, 0, Qt::AlignVCenter);
        connect(m_formatsToggleBtn, &QPushButton::clicked, this, [this]() {
            if (!m_formatsFoldBody)
                return;
            const bool show = !m_formatsFoldBody->isVisible();
            m_formatsFoldBody->setVisible(show);
            m_formatsToggleBtn->setText(show ? tr("收起") : tr("展开"));
        });
    }
    // 折叠体单独一张卡：addSettingRow 需要 section 的 setGroup 卡片，
    // 这里用一个独立 section 承载，整段显示/隐藏，不嵌在上一张卡里。
    m_formatsFoldBody = beginSection(page, QString());
    for (const DirectoryLoader::Group &g : formatGroups) {
        QStringList exts;
        exts.reserve(g.exts.size());
        for (const QString &e : g.exts)
            exts.append(e.toUpper());
        addSettingRow(m_formatsFoldBody, g.label, exts.join(QStringLiteral(" · ")));
    }
    addHint(m_formatsFoldBody, tr("列表只读；新增格式随程序版本更新。"));
    m_formatsFoldBody->hide();

    applyPageRhythm(page);
}

// ===========================================================================
// 9. 杂项
// ===========================================================================


// ===========================================================================
// 9.1 设置导出 / 导入（需求池 H1-3）
// ===========================================================================

// 当前生效的那份 ini：SOLEVIEW_CONFIG_PATH → 程序目录 config.ini → 系统配置目录，
// 判定顺序与 Config::defaultConfigPath 完全一致，这里只读 QSettings 已解析出的
// 实际文件名，天然跟随便携模式与冒烟隔离路径，绝不写死 %APPDATA%。
