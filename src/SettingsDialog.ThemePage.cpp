#include "SettingsDialog.h"
#include "MainWindow.h"
#include "PillToggle.h"
#include "SettingsDialogWidgets.h"
#include "SettingsStyle.h"
#include "Theme.h"
#include "UiStyle.h"

#include <QApplication>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QOperatingSystemVersion>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStyleHints>
#include <QTimer>
#include <QVBoxLayout>

namespace {
// 主题来源值 → 运行态实际配色（"system" 按 Windows 当前深浅解析）。
QString themeMode(const QString &setting)
{
    return Theme::resolveMode(setting) == Theme::Mode::Light ? QStringLiteral("light")
                                                            : QStringLiteral("dark");
}

} // namespace

void SettingsDialog::buildThemeMaterialPage(QWidget *page)
{
    // 2026-12-10 拆分：原「外观与显示」的主题与材质两组独立成页。
    // 键、默认值与主题即时下发链路（applyThemePreview）全部不变。
    // 页级「恢复本页默认」：主题下拉、磨砂开关、GIF 自定义颜色不在绑定表里。
    registerPageKey(QStringLiteral("theme"));
    registerPageKey(QStringLiteral("ui/blur_material"));
    registerPageKey(QStringLiteral("imageproc/gif_custom_color"));

    // —— 外观（原型「浅色 / 深色 / 跟随系统」三张预览卡）——
    QWidget *sec = beginSection(page, tr("外观"));
    {
        QWidget *card = groupCard(sec);
        auto *cardLay = qobject_cast<QVBoxLayout *>(card->layout());
        auto *cardsHost = new QWidget(card);
        auto *cardsLay = new QHBoxLayout(cardsHost);
        cardsLay->setContentsMargins(16, 16, 16, 16);
        cardsLay->setSpacing(14);

        // 数据孪生下拉（不显示）：绑定表 / 回填 / 恢复默认 / 即时下发仍走原链路。
        m_themeCombo = makePopupCombo(card);
        m_themeCombo->addItem(tr("跟随系统"), QStringLiteral("system"));
        m_themeCombo->addItem(tr("浅色"), QStringLiteral("light"));
        m_themeCombo->addItem(tr("深色"), QStringLiteral("dark"));
        m_themeCombo->setAccessibleName(tr("界面主题"));
        m_themeCombo->hide();

        const QList<QPair<QString, QString>> modes = {
            { QStringLiteral("light"), tr("浅色") },
            { QStringLiteral("dark"), tr("深色") },
            { QStringLiteral("system"), tr("跟随系统") },
        };
        for (const auto &mode : modes) {
            auto *cardPick = new AppleThemeCard(cardsHost);
            cardPick->setObjectName(QStringLiteral("themeCard"));
            cardPick->key = mode.first;
            cardPick->setProperty("themeKey", mode.first);
            cardPick->title = mode.second;
            cardPick->setAccessibleName(mode.second);
            cardPick->onPick = [this](const QString &key) {
                if (!m_themeCombo)
                    return;
                const int idx = m_themeCombo->findData(key);
                if (idx >= 0 && idx != m_themeCombo->currentIndex())
                    m_themeCombo->setCurrentIndex(idx);
            };
            cardsLay->addWidget(cardPick, 1);
        }
        if (cardLay)
            cardLay->addWidget(cardsHost);

        connect(m_themeCombo, &QComboBox::currentIndexChanged, this, [this](int) {
            if (!m_themeApplying)
                applyThemePreview();
        });
    }

    const QString theme = pageSGet("theme", QStringLiteral("dark"));
    syncThemeControls(theme);
    m_themeAppliedSetting = theme;
    m_themeAppliedMode = themeMode(theme);
    updateThemeControlStates();
    addHint(sec, tr("选择「跟随系统」时，界面主题自动随 Windows 深浅色设置实时切换。"));

    // 跟随系统时，Windows 深浅色变化要刷新设置页自身 QSS 与主窗口表面；
    // 字段显示值保持「跟随系统」，不跟着系统色来回跳。
    connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this,
            [this](Qt::ColorScheme cs) {
                Q_UNUSED(cs);
                if (m_themeApplying || m_themePendingActive || !m_themeCombo)
                    return;
                if (m_themeCombo->currentData().toString() != QLatin1String("system"))
                    return;
                Theme::currentSetting() = QStringLiteral("system");
                refreshDialogStyle();
                if (auto *host = qobject_cast<MainWindow *>(parentWidget()))
                    host->refreshThemeSurfaces();
            });

    // —— 材质 ——
    sec = beginSection(page, tr("材质"));
    ToggleRow blurRow = addToggleRow(
        sec, tr("磨砂材质（右键菜单与信息浮层）"),
        tr("仅作用于右键菜单与信息浮层；Windows 11 效果最佳"),
        tr("磨砂材质"));
    m_blurMaterial = blurRow.toggle;
    m_blurMaterial->setChecked(pageBGet("ui/blur_material", false));
#if defined(Q_OS_WIN)
    if (QOperatingSystemVersion::current() < QOperatingSystemVersion::Windows11) {
        m_blurMaterial->setEnabled(false);   // 不写回、不落盘，保留用户已有取值
        if (blurRow.desc)
            blurRow.desc->setText(tr("当前系统不支持系统级磨砂，已停用"));
    }
#endif
    addHint(sec, tr("磨砂材质在 Windows 10 上降级为半透明。"));

    applyPageRhythm(page);
}

QString SettingsDialog::themeFromControls() const
{
    if (m_themeCombo) {
        const QString v = m_themeCombo->currentData().toString();
        if (v == QLatin1String("system") || v == QLatin1String("light")
            || v == QLatin1String("dark"))
            return v;
    }
    return QStringLiteral("dark");
}

void SettingsDialog::syncThemeControls(const QString &theme)
{
    if (!m_themeCombo)
        return;
    const QString v = (theme == QLatin1String("system") || theme == QLatin1String("light"))
        ? theme : QStringLiteral("dark");
    const int idx = m_themeCombo->findData(v);
    const QSignalBlocker blocker(m_themeCombo);
    m_themeCombo->setCurrentIndex(idx >= 0 ? idx : 2);
    m_themeLast = theme;
    // #110 主题预览卡跟着当前来源走（回填 / 回滚 / 跟随系统都走这一处）。
    // 卡片类在每个 TU 里各有一份定义，这里只按动态属性驱动，不做跨 TU 转换。
    for (QWidget *card : findChildren<QWidget *>(QStringLiteral("themeCard"))) {
        const bool on = card->property("themeKey").toString() == v;
        if (card->property("appleSelected").toBool() != on) {
            card->setProperty("appleSelected", on);
            card->update();
        }
    }
}

void SettingsDialog::updateThemeControlStates()
{
    // 单一 pop-up 字段没有互斥禁用项；三个值始终都可选。
    // 保留该入口供既有调用点（加载配置 / 失败回退）复用。
}

void SettingsDialog::syncAppliedTheme(const QString &theme)
{
    if (m_themeApplying)
        return;
    if (m_themeDefer)
        m_themeDefer->stop();
    ++m_themeSerial;
    m_themePendingActive = false;
    m_themePending.clear();
    syncThemeControls(theme);
    m_themeAppliedSetting = theme;
    m_themeAppliedMode = themeMode(theme);
    refreshDialogStyle();
}

void SettingsDialog::refreshDialogStyle()
{
    // 设置页构造时把 dialogQss() 编译进了局部表；主题切换后必须按新令牌重装，
    // 否则设置页（用户正在看的这一面）会停在旧主题。
    setStyleSheet(SettingsStyle::sheet());
    // 重装样式会把子控件重新抛光一遍，控件的最小尺寸回到 QSS 口径；这里立刻按
    // 当前档位再压一次固定尺寸，避免左栏导航行高在换肤后多出 2px。
    updateContentColumnWidth();
    if (m_refreshAppMenuStyle) {
        m_refreshAppMenuStyle();
    }
    refreshDockIcons();
    update();
}

void SettingsDialog::applyThemePreview()
{
    if (!m_themeCombo)
        return;

    const QString want = themeFromControls();
    // #110：预览卡选中态立刻跟上（等色分支也要切，否则「深色 ↔ 跟随系统」不换色
    // 时卡片会停在旧选中项）。
    for (QWidget *card : findChildren<QWidget *>(QStringLiteral("themeCard"))) {
        const bool on = card->property("themeKey").toString() == want;
        if (card->property("appleSelected").toBool() != on) {
            card->setProperty("appleSelected", on);
            card->update();
        }
    }
    ThemeProbe::begin("settings-select", want.toUtf8().constData());
    // 来源状态立即生效：跟随系统的监听条件与禁用态不依赖是否换肤。
    Theme::currentSetting() = want;
    updateThemeControlStates();

    if (themeMode(want) == m_themeAppliedMode) {
        // 等色：手选深色 ↔ 跟随系统(系统当前为深色) 等场景，运行态配色没变。
        // 只同步来源状态并作废在途请求，不重装全局调色板 / 全局样式。
        ++m_themeSerial;
        m_themePendingActive = false;
        m_themePending.clear();
        m_themeLast = want;
        m_themeAppliedSetting = want;
        // 等色也写盘：来源从「手选深色」变成「跟随系统」，配色虽未变，
        // 但配置必须保存，否则关窗后来源又跳回去。
        applyInstantValue(QStringLiteral("theme"), want);
        ThemeProbe::mark(ThemeProbe::currentSeq(), "settings-same-mode-done",
                         want.toUtf8().constData());
        return;
    }

    // 真正变色：点击回调只排队，重任务压到下一次事件循环执行（不在信号栈内
    // 同步重抛光）。2026-11-16：原来是等 PillToggle 旧胶囊动画 120ms+30ms，
    // 但主题字段早已改成下拉框、没有圆点动画，这段固定等待是纯延迟；
    // 快速连续选择仍由 m_themeSerial 保证只落最后一次。
    m_themePending = want;
    m_themePendingActive = true;
    ++m_themeSerial;
    ThemeProbe::mark(ThemeProbe::currentSeq(), "settings-defer-start",
                     want.toUtf8().constData());
    if (!m_themeDefer) {
        m_themeDefer = new QTimer(this);
        m_themeDefer->setSingleShot(true);
        connect(m_themeDefer, &QTimer::timeout, this, [this]() {
            ThemeProbe::mark(ThemeProbe::currentSeq(), "settings-defer-fire", "");
            applyPendingTheme(m_themeSerial);
        });
    }
    m_themeDefer->start(0);   // 仅排到下一事件循环，不再等旧开关动画 150ms
}

void SettingsDialog::applyPendingTheme(int serial)
{
    if (!m_themePendingActive || serial != m_themeSerial)
        return;   // 已被更新的点击或回滚取代，不能覆盖最终选择
    const QString want = m_themePending;
    m_themePendingActive = false;
    m_themePending.clear();
    if (!m_themeCombo)
        return;
    auto *host = qobject_cast<MainWindow *>(parentWidget());
    if (!host)
        return;

    m_themeApplying = true;
    QString error;
    const bool ok = host->applyLiveSetting(QStringLiteral("theme"), want, &error);
    if (ok) {
        m_themeAppliedSetting = want;
        m_themeAppliedMode = themeMode(want);
        m_themeLast = want;
        ThemeProbe::mark(ThemeProbe::currentSeq(), "dlg-style-start", "");
        refreshDialogStyle();
        ThemeProbe::mark(ThemeProbe::currentSeq(), "dlg-style-done", "");
        // 主题是即时项：切换成功即写盘，关闭窗口（含「不保存」）也保留。
        applyInstantValue(QStringLiteral("theme"), want);
        ThemeProbe::mark(ThemeProbe::currentSeq(), "settings-done",
                         want.toUtf8().constData());
    } else {
        // 运行态没变（失败发生在下发入口）；回退到运行态实际值，而不是
        // 用户最后一次点选值，避免「控件显示浅色、界面还是深色」。
        Theme::currentSetting() = m_themeAppliedSetting;
        syncThemeControls(m_themeAppliedSetting);
        updateThemeControlStates();
        QMessageBox::warning(this, tr("主题未应用"),
                             error.isEmpty() ? tr("本次主题切换失败，已恢复原设置。")
                                             : error);
    }
    m_themeApplying = false;
}

void SettingsDialog::flushPendingTheme()
{
    // 保存前把排队中的真实变色同步做完，避免「配置写浅色、运行态还没换」。
    if (m_themeDefer)
        m_themeDefer->stop();
    if (m_themePendingActive)
        applyPendingTheme(m_themeSerial);
}
