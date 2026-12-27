#include "SettingsDialog.h"
#include "Config.h"
#include "MainWindow.h"
#include "PillToggle.h"
#include "UiStyle.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QMessageBox>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimer>

// 整窗重置传空页。页内重置只回填所属控件和对应的运行态，保留其它页的草稿。
void SettingsDialog::reloadResetSettings(QWidget *page, const QStringList &keys)
{
    const auto owns = [page](QWidget *control) {
        return control && (!page || page->isAncestorOf(control));
    };
    loadBindingsFromConfig(0, 0, 0, 0, page);
    loadPageWidgets(page);
    if (!page || keys.contains(QStringLiteral("dock/buttons")))
        resetDockRuntime();

    for (int i = 0; i < m_liveChecks.size(); ++i) {
        auto *control = m_liveChecks.at(i).cb;
        if (owns(control))
            applyLiveCheck(i, control->isChecked());
    }
    for (int i = 0; i < m_liveCombos.size(); ++i) {
        auto *combo = m_liveCombos.at(i).combo;
        if (owns(combo) && combo != m_dockStyleCombo)
            applyLiveCombo(i, combo->currentData().toString(), /*restoring=*/true);
    }
    if (owns(m_cacheSize))
        applyCacheSizeLive(m_cacheSize->value());
    if (owns(m_language))
        applyLanguageSelection();
    if (owns(m_themeCombo))
        applyThemePreview();
    if (owns(m_blurMaterial)) {
        UiStyle::setBlurMaterial(m_blurMaterial->isChecked());
        refreshDialogStyle();
    }
    if (!page || page == m_pages.value(m_keyboardPageIndex)) {
        clearKeyConflicts();
        capturePendingBaseline();
        refreshKeyConflictBanner();
    }

    captureBrowseLiveBaseline(keys);
    captureImageProcLiveBaseline(keys);
    captureImgProcBaseline(keys);
}

void SettingsDialog::onReset()
{
    const int r = QMessageBox::question(
        this, tr("设置"),
        tr("是否要初始化所有设置？\n"
           "所有页都会回到默认值，并立即写入配置（不能撤销）；"
           "只想重置当前页请用页头的「恢复本页默认」。"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (r != QMessageBox::Yes)
        return;
    // 恢复默认要覆盖所有页：延后构建的页尚未建控件，先补齐再回填，
    // 否则「重置后进某个没打开过的页，还是旧值」。
    ensureAllPagesBuilt();
    if (m_folderDebounce)
        m_folderDebounce->stop();
    m_pendingWrites.clear();
    QSettings &s = Config::instance().settings();
    s.beginGroup(QStringLiteral("config"));
    // 保留运行期窗口几何、会话及一次性迁移标记，只重置用户设置项。
    QList<QPair<QString, QVariant>> preserved;
    for (const QString &k : s.allKeys()) {
        if (k.startsWith(QLatin1String("win_"))
            || k.startsWith(QLatin1String("session_"))
            || k == QLatin1String("last_open_dir")
            || k.endsWith(QLatin1String("_migrated"))) {
            preserved.append({ k, s.value(k) });
        }
    }
    s.remove(QStringLiteral(""));
    for (const auto &kv : preserved)
        s.setValue(kv.first, kv.second);
    s.endGroup();
    m_forceSync = true;   // 直接改内存的批量变更，由关闭/后续写盘统一 sync
    reloadResetSettings(nullptr, {});
    writeBridgeKeys();
    updatePendingNote();
    // 重置是即时操作：立即落盘，避免「点了取消又反悔」时仍把重置写进配置。
    QString error;
    if (!flushPendingWrites(&error))
        warnSaveFailure(error);
    // 热键表立即按默认键位重装，不等关闭设置。
    if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
        host->reapplyShortcuts();
}

// ---------------------------------------------------------------------------
// 页级「恢复本页默认」
// ---------------------------------------------------------------------------
void SettingsDialog::registerPageKey(const QString &key)
{
    if (key.isEmpty() || !m_buildPage)
        return;
    const int idx = m_pages.indexOf(m_buildPage);
    if (idx < 0)
        return;
    if (!m_pageKeys[idx].contains(key))
        m_pageKeys[idx] << key;
}

void SettingsDialog::onResetPage()
{
    resetPageToDefaults(m_stack ? m_stack->currentIndex() : -1);
}

void SettingsDialog::resetPageToDefaults(int index)
{
    if (index < 0 || index >= m_pages.size())
        return;
    ensurePageBuilt(index);   // 懒加载页先建，保证 keys 已归集、控件可回填
    const QString title = m_tabs.at(index)->text();
    QStringList keys = m_pageKeys.value(index);
    keys.removeDuplicates();
    if (keys.isEmpty()) {
        QMessageBox::information(this, tr("设置"),
                                 tr("「%1」页没有可恢复的默认设置。").arg(title));
        return;
    }
    if (QMessageBox::question(this, tr("设置"),
                              tr("是否把「%1」页恢复为默认设置？\n"
                                 "只重置这一页，其它页保持不动；会立即写入配置。")
                                  .arg(title),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
        != QMessageBox::Yes) {
        return;
    }

    if (m_folderDebounce && keys.contains(QStringLiteral("etc/photo_folder_1")))
        m_folderDebounce->stop();
    for (const QString &key : keys)
        m_pendingWrites.remove(key);
    QSettings &s = Config::instance().settings();
    // 只删本页登记的键：缺键即出厂默认，默认值由 Config 的读取口提供。
    // 迁移标记（*_migrated）不在任何页的键表里，因此不会被页级重置清掉。
    for (const QString &k : keys)
        s.remove(QStringLiteral("config/") + k);
    m_forceSync = true;   // 批量内存变更，下面统一 sync
    reloadResetSettings(m_pages.at(index), keys);
    // 兼容桥只重建本页涉及的旧键（降级回退用），不调用全量 writeBridgeKeys：
    // 那会把其它页的插值键也凭空写成显式值，违背「只动本页」。
    if (keys.contains(QStringLiteral("mouse/wheel_up"))) {
        const bool zoom = Config::instance().wheelUpAction() == QLatin1String("zoom_in")
                          && Config::instance().wheelDownAction() == QLatin1String("zoom_out");
        s.setValue(QStringLiteral("config/wheel_zoom"), zoom);
    }
    if (keys.contains(QStringLiteral("mouse/btn_middle_drag"))) {
        const bool pan = Config::instance().middleDragAction() == QLatin1String("pan");
        s.setValue(QStringLiteral("config/middle_pan"), pan);
    }
    updatePendingNote();
    QString error;
    if (!flushPendingWrites(&error))
        warnSaveFailure(error);

    // 键盘页：恢复默认后立即重装热键表，不必等关闭设置。
    if (index == m_keyboardPageIndex) {
        if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
            host->reapplyShortcuts();
    }
}
