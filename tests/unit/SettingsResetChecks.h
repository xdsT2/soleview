#pragma once

#include "Config.h"
#include "SettingsDialog.h"
#include "WidgetTestEvents.h"

#include <QAbstractButton>
#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTextStream>

namespace SettingsResetChecks {

inline void run(SettingsDialog *dialog, const QDir &dir)
{
    QSettings &settings = Config::instance().settings();
    if (QFileInfo(settings.fileName()) != QFileInfo(dir.filePath("reset-check.ini"))
        || !settings.value("test/allowReset").toBool())
        return;
    QFile file(dir.filePath("reset-report.txt"));
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return;
    QTextStream out(&file);
    const auto check = [&](bool ok, const QString &reason) {
        if (!ok)
            out << "FAIL " << reason << '\n';
    };
    const auto tabs = dialog->findChildren<QAbstractButton *>("navItem");
    auto *reset = dialog->findChild<QPushButton *>("btnResetPage");
    auto *note = dialog->findChild<QLabel *>("footerNote");
    auto *edit = dialog->findChild<QKeySequenceEdit *>();
    if (!reset || !note || !edit || tabs.size() != 13) {
        out << "FAIL page controls\n";
        return;
    }
    const auto visit = [&](const QString &page) {
        if (auto *tab = tabs.value(dialog->probePageIndex(page))) {
            tab->click();
            WidgetTest::waitForEvents(30);
            return tab->isChecked();
        }
        return false;
    };
    const auto restore = [&](const QString &page) {
        if (!visit(page) || !reset->isVisible() || !reset->isEnabled()) {
            out << "FAIL unavailable reset " << page << '\n';
            return;
        }
        QTimer::singleShot(50, dialog, [dialog]() {
            auto *ask = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (ask && ask->parentWidget() == dialog && ask->button(QMessageBox::Yes))
                ask->button(QMessageBox::Yes)->click();
        });
        reset->click();
        WidgetTest::waitForEvents(40);
    };
    const QKeySequence draft(QStringLiteral("Ctrl+Shift+F12"));
    check(visit("keyboard"), "keyboard page");
    edit->setKeySequence(draft);
    check(note->property("dirty").toBool(), "draft not recorded");
    restore("dock");
    check(edit->keySequence() == draft && note->property("dirty").toBool(), "dock erased shortcut draft");
    check(!settings.contains("config/dock/buttons"), "dock did not reset");
    restore("appearance");
    check(settings.value("config/imageproc/gif_custom_color") == "#876543", "theme reset changed GIF color");
    check(settings.value("config/imageproc/gif_transparent").toInt() == 4, "theme reset changed GIF mode");
    restore("general");
    check(settings.value("config/bookmark/max_bookmarks").toInt() == 100, "general changed bookmarks");
    check(settings.value("config/etc/photo_folder_1") == "probeOne"
          && settings.value("config/etc/photo_folder_2") == "probeTwo", "general changed photo folders");
    restore("picture");
    check(!settings.contains("config/imageproc/gif_custom_color"), "picture did not clear custom GIF color");
    restore("browse");
    check(!settings.contains("config/etc/photo_folder_1") && !settings.contains("config/etc/photo_folder_2")
          && !settings.contains("config/bookmark/max_bookmarks"), "browse did not reset folders and bookmarks");
    check(edit->keySequence() == draft && note->property("dirty").toBool(), "other pages erased shortcut draft");
    restore("keyboard");
    check(edit->keySequence() != draft && !note->property("dirty").toBool(), "keyboard did not reset draft");
    // 重置别页不能把尚可取消的运行态当成新基线。
    check(visit("picture"), "picture page");
    QCheckBox *overlay = nullptr;
    for (auto *box : dialog->findChildren<QCheckBox *>()) {
        if (box->property("cfgKey").toString() == QLatin1String("view/overlay_filename")) {
            overlay = box;
            break;
        }
    }
    if (!overlay || overlay->isChecked()) {
        out << "FAIL overlay after picture reset\n";
        return;
    }
    overlay->click();
    check(Config::instance().overlayFilename(), "overlay not live");
    restore("dock");
    check(Config::instance().overlayFilename(), "dock changed live overlay");
    dialog->setAttribute(Qt::WA_DeleteOnClose, false);
    static_cast<QDialog *>(dialog)->reject();
    check(!dialog->isVisible() && !Config::instance().overlayFilename(), "cancel lost overlay baseline");
    check(!settings.contains("config/imageproc/gif_custom_color"), "cancel undid picture reset");
    out << "complete\n";
}

} // namespace SettingsResetChecks
