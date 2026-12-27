#include "SettingsDialog.h"
#include "Config.h"
#include "MainWindow.h"
#include "PillToggle.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCursor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTextStream>
#include <QTimer>
#include <QToolTip>

#include <algorithm>
#include <functional>
#include <memory>

// —— 主题切换验收探针（--smoke settheme:<mode>）——
void SettingsDialog::probeTheme(const QString &theme)
{
    // 「主题与材质」页自 2026-11-16 起改为延后构建（首次进入才建），而设置页默认停在
    // 「通用」。探针若直接读 m_themeCombo 会是空指针、静默不执行；这里先按用户真实路径
    // 把该页建出来（下标取构造期登记的 m_themePageIndex，拆页后不再写死序号）。
    if (!m_themeCombo && m_themePageIndex >= 0)
        ensurePageBuilt(m_themePageIndex);
    if (!m_themeCombo)
        return;
    const int idx = m_themeCombo->findData(theme);
    if (idx >= 0 && idx != m_themeCombo->currentIndex())
        m_themeCombo->setCurrentIndex(idx);   // → currentIndexChanged → applyThemePreview
}

// —— 验收探针（--smoke keyconflict）——
void SettingsDialog::probeKeyConflict()
{
    // 切到键盘页，让冲突行高亮进截图（下标取构造期登记值，拆页后不再写死序号）
    selectPage(m_keyboardPageIndex);
    // 把「删除」行热键改成 Ctrl+P（固定动作「打印」的主键），走真实保存链路：
    // 应弹「Ctrl+P 已被『打印』占用」、冲突行高亮、config 不落盘。
    for (const KeyRow &r : m_keyRows) {
        if (r.action == QLatin1String("del")) {
            r.edit->setKeySequence(QKeySequence(QStringLiteral("Ctrl+P")));
            break;
        }
    }
    // 冲突提示框是 exec 阻塞的：先定时在嵌套循环里截提示框证据再关掉它
    QTimer::singleShot(600, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            mb->grab().save(QStringLiteral("Temp/keys-conflict-msg.png"));
            mb->close();   // exec 随之返回，保存已被阻止
        }
    });
    if (!onAccepted()) {
        // 冲突行高亮态：窗口此时未被关闭（P0-1 之前这里已被 accept() 关掉）。
        grab().save(QStringLiteral("Temp/keys-conflict-row.png"));
    }
    close();
}

// —— 验收探针（--smoke saveprompt）：关闭设置时的三选一（第 4 批弹窗验收）——
// 只造一条真实待保存草稿（键盘页「删除」改绑），随后调 reject() 走与 ✕ / Esc
// 完全同一条关闭链路；三选一框的排版顺序、角色、默认钮、初始焦点落盘，供回执取证。
void SettingsDialog::probeSavePrompt(const QString &out)
{
    selectPage(m_keyboardPageIndex);   // 键盘页：背景有真实热键行，待保存草稿可见
    for (const KeyRow &r : m_keyRows) {
        if (r.action == QLatin1String("del")) {
            // 不冲突的键位，避免先弹「占用」框把三选一挡掉
            r.edit->setKeySequence(QKeySequence(QStringLiteral("Ctrl+Alt+F12")));
            break;
        }
    }
    updatePendingNote();

    QTimer::singleShot(500, this, [this, out]() {
        auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        if (!mb)
            return;
        // buttons() 是加入顺序，不是视觉顺序；按 x 排序还原实际排版
        QList<QAbstractButton *> bs = mb->buttons();
        std::sort(bs.begin(), bs.end(), [](QAbstractButton *a, QAbstractButton *b) {
            return a->mapToGlobal(QPoint(0, 0)).x() < b->mapToGlobal(QPoint(0, 0)).x();
        });
        QString dump;
        QTextStream ts(&dump);
        ts << "pending=" << pendingChangeNames().join(QLatin1Char('|')) << "\n";
        ts << "msgbox=" << mb->windowTitle() << " | text=" << mb->text()
           << " | size=" << mb->width() << "x" << mb->height() << "\n";
        const QAbstractButton *def = mb->defaultButton();
        ts << "default=" << (def ? def->text() : QStringLiteral("(none)")) << "\n";
        int i = 0;
        for (QAbstractButton *b : bs) {
            auto *pb = qobject_cast<QPushButton *>(b);
            ts << "btn" << i++ << ": text=" << b->text()
               << " role=" << int(mb->buttonRole(b))
               << " default=" << (b == def ? 1 : 0)
               << " focus=" << (b->hasFocus() ? 1 : 0)
               << " enabled=" << (b->isEnabled() ? 1 : 0)
               << " obj=" << b->objectName()
               << " geom=" << b->mapToGlobal(QPoint(0, 0)).x() << ","
               << b->mapToGlobal(QPoint(0, 0)).y() << " " << b->width() << "x"
               << b->height() << "\n";
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text))
            f.write(dump.toUtf8());
    });

    reject();   // 阻塞在 box.exec()：外层的 --screenshot-ui 定时器仍会在嵌套循环里触发
}

// —— 批次13 键盘页即时化验收探针（--smoke kblive:<action>+<step>…）——
// 全部走真实控件链路：点勾选 = QCheckBox::click → toggled → applyInstantValue
// （写盘）+ MainWindow::applyLiveSetting（切换点重装热键表）；录入 = 向
// QKeySequenceEdit 派发真实 QKeyEvent（与用户按键同一路径）；保存 = 保存按钮。
// 每步把「勾选 / 可用 / 行内状态 / 配置原始值 / 运行态键位表 / 待保存提示」
// 追加到 outPath，用于「设置页仍开着」的会话内取证。
void SettingsDialog::probeKeyLive(const QString &spec, const QString &outPath)
{
    const QString out = outPath.isEmpty() ? QStringLiteral("Temp/key-live-probe.txt") : outPath;
    // 失败注入（QUIKVIEW_TEST_LIVE_FAIL）与写盘失败会弹模态提示：挂自动点掉器，
    // 否则 exec 卡住、后续 dump 永远不出。截图留证。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            mb->grab().save(QStringLiteral("Temp/key-live-msg.png"));
            if (auto *ok = mb->button(QMessageBox::Ok))
                ok->click();
        }
    });
    autoOk->start();
    // 关窗流程要 dump 关窗后的结果，对象留到进程退出（调用方设过 WA_DeleteOnClose）。
    setAttribute(Qt::WA_DeleteOnClose, false);

    QFile::remove(out);

    const auto rowIndex = [this](const QString &action) {
        for (int i = 0; i < m_keyRows.size(); ++i) {
            if (m_keyRows.at(i).action == action)
                return i;
        }
        return -1;
    };
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());

    const auto dump = [this, out, rowIndex, host](const QString &tag, const QString &action) {
        QString text;
        QTextStream ts(&text);
        ts << "[" << tag << "]\n";
        const int i = rowIndex(action);
        if (i < 0) {
            ts << "action=" << action << " missing=1\n";
        } else {
            const KeyRow &r = m_keyRows.at(i);
            QSettings &s = Config::instance().settings();
            const Config &cfg = Config::instance();
            const QString enabledFull = QStringLiteral("config/keyboard/%1_enabled").arg(action);
            const QString keyFull = QStringLiteral("config/keyboard/%1_key").arg(action);
            const QString state = r.stateLab ? r.stateLab->property("state").toString() : QString();
            ts << "action=" << action << "\n"
               << "checked=" << (r.cb->isChecked() ? 1 : 0)
               << " cb_enabled=" << (r.cb->isEnabled() ? 1 : 0)
               << " edit=\"" << r.edit->keySequence().toString(QKeySequence::PortableText)
               << "\"\n"
               << "row_state=" << (state.isEmpty() ? QStringLiteral("-") : state)
               << " state_text=" << (r.stateLab ? r.stateLab->text() : QString()) << "\n"
               // 命令 ID 化（H1-7）后的真源：<CMD>_enabled / <CMD>_keys(_set)。
               << "cmd=" << (r.cmd.isEmpty() ? QStringLiteral("-") : r.cmd)
               << " cmd_enabled="
               << (cfg.commandEnabled(r.cmd, !r.defHotkey.isEmpty() || cfg.commandKeysSaved(r.cmd))
                       ? 1 : 0)
               << " cmd_keys_saved=" << (cfg.commandKeysSaved(r.cmd) ? 1 : 0)
               << " cmd_keys=\"" << cfg.commandKeys(r.cmd).join(QLatin1Char('|')) << "\"\n"
               // 旧槽位镜像（降级回退用），确认两份数据不打架。
               << "cfg_enabled=" << (s.value(enabledFull).toBool() ? 1 : 0)
               << " cfg_enabled_present=" << (s.contains(enabledFull) ? 1 : 0)
               << " cfg_key=\"" << s.value(keyFull).toString()
               << "\" cfg_key_present=" << (s.contains(keyFull) ? 1 : 0) << "\n"
               << "pending="
               << (m_footerNote && m_footerNote->isVisible() ? m_footerNote->text()
                                                             : QStringLiteral("-"))
               << "\n"
               << "pending_names=" << pendingChangeNames().join(QStringLiteral("|")) << "\n"
               << "runtime_slideshow=" << (host && host->slideshowRunning() ? 1 : 0) << "\n"
               // 冲突时保存按钮由 refreshKeyConflictBanner 置灰：这里把它的可用态
               // 一起记下来，「点保存被拦」既有按钮态证据、也有配置未变的证据。
               << "btn_ok_enabled=" << (m_btnOk ? (m_btnOk->isEnabled() ? 1 : 0) : -1) << "\n";
            if (host)
                ts << "keys=" << host->shortcutsReport() << "\n";
            ts << "dialog_open=" << (isVisible() ? 1 : 0) << "\n";
        }
        QFile f(out);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write(text.toUtf8());
    };

    // 三选一确认框：先按目标按钮名挂一次性点击器，再走真实 reject()。
    const auto answerBox = [this](const QString &wanted) {
        QTimer::singleShot(200, this, [this, wanted]() {
            QMessageBox *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!mb)
                return;
            for (QAbstractButton *b : mb->buttons()) {
                if (b->text() == wanted) {
                    b->click();
                    return;
                }
            }
        });
    };

    // 逐步执行（每步之间留一个事件循环，保证写盘/布局/热键重装都跑完）。
    // 步骤链跨多次事件循环存活，用 shared_ptr 持有自身，避免悬空引用。
    auto runner = std::make_shared<std::function<void(int)>>();
    *runner = [this, spec, out, rowIndex, dump, answerBox, host, runner](int stepIndex) {
        const QStringList parts = spec.split(u'+');
        if (stepIndex >= parts.size()) {
            // 结束：设置页自身截图（--screenshot 抓主窗口抓不到它）。
            grab().save(QStringLiteral("Temp/key-live-settings.png"));
            return;
        }
        const QString step = parts.at(stepIndex).trimmed();
        const QString action = parts.value(0).trimmed();
        const int i = rowIndex(action);
        if (step.startsWith(QLatin1String("dump"))) {
            const QString tag = step.mid(5).isEmpty() ? QStringLiteral("dump%1").arg(stepIndex)
                                                      : step.mid(5).trimmed();
            dump(tag, action);
        } else if ((step == QLatin1String("on") || step == QLatin1String("off")) && i >= 0) {
            const bool want = step == QLatin1String("on");
            if (!m_keyRows.at(i).cb->isEnabled()) {
                QFile f(out);
                if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                    f.write(QStringLiteral("[step%1] click_skipped=1 reason=cb_disabled\n")
                                .arg(stepIndex).toUtf8());
                }
            } else if (m_keyRows.at(i).cb->isChecked() != want) {
                m_keyRows.at(i).cb->click();   // 真实点击链路
            }
        } else if (step.startsWith(QLatin1String("record:")) && i >= 0) {
            QKeySequenceEdit *edit = m_keyRows.at(i).edit;
            const QKeySequence seq(step.mid(7).trimmed());
            if (!seq.isEmpty()) {
                edit->clear();
                edit->setFocus(Qt::OtherFocusReason);
                QApplication::processEvents();
                const int key = seq[0].toCombined();
                const Qt::KeyboardModifiers mods = Qt::KeyboardModifiers(key & Qt::KeyboardModifierMask);
                const int baseKey = (key & ~Qt::KeyboardModifierMask);
                QKeyEvent press(QEvent::KeyPress, baseKey, mods,
                                seq.toString(QKeySequence::NativeText));
                QApplication::sendEvent(edit, &press);
                QKeyEvent release(QEvent::KeyRelease, baseKey, mods);
                QApplication::sendEvent(edit, &release);
                // 结束录制（等价用户按完键后离开输入框）：QKeySequenceEdit 在焦点
                // 离开时才把草稿定稿并发 keySequenceChanged，冲突提示随之刷新。
                edit->clearFocus();
                QApplication::processEvents();
            }
        } else if (step == QLatin1String("clear") && i >= 0) {
            QKeySequenceEdit *edit = m_keyRows.at(i).edit;
            edit->setFocus(Qt::OtherFocusReason);
            QApplication::processEvents();
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(edit, &esc);
        } else if (step == QLatin1String("save") && m_btnOk) {
            if (!m_btnOk->isEnabled()) {
                // 冲突态下保存按钮本来就点不动：显式记下来，别让「没反应」被读成链路断。
                QFile f(out);
                if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                    f.write(QStringLiteral("[step%1] save_skipped=1 reason=btn_disabled\n")
                                .arg(stepIndex).toUtf8());
                }
            } else {
                m_btnOk->click();   // 走 accept() → onAccepted() 唯一保存入口
            }
        } else if (step == QLatin1String("reapply") && host) {
            // 保存后按关窗同一函数重装热键表（真实关窗时由 onSettings / destroyed
            // 触发；探针里设置页对象还在，显式调一次以便同进程取证键位切换）。
            host->reapplyShortcuts();
        } else if (step.startsWith(QLatin1String("shot:"))) {
            grab().save(QStringLiteral("Temp/%1").arg(step.mid(5).trimmed()));
        } else if (step.startsWith(QLatin1String("close:"))) {
            const QString how = step.mid(6).trimmed();
            if (how == QLatin1String("discard"))
                answerBox(tr("不保存"));
            else if (how == QLatin1String("keep"))
                answerBox(tr("继续编辑"));
            else if (how == QLatin1String("save"))
                answerBox(tr("保存并关闭"));
            QMetaObject::invokeMethod(this, [this]() { reject(); }, Qt::QueuedConnection);
        }
        // QKeySequenceEdit 在「松键后 1 秒」才把录入定稿并发 keySequenceChanged，
        // 录入步之后多等一会儿再 dump，否则读到的是「正在录入」而不是定稿结果。
        const int gap = step.startsWith(QLatin1String("record:")) ? 1200 : 320;
        QTimer::singleShot(gap, this, [runner, stepIndex]() { (*runner)(stepIndex + 1); });
    };

    // 先切到键盘页（按导航文案定位，避免写死页序号）；再开始执行。
    QTimer::singleShot(350, this, [this]() {
        for (QAbstractButton *b : m_tabs) {
            if (b->text().contains(tr("键盘"))) {
                b->click();
                break;
            }
        }
    });
    QTimer::singleShot(700, this, [runner]() { (*runner)(1); });
}

// —— 批次22 即时化验收探针（--smoke etcprobe:<spec>）——
// 走真实 PillToggle::click → applyLiveCheck（下发运行态 + 写盘 + 失败回退），
// 不绕过任何链路。dump 同一会话内「控件态 / Config getter / QSettings 原始值」
// 证明写盘即被运行态读到（QSettings 单实例），且页面内控件态随切换即时更新。
void SettingsDialog::probeEtcLive(const QString &spec)
{
    const auto dump = [this](const QString &tag) {
        Config &cfg = Config::instance();
        QSettings &s = cfg.settings();
        const auto b = [&s](const char *full) { return s.value(QString::fromLatin1(full)).toBool(); };
        QString out;
        QTextStream ts(&out);
        ts << "[" << tag << "]\n";
        const struct { const char *key; const char *full; bool getter; bool checked; } rows[] = {
            { "etc/raw_thumbnail",       "config/etc/raw_thumbnail",       cfg.rawThumbnail(),       false },
            { "etc/fit_window_to_image", "config/etc/fit_window_to_image", cfg.fitWindowToImage(),   false },
            { "etc/disable_screensaver", "config/etc/disable_screensaver", cfg.disableScreensaver(), false },
        };
        for (auto &r : rows) {
            bool checked = false;
            for (PillToggle *t : findChildren<PillToggle *>())
                if (t->property("cfgKey").toString() == QLatin1String(r.key)) { checked = t->isChecked(); break; }
            ts << r.key
               << " checked=" << (checked ? "true" : "false")
               << " getter=" << (r.getter ? "true" : "false")
               << " stored=" << (b(r.full) ? "true" : "false")
               << " present=" << (s.contains(QString::fromLatin1(r.full)) ? "1" : "0") << "\n";
        }
        // 联动项 #82 noRawLoad 不被误伤：单独 dump
        ts << "etc/no_raw_load getter=" << (cfg.noRawLoad() ? "true" : "false") << "\n";
        QFile f(QStringLiteral("Temp/etc-live-probe.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
            f.write(out.toUtf8());
        }
    };

    QTimer::singleShot(400, this, [this, spec, dump]() {
        // 十三页拆分后三个探针开关分居两页：先建「通用」（按图调窗 / 禁用屏保），
        // 再进「缓存与载入」（RAW 缩略图）；延后构建页首次进入才建控件。
        const auto navs = findChildren<QPushButton *>(QStringLiteral("navItem"));
        for (QPushButton *b : navs) {
            if (b->text().contains(tr("通用"))) { b->click(); break; }
        }
        QTimer::singleShot(350, this, [this, spec, dump]() {
        const auto navs2 = findChildren<QPushButton *>(QStringLiteral("navItem"));
        for (QPushButton *b : navs2) {
            if (b->text().contains(tr("缓存与载入"))) { b->click(); break; }
        }
        QTimer::singleShot(500, this, [this, spec, dump]() {
            QFile::remove(QStringLiteral("Temp/etc-live-probe.txt"));
            dump(QStringLiteral("before"));
            // spec: "key=on|off+key=on|off"（+ 分隔：--smoke 用逗号拆命令）
            const QStringList items = spec.split(u'+');
            for (const QString &item : items) {
                const int eq = item.indexOf(u'=');
                if (eq < 0) continue;
                const QString key = item.left(eq).trimmed();
                const bool want = item.mid(eq + 1).trimmed() == QLatin1String("on");
                for (PillToggle *t : findChildren<PillToggle *>()) {
                    if (t->property("cfgKey").toString() != key) continue;
                    if (t->isChecked() != want)
                        t->click();   // 真实链路：applyLiveCheck → applyLiveSetting → 写盘
                    break;
                }
            }
            QTimer::singleShot(500, this, [this, dump]() {
                dump(QStringLiteral("after"));
                // 设置页自身 grab（--screenshot 抓的是主窗口，抓不到模态设置页）
                grab().save(QStringLiteral("Temp/etc-live-settings.png"));
            });
        });
        });
    });
}


// —— 批次18 验收探针（--smoke folderprobe:<root>）——
// 全部走真实控件链路：输入框 textChanged → 300ms 防抖 → applyPhotoFolderLive
// （applyLiveSetting 下发 + applyInstantValue 写盘 + 行内状态行）；「浏览…」回填同一条；
// 「打开」读已生效的配置值。root 由调用方给独立临时目录，样本图与落点都在里面。
void SettingsDialog::probeFolderLive(const QString &root)
{
    QDir().mkpath(root);
    const QString dirA = root + QStringLiteral("/valid-a");
    const QString dirB = root + QStringLiteral("/valid-b");
    QDir().mkpath(dirA);
    QDir().mkpath(dirB);
    const QString missing = root + QStringLiteral("/missing");
    const QString logPath = root + QStringLiteral("/folder1-live-probe.txt");
    const QString sample = root + QStringLiteral("/sample.png");
    {
        QImage img(24, 24, QImage::Format_ARGB32);
        img.fill(QColor(198, 120, 48));
        img.save(sample);
    }
    QFile::remove(logPath);

    // 兜底截图位：任何非预期模态（例如失败注入下的「未能即时生效」）都留一张图。
    m_probeModalShot = root + QStringLiteral("/99-modal.png");

    const auto append = [logPath](const QString &line) {
        QFile f(logPath);
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write(line.toUtf8());
    };

    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    if (host)
        host->openFileFitting(sample);   // 真实打开一张图，下面的复制动作才有源文件

    // 模态提示（空 / 不存在两态）：先截图再关掉，避免 exec 把后续步骤卡死。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(150);
    connect(autoOk, &QTimer::timeout, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (!m_probeModalShot.isEmpty())
                mb->grab().save(m_probeModalShot);
            mb->close();
        }
    });
    autoOk->start();

    const auto dump = [this, append](const QString &tag) {
        QSettings &s = Config::instance().settings();
        const QString key = QStringLiteral("config/etc/photo_folder_1");
        const QString line =
            QStringLiteral("[%1] edit=%2 stored=%3 present=%4 status=%5\n")
                .arg(tag,
                     m_photoFolder1 ? m_photoFolder1->text() : QStringLiteral("-"),
                     s.value(key).toString(),
                     s.contains(key) ? QStringLiteral("1") : QStringLiteral("0"),
                     m_photoFolder1Status ? m_photoFolder1Status->text()
                                         : QStringLiteral("-"));
        append(line);
    };
    // 复制动作走菜单同一实现（transferCurrentToFolder 现读 config），落点即运行态证据。
    const auto copyCheck = [host, append](const QString &tag) {
        QString dest;
        QString error;
        const bool ok = host ? host->transferCurrentToFolder(
                                   QStringLiteral("config/etc/photo_folder_1"), false, &dest, &error)
                             : false;
        append(QStringLiteral("[%1] copy_ok=%2 dest=%3 dest_exists=%4 error=%5\n")
                   .arg(tag, ok ? QStringLiteral("1") : QStringLiteral("0"), dest,
                        (!dest.isEmpty() && QFileInfo::exists(dest)) ? QStringLiteral("1")
                                                                     : QStringLiteral("0"),
                        error));
    };
    const auto grabPage = [this, root, append](const QString &name) {
        const bool ok = grab().save(root + QLatin1Char('/') + name);
        append(QStringLiteral("[shot] %1 ok=%2\n")
                   .arg(name, ok ? QStringLiteral("1") : QStringLiteral("0")));
    };
    // 顺序步骤（每 700ms 一步，走真实控件；模态提示由上面的定时器收掉）。
    auto *steps = new QList<std::function<void()>>;
    steps->append([this]() {
        for (QPushButton *b : findChildren<QPushButton *>(QStringLiteral("navItem")))
            if (b->text().contains(tr("浏览"))) { b->click(); break; }
    });
    steps->append([dump, grabPage]() { dump(QStringLiteral("initial")); grabPage(QStringLiteral("00-initial.png")); });
    steps->append([this, missing]() { m_photoFolder1->setText(missing); });
    steps->append([dump, copyCheck, grabPage]() {
        dump(QStringLiteral("invalid-typed"));
        copyCheck(QStringLiteral("invalid"));
        grabPage(QStringLiteral("01-invalid.png"));
    });
    steps->append([this]() { m_photoFolder1->setText(QString()); });
    steps->append([dump, copyCheck, grabPage]() {
        dump(QStringLiteral("empty"));
        copyCheck(QStringLiteral("empty"));
        grabPage(QStringLiteral("02-empty.png"));
    });
    steps->append([this, dirA]() { m_photoFolder1->setText(dirA); });
    steps->append([dump, copyCheck, grabPage]() {
        dump(QStringLiteral("valid-a"));
        copyCheck(QStringLiteral("valid-a"));
        grabPage(QStringLiteral("03-valid-a.png"));
    });
    steps->append([this, dirB]() { m_photoFolder1->setText(dirB); });
    steps->append([dump, copyCheck, grabPage]() {
        dump(QStringLiteral("valid-b"));
        copyCheck(QStringLiteral("valid-b"));
        grabPage(QStringLiteral("04-valid-b.png"));
    });
    steps->append([this, root]() {
        m_photoFolder1->setText(QString());
        m_probeModalShot = root + QStringLiteral("/05-open-empty.png");
        for (QPushButton *b : m_photoFolder1->parentWidget()->findChildren<QPushButton *>())
            if (b->text() == tr("打开")) { b->click(); break; }
    });
    steps->append([dump]() { dump(QStringLiteral("open-empty")); });
    steps->append([this, root, missing]() {
        m_probeModalShot = root + QStringLiteral("/06-open-missing.png");
        m_photoFolder1->setText(missing);
        QTimer::singleShot(250, this, [this]() {
            for (QPushButton *b : m_photoFolder1->parentWidget()->findChildren<QPushButton *>())
                if (b->text() == tr("打开")) { b->click(); break; }
        });
    });
    steps->append([dump]() { dump(QStringLiteral("open-missing")); });
    steps->append([this, root, dirA]() {
        m_probeModalShot = root + QStringLiteral("/07-open-valid.png");
        m_photoFolder1->setText(dirA);
        QTimer::singleShot(250, this, [this]() {
            for (QPushButton *b : m_photoFolder1->parentWidget()->findChildren<QPushButton *>())
                if (b->text() == tr("打开")) { b->click(); break; }
        });
    });
    steps->append([dump, grabPage]() {
        dump(QStringLiteral("open-valid"));
        grabPage(QStringLiteral("08-final.png"));
    });
    steps->append([this]() { close(); });

    auto *runner = new QTimer(this);
    auto *idx = new int(0);
    runner->setInterval(700);
    connect(runner, &QTimer::timeout, this, [runner, idx, steps]() {
        if (*idx >= steps->size()) {
            runner->stop();
            runner->deleteLater();
            delete steps;
            delete idx;
            return;
        }
        (*steps)[(*idx)++]();
    });
    runner->start();
}

// —— 新进程读回探针（--smoke folderrestore:<root>）——
void SettingsDialog::probeFolderRestore(const QString &root)
{
    QDir().mkpath(root);
    auto *timer = new QTimer(this);
    timer->setSingleShot(true);
    timer->setInterval(900);
    connect(timer, &QTimer::timeout, this, [this, root]() {
        for (QPushButton *b : findChildren<QPushButton *>(QStringLiteral("navItem")))
            if (b->text().contains(tr("浏览"))) { b->click(); break; }
        QTimer::singleShot(600, this, [this, root]() {
            QSettings &s = Config::instance().settings();
            const QString key = QStringLiteral("config/etc/photo_folder_1");
            QFile f(root + QStringLiteral("/folder1-restore.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream ts(&f);
                ts << "edit=" << (m_photoFolder1 ? m_photoFolder1->text() : QStringLiteral("-"))
                   << " stored=" << s.value(key).toString()
                   << " present=" << (s.contains(key) ? 1 : 0)
                   << " status=" << (m_photoFolder1Status ? m_photoFolder1Status->text()
                                                          : QStringLiteral("-"))
                   << "\n";
            }
            grab().save(root + QStringLiteral("/09-restore.png"));
            close();
        });
    });
    timer->start();
}


// —— 验收探针（--smoke viewprobe / viewcancel / vievesc / viewclose / viewsave，
//    见 MainWindow::runSmokeCommand）——
// spec: "key=on+key=off"（+ 分隔：--smoke 用逗号拆命令）。每切换一项立刻 dump
// 一次（tag = step:<key>=<on|off>），最后 dump after / 截图 / 按 closeMode 走
// 真实关闭链路，再 dump after-close（用于三链路回滚取证）。
void SettingsDialog::probeViewLive(const QString &spec, int closeMode, bool thenSave)
{
    // 「失败注入」时 applyLiveCheck 会弹模态 warning，探针要先挂一个自动点掉它的
    // 定时器，否则 exec 卡住、后面的 dump 永远不出。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            // 失败注入的取证：把「未能即时生效」提示原样存一张，再点掉。
            mb->grab().save(QStringLiteral("Temp/view-live-fail.png"));
            if (auto *ok = mb->button(QMessageBox::Ok))
                ok->click();
        }
    });
    autoOk->start();
    // reject / accept 会关窗；探针要在关窗之后继续 dump 回滚结果，所以去掉
    // WA_DeleteOnClose（MainWindow 建这个探针对话框时设的），对象留到进程退出。
    setAttribute(Qt::WA_DeleteOnClose, false);

    const auto dump = [this](const QString &tag) {
        Config &cfg = Config::instance();
        QSettings &s = cfg.settings();
        const auto b = [&s](const char *full) { return s.value(QString::fromLatin1(full)).toBool(); };
        const auto present = [&s](const char *full) { return s.contains(QString::fromLatin1(full)) ? 1 : 0; };
        QString out;
        QTextStream ts(&out);
        ts << "[" << tag << "]\n";
        const struct { const char *key; const char *full; bool getter; } rows[] = {
            { "view/save_zoom_state", "config/view/save_zoom_state", cfg.saveZoomState() },
            { "view/overlay_filename", "config/view/overlay_filename", cfg.overlayFilename() },
            { "view/show_anim_control", "config/view/show_anim_control", cfg.showAnimControl() },
            { "view/show_tooltip", "config/view/show_tooltip", cfg.showTooltip() },
        };
        for (const auto &r : rows) {
            bool checked = false;
            for (PillToggle *t : findChildren<PillToggle *>())
                if (t->property("cfgKey").toString() == QLatin1String(r.key)) {
                    checked = t->isChecked();
                    break;
                }
            ts << r.key
               << " checked=" << (checked ? "true" : "false")
               << " getter=" << (r.getter ? "true" : "false")
               << " stored=" << (b(r.full) ? "true" : "false")
               << " present=" << present(r.full);
            if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
                ts << " runtime=" << host->liveSettingValue(QString::fromLatin1(r.key)).toBool();
            ts << "\n";
        }
        if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget())) {
            ts << "mainwin " << host->viewLiveStateDump() << "\n";
            // 同页回归项 #12/#14/#16：只 dump 落盘值与运行态（getter 在 Config 里
            // 各有实现，这里统一走 liveSettingValue，与设置页显示同一个来源）。
            for (const char *k : { "view/show_side_arrow", "view/show_zoom_control",
                                   "view/exif_small_font" }) {
                const QString key = QString::fromLatin1(k);
                ts << "regress " << key
                   << " stored=" << (b(("config/" + key).toLatin1().constData()) ? "true" : "false")
                   << " present=" << (s.contains(QStringLiteral("config/") + key) ? 1 : 0)
                   << " runtime=" << host->liveSettingValue(key).toBool() << "\n";
            }
        }
        ts << "dialogVisible=" << (isVisible() ? 1 : 0)
           << " note=\""
           << (m_browseLiveNote && m_browseLiveNote->isVisible()
                   ? m_browseLiveNote->text() : QStringLiteral("(hidden)"))
           << "\"\n";
        QFile f(QStringLiteral("Temp/view-live-probe.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write(out.toUtf8());
    };

    const auto clickToggle = [this](const QString &key, bool want) {
        for (PillToggle *t : findChildren<PillToggle *>()) {
            if (t->property("cfgKey").toString() != key)
                continue;
            if (t->isChecked() != want)
                t->click();   // 真实链路：applyLiveCheck → applyLiveSetting → 写盘
            return true;
        }
        return false;
    };

    QTimer::singleShot(400, this, [this, spec, closeMode, thenSave, dump, clickToggle, autoOk]() {
        // 「画面信息」是延后构建页：先进页把视觉开关建出来（与用户点导航同一路径）。
        const auto navs = findChildren<QPushButton *>(QStringLiteral("navItem"));
        for (QPushButton *b : navs) {
            if (b->text().contains(tr("画面信息"))) { b->click(); break; }
        }
        QTimer::singleShot(500, this, [this, spec, closeMode, thenSave, dump, clickToggle, autoOk]() {
            QFile::remove(QStringLiteral("Temp/view-live-probe.txt"));
            dump(QStringLiteral("before"));
            const QStringList items = spec.split(u'+');
            for (const QString &item : items) {
                const int eq = item.indexOf(u'=');
                if (eq < 0)
                    continue;
                const QString key = item.left(eq).trimmed();
                const bool want = item.mid(eq + 1).trimmed() == QLatin1String("on");
                // 悬浮提示的真实行为取证：切到「关」之前先点亮一个系统工具提示，
                // 切换后 dump 出的 tipvis 应为 0（隐藏发生在 applyLiveSetting 里）。
                if (key == QLatin1String("view/show_tooltip") && !want
                    && !QToolTip::isVisible()) {
                    QToolTip::showText(QCursor::pos(), QStringLiteral("probe-tip"), this);
                    dump(QStringLiteral("tip-primed"));
                }
                if (!clickToggle(key, want))
                    dump(QStringLiteral("step-missing:") + item);
                dump(QStringLiteral("step:") + item);
            }
            QTimer::singleShot(600, this, [this, closeMode, thenSave, dump, autoOk]() {
                dump(QStringLiteral("after"));
                grab().save(QStringLiteral("Temp/view-live-settings.png"));
                // 真实关闭链路：1 = footer「取消」钮；2 = Esc 键；3 = 标题栏 ✕（close()）；
                // 4 = footer「保存设置」（accept → 保留）。都落在同一个 reject() / accept()。
                if (closeMode == 1) {
                    for (QPushButton *b : findChildren<QPushButton *>())
                        if (b->text() == tr("取消")) { b->click(); break; }
                } else if (closeMode == 2) {
                    QKeyEvent ev(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
                    QApplication::sendEvent(this, &ev);
                } else if (closeMode == 3) {
                    close();
                } else if (closeMode == 4 || thenSave) {
                    if (m_btnOk)
                        m_btnOk->click();
                }
                if (closeMode != 0 || thenSave) {
                    dump(QStringLiteral("after-close"));
                    autoOk->stop();
                } else {
                    autoOk->stop();
                }
            });
        });
    });
}
