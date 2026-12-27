#include "SettingsDialog.h"
#include "Config.h"
#include "MainWindow.h"
#include "PillToggle.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTextStream>
#include <QTimer>

#include <functional>

// —— 验收探针（--smoke setcfglive:<cfgKey>=on|off）——
// 只走真实控件点击链路（PillToggle::click → chkBind → applyLiveSetting → 写盘），
// 不直接改 QSettings，确保验的是「改开关即时生效」本身。
void SettingsDialog::probeCfgLive(const QString &spec)
{
    const int eq = spec.indexOf(u'=');
    const QString key = eq < 0 ? spec : spec.left(eq).trimmed();
    const QString want = eq >= 0 ? spec.mid(eq + 1).trimmed() : QString();
    QTimer::singleShot(400, this, [this, key, want]() {
        const auto navs = findChildren<QPushButton *>(QStringLiteral("navItem"));
        for (QPushButton *b : navs) {
            if (b->text().contains(tr("渲染与画质"))) {
                b->click();
                break;
            }
        }
        QTimer::singleShot(700, this, [this, key, want]() {
            const auto dump = [this, key](const char *tag) {
                Config &cfg = Config::instance();
                const QString out = QStringLiteral("[%1] key=%2 mode=%3 stored=%4 present=%5\n")
                    .arg(QString::fromLatin1(tag), key)
                    .arg(cfg.rotateSaveMode())
                    .arg(cfg.settings().value(QStringLiteral("config/rotate_save_mode"), 0).toInt())
                    .arg(cfg.settings().contains(QStringLiteral("config/rotate_save_mode")) ? QStringLiteral("1")
                                                                                            : QStringLiteral("0"));
                QFile f(QStringLiteral("Temp/cfg-live-probe.txt"));
                if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                    f.write(out.toUtf8());
            };
            QFile::remove(QStringLiteral("Temp/cfg-live-probe.txt"));
            dump("before");
            if (!want.isEmpty()) {
                for (QComboBox *cb : findChildren<QComboBox *>()) {
                    const int idx = cb->findData(want);
                    if (idx >= 0 && cb->currentIndex() != idx) {
                        cb->setCurrentIndex(idx);   // 真实 currentIndexChanged 链路
                        break;
                    }
                }
            }
            QTimer::singleShot(500, this, [this, dump]() {
                dump("after");
                grab().save(QStringLiteral("Temp/cfg-live-settings.png"));
            });
        });
    });
}

// —— 九页逐项即时化取证探针（--smoke cfgclick:<页名>|<key>=<值>+…）——
// 九页台账收口用：逐项按真实控件链路切换，落一行可核的「控件态 / ini 原始值 /
// present / 运行态 / 是否达到目标态」。开关与下拉统一走绑定表定位，不按文案猜。
void SettingsDialog::probeCfgClick(const QString &spec)
{
    const int bar = spec.indexOf(u'|');
    const QString page = bar < 0 ? QString() : spec.left(bar).trimmed();
    const QStringList items = (bar < 0 ? spec : spec.mid(bar + 1))
                                  .split(u'+', Qt::SkipEmptyParts);

    QTimer::singleShot(350, this, [this, page, items]() {
        if (!page.isEmpty()) {
            // 页名可写文案片段，也可写 0 起的页序号（自动化传中文参数在
            // Windows 命令行上容易踩编码，序号是最稳的定位方式）。
            bool isIndex = false;
            const int idx = page.toInt(&isIndex);
            if (isIndex && idx >= 0 && idx < m_pages.size()) {
                selectPage(idx);
            } else {
                const auto navs = findChildren<QPushButton *>(QStringLiteral("navItem"));
                for (QPushButton *b : navs) {
                    if (b->text().contains(page)) { b->click(); break; }
                }
            }
        }
        QTimer::singleShot(500, this, [this, page, items]() {
            MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
            QString out;
            QTextStream ts(&out);
            int okCount = 0;
            int missCount = 0;
            ts << "[page=" << (page.isEmpty() ? QStringLiteral("(current)") : page)
               << "] items=" << items.size() << "\n";
            for (const QString &raw : items) {
                const int eq = raw.indexOf(u'=');
                if (eq <= 0) {
                    ts << "item=" << raw << " ok=0 reason=bad-spec\n";
                    ++missCount;
                    continue;
                }
                const QString key = raw.left(eq).trimmed();
                const QString want = raw.mid(eq + 1).trimmed();
                QSettings &s = Config::instance().settings();
                const QString full = QStringLiteral("config/") + key;

                bool found = false;
                bool ok = false;
                QString uiState;
                for (const ChkBind &b : m_chkBinds) {
                    if (QString::fromLatin1(b.key) != key)
                        continue;
                    found = true;
                    const bool wantOn = want.compare(QLatin1String("on"), Qt::CaseInsensitive) == 0;
                    if (b.cb->isChecked() != wantOn && b.cb->isEnabled())
                        b.cb->click();   // 真实链路：chkBind → applyLiveCheck → 写盘
                    uiState = QStringLiteral("checked=%1")
                                  .arg(b.cb->isChecked() ? QStringLiteral("true")
                                                         : QStringLiteral("false"));
                    ok = b.cb->isChecked() == wantOn;
                    if (!b.cb->isEnabled())
                        uiState += QStringLiteral(" disabled=1");
                    break;
                }
                if (!found) {
                    for (const ComboBind &b : m_comboBinds) {
                        if (QString::fromLatin1(b.key) != key)
                            continue;
                        found = true;
                        int idx = -1;
                        for (int i = 0; i < b.combo->count(); ++i) {
                            if (b.combo->itemData(i, Qt::UserRole).toString() == want) {
                                idx = i;
                                break;
                            }
                        }
                        for (int i = 0; idx < 0 && i < b.combo->count(); ++i) {
                            if (b.combo->itemText(i) == want) {
                                idx = i;
                                break;
                            }
                        }
                        const int asIndex = want.toInt();
                        if (idx < 0 && asIndex >= 0 && asIndex < b.combo->count())
                            idx = asIndex;
                        if (idx >= 0 && b.combo->currentIndex() != idx)
                            b.combo->setCurrentIndex(idx);
                        uiState = QStringLiteral("idx=%1 data=\"%2\"")
                                      .arg(b.combo->currentIndex())
                                      .arg(b.combo->currentData().toString());
                        ok = idx >= 0 && b.combo->currentIndex() == idx;
                        break;
                    }
                }
                // 三类不挂在 m_chkBinds / m_comboBinds 上的行，按各自锚点补上：
                // 主题（独立成员下拉）、查看器右键菜单（appMenuId 属性）、
                // Windows 集成右键开关（accessibleName = "ctxmenu.<leaf>"）。
                if (!found && key == QLatin1String("theme") && m_themeCombo) {
                    found = true;
                    int idx = -1;
                    for (int i = 0; i < m_themeCombo->count(); ++i) {
                        if (m_themeCombo->itemData(i).toString() == want) { idx = i; break; }
                    }
                    if (idx < 0)
                        idx = want.toInt();
                    if (idx >= 0 && idx < m_themeCombo->count()
                        && m_themeCombo->currentIndex() != idx)
                        m_themeCombo->setCurrentIndex(idx);
                    uiState = QStringLiteral("idx=%1 data=\"%2\"")
                                  .arg(m_themeCombo->currentIndex())
                                  .arg(m_themeCombo->currentData().toString());
                    ok = idx >= 0 && m_themeCombo->currentIndex() == idx;
                }
                if (!found && key.startsWith(QLatin1String("appmenu/"))) {
                    const QString id = key.mid(8);
                    const bool wantOn = want.compare(QLatin1String("on"), Qt::CaseInsensitive) == 0;
                    for (PillToggle *t : findChildren<PillToggle *>()) {
                        if (t->property("appMenuId").toString() != id)
                            continue;
                        found = true;
                        if (t->isChecked() != wantOn && t->isEnabled())
                            t->click();   // 真实链路：appMenuId 绑定 → 写盘 + 预览刷新
                        uiState = QStringLiteral("checked=%1")
                                      .arg(t->isChecked() ? QStringLiteral("true")
                                                          : QStringLiteral("false"));
                        ok = t->isChecked() == wantOn;
                        if (!t->isEnabled())
                            uiState += QStringLiteral(" disabled=1");
                        break;
                    }
                }
                if (!found && key.startsWith(QLatin1String("ctxmenu/"))) {
                    const QString acc = QStringLiteral("ctxmenu.") + key.mid(8);
                    const bool wantOn = want.compare(QLatin1String("on"), Qt::CaseInsensitive) == 0;
                    for (PillToggle *t : findChildren<PillToggle *>()) {
                        if (t->accessibleName() != acc)
                            continue;
                        found = true;
                        if (t->isChecked() != wantOn && t->isEnabled())
                            t->click();   // 真实链路：壳扩展同键写入
                        uiState = QStringLiteral("checked=%1")
                                      .arg(t->isChecked() ? QStringLiteral("true")
                                                          : QStringLiteral("false"));
                        ok = t->isChecked() == wantOn;
                        if (!t->isEnabled())
                            uiState += QStringLiteral(" disabled=1");
                        break;
                    }
                }
                if (!found) {
                    ts << "item=" << key << " ok=0 reason=not-built-or-missing\n";
                    ++missCount;
                    continue;
                }
                const QVariant runtime = host ? host->liveSettingValue(key) : QVariant();
                ts << "item=" << key << " " << uiState << " want=" << want
                   << " stored=\"" << s.value(full).toString() << "\""
                   << " present=" << (s.contains(full) ? 1 : 0)
                   << " runtime="
                   << (runtime.isValid() ? QStringLiteral("\"") + runtime.toString()
                                                         + QStringLiteral("\"")
                                         : QStringLiteral("(n/a)"))
                   << " ok=" << (ok ? 1 : 0) << "\n";
                okCount += ok ? 1 : 0;
            }
            ts << "[after] ok=" << okCount << " missing=" << missCount << "\n";
            ts.flush();
            QFile f(QStringLiteral("Temp/cfgclick-probe.txt"));
            if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                f.write(out.toUtf8());
            grab().save(QStringLiteral("Temp/cfgclick-settings.png"));
        });
    });
}

// —— 验收探针（--smoke switchprobe:<cfgKey>=on|off[:page]）——
// 2026-11-21 启动恢复单新增：与 setcfglive 同一条真实链路（PillToggle::click →
// chkBind → applyLiveSetting → 写盘），但 getter 与配置键由调用方给，不写死键。
// 通用页（page=0）先切页再点，保证量到的是用户看到的那一行。
void SettingsDialog::probeOneSwitch(const QString &key, bool want,
                                    const std::function<bool()> &getter,
                                    const QString &outFile)
{
    QTimer::singleShot(400, this, [this, key, want, getter, outFile]() {
        selectPage(0);   // 启动恢复开关在「通用」页
        QTimer::singleShot(600, this, [this, key, want, getter, outFile]() {
            QFile::remove(outFile);
            // dump 不绑 this：close() 后对话框会被 WA_DeleteOnClose 销毁，
            // 收尾那条「关窗不回滚」还要读配置真值。
            const auto dump = [key, getter, outFile, guard = QPointer<SettingsDialog>(this)]
                              (const char *tag) {
                PillToggle *t = nullptr;
                if (guard) {
                    for (PillToggle *cand : guard->findChildren<PillToggle *>()) {
                        if (cand->property("cfgKey").toString() == key) {
                            t = cand;
                            break;
                        }
                    }
                }
                QSettings &s = Config::instance().settings();
                QFile f(outFile);
                if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                    QTextStream ts(&f);
                    ts << '[' << tag << "] key=" << key
                       << " found=" << (t ? 1 : 0)
                       << " checked=" << ((t && t->isChecked()) ? "true" : "false")
                       << " getter=" << (getter() ? "true" : "false")
                       << " stored="
                       << (s.contains(key) ? s.value(key).toString() : QStringLiteral("<absent>"))
                       << " present=" << (s.contains(key) ? 1 : 0)
                       << '\n';
                }
            };
            dump("before");
            PillToggle *t = nullptr;
            for (PillToggle *cand : findChildren<PillToggle *>()) {
                if (cand->property("cfgKey").toString() == key) {
                    t = cand;
                    break;
                }
            }
            if (t && t->isChecked() != want) {
                t->click();   // 真实点击链路：PillToggle::click → 写盘
            }
            QTimer::singleShot(500, this, [this, dump]() {
                dump("after-click");
                grab().save(QStringLiteral("Temp/restore-switch-settings.png"));
                // 不点「保存设置」直接关：即时化语义下已写盘的值不应回滚
                close();
                QTimer::singleShot(400, qApp, [dump]() { dump("after-close-no-save"); });
            });
        });
    });
}

// —— 验收探针（--smoke keyreset）——
void SettingsDialog::probeResetDefaults()
{
    // footer「恢复默认」→「是否要初始化设置？」自动答「是」→ 回默认值；
    // 再按真实「确定」链路写盘并 accept（accept 不走快照回滚）。
    QTimer::singleShot(400, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (auto *yes = mb->button(QMessageBox::Yes))
                yes->click();
        }
    });
    if (m_btnReset)
        m_btnReset->click();
    onAccepted();
    accept();
}

// 页面别名只映射到登记时的稳定名称。数字索引保留给旧的截图脚本。
int SettingsDialog::probePageIndex(const QString &key) const
{
    const QString name = key.trimmed().toLower();
    bool numeric = false;
    const int index = name.toInt(&numeric);
    if (numeric)
        return (index >= 0 && index < m_tabs.size()) ? index : -1;
    static const QHash<QString, QString> aliases = {
        { QStringLiteral("assoc"), QStringLiteral("windows") },
        { QStringLiteral("context"), QStringLiteral("windows") },
        { QStringLiteral("bookmark"), QStringLiteral("browse") },
        { QStringLiteral("misc"), QStringLiteral("general") },
        { QStringLiteral("language"), QStringLiteral("general") },
        { QStringLiteral("image"), QStringLiteral("render") },
        { QStringLiteral("theme"), QStringLiteral("appearance") }
    };
    const QString id = aliases.value(name, name);
    for (int i = 0; i < m_tabs.size(); ++i) {
        if (m_tabs.at(i)->property("settingsPageId").toString() == id)
            return i;
    }
    return -1;
}

void SettingsDialog::probeResetPage(int page)
{
    if (page < 0 || page >= m_tabs.size())
        return;
    selectPage(page);
    QTimer::singleShot(400, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (auto *yes = mb->button(QMessageBox::Yes))
                yes->click();
        }
    });
    onResetPage();
}

// —— 验收探针（--smoke settingsgeo:<page>:<W>x<H>[:bottom][:fold]）——
// 最小窗口验收：先把窗口摆到指定尺寸，再切页，保证页面在紧凑档布局下重建/重排；
// 「:bottom」再加一步滚到页底，「:fold」点开「支持的格式」折叠体（Windows 集成页）。
void SettingsDialog::probePageAtSize(int page, int w, int h, bool toBottom,
                                     bool expandFormats)
{
    if (page < 0 || page >= m_tabs.size())
        return;
    if (w > 0 && h > 0)
        resize(w, h);
    QTimer::singleShot(300, this, [this, page, toBottom, expandFormats]() {
        selectPage(page);
        if (expandFormats && m_formatsToggleBtn && m_formatsFoldBody
            && !m_formatsFoldBody->isVisible())
            m_formatsToggleBtn->click();
        if (!toBottom || !m_stack)
            return;
        QTimer::singleShot(250, this, [this]() {
            if (auto *sa = qobject_cast<QScrollArea *>(m_stack->currentWidget()))
                sa->verticalScrollBar()->setValue(sa->verticalScrollBar()->maximum());
        });
    });
}


// —— 验收探针（--smoke settingscombo，见 MainWindow::runSmokeCommand）——
void SettingsDialog::probeOpenCombo(int page, int index)
{
    if (page < 0 || page >= m_tabs.size())
        return;
    selectPage(page);
    QTimer::singleShot(500, this, [this, index]() {
        QList<QComboBox *> combos;
        for (QComboBox *c : findChildren<QComboBox *>()) {
            if (c->isVisible()) {
                combos << c;
            }
        }
        // 清单落盘：索引是「可见下拉」的创建顺序，换顺序时应以这份清单为准
        if (QFile f(QStringLiteral("Temp/settings-combos.txt")); f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream ts(&f);
            for (int i = 0; i < combos.size(); ++i) {
                ts << i << ": current=\"" << combos.at(i)->currentText()
                   << "\" items=" << combos.at(i)->count() << "\n";
            }
        }
        if (index >= 0 && index < combos.size()) {
            combos.at(index)->showPopup();
        }
    });
}

void SettingsDialog::probeTileStoreClear(const QString &out)
{
    QTimer::singleShot(400, this, [this, out]() {
        ensureAllPagesBuilt();
        auto *btn = findChild<QPushButton *>(QStringLiteral("tileStoreClear"));
        if (btn && btn->isEnabled()) {
            btn->click();   // 生产槽：Background 车道 wipeAll + queued 回填
        }
        QTimer::singleShot(2200, this, [this, out]() {
            QFile f(out);
            if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
                f.write((m_tileUsageLabel ? m_tileUsageLabel->text() : tr("<no-label>"))
                            .toUtf8());
            }
        });
    });
}

void SettingsDialog::probeTileStoreToggle(bool on)
{
    QTimer::singleShot(400, this, [this, on]() {
        ensureAllPagesBuilt();
        const auto toggles = findChildren<PillToggle *>();
        for (PillToggle *t : toggles) {
            // cfgKey 由 addSwitchRow 写入，是生产拨动链路绑定的同一份键。
            if (t->property("cfgKey").toString() == QLatin1String("imageproc/tile_store")) {
                if (t->isChecked() != on) {
                    t->setChecked(on);   // 触发 PillToggle::toggled → applyLiveCheck
                }
                return;
            }
        }
    });
}

void SettingsDialog::probeCtxToggle(const QString &leaf)
{
    QTimer::singleShot(400, this, [this, leaf]() {
        selectPage(probePageIndex(QStringLiteral("windows")));
        QTimer::singleShot(400, this, [this, leaf]() {
            const QString want = QStringLiteral("ctxmenu.") + leaf;
            const auto toggles = findChildren<PillToggle *>();
            for (PillToggle *t : toggles) {
                if (t->accessibleName() == want) {
                    t->click();
                    return;
                }
            }
        });
    });
}

// 本任务验收探针（--smoke appmenu:<id>[,<id>…]）：切到上下文菜单页后依次点击
// 应用内右键菜单可见性开关（appMenuId），驱动「父关子灰 /
// 组关整树灰 / 父开全量」等状态；--smoke appmenureset 点「恢复默认菜单」。
// 同样走真实 PillToggle::toggled / clicked → 写盘链路。
void SettingsDialog::probeAppMenuToggle(const QString &ids)
{
    QTimer::singleShot(400, this, [this, ids]() {
        selectPage(m_appMenuPageIndex);
        QTimer::singleShot(400, this, [this, ids]() {
            const QStringList list = ids.split(u',');
            for (const QString &raw : list) {
                const QString want = raw.trimmed();
                for (PillToggle *t : findChildren<PillToggle *>()) {
                    if (t->property("appMenuId").toString() == want) {
                        t->click();
                        break;
                    }
                }
            }
        });
    });
}

void SettingsDialog::probeAppMenuReset()
{
    QTimer::singleShot(400, this, [this]() {
        selectPage(m_appMenuPageIndex);
        QTimer::singleShot(400, this, [this]() {
            if (auto *btn = findChild<QPushButton *>(QStringLiteral("btnResetAppMenu"))) {
                btn->click();
            }
        });
    });
}

// probeAppMenuPageGrab（--smoke ctxsettings:<out>）：切到上下文菜单页后把
// 整页内容 grab 落盘（长图，不受滚动视口裁剪）。页面按本任务的
// btnResetAppMenu 标记定位，不依赖页序号。
void SettingsDialog::probeAppMenuPageGrab(const QString &out)
{
    QTimer::singleShot(400, this, [this, out]() {
        selectPage(m_appMenuPageIndex);
        QTimer::singleShot(400, this, [this, out]() {
            auto *scroll = qobject_cast<QScrollArea *>(m_appMenuOutline);
            if (scroll && scroll->widget()) {
                scroll->widget()->grab().save(out);
            }
            QCoreApplication::quit();
        });
    });
}

void SettingsDialog::probeSettingsIO(const QString &steps)
{
    QFile log(QStringLiteral("Temp/setio-probe.txt"));
    if (!log.open(QIODevice::Append | QIODevice::Text))
        return;
    QTextStream ts(&log);
    const QStringList parts = steps.split(QLatin1Char('+'), Qt::SkipEmptyParts);
    for (const QString &rawPart : parts) {
        const QString step = rawPart.trimmed();
        QString result;
        if (step == QLatin1String("page")) {
            selectPage(probePageIndex(QStringLiteral("general")));
            result = QStringLiteral("ok=1 ini=%1 portable=%2")
                         .arg(settingsIniPath())
                         .arg(Config::instance().isPortable() ? 1 : 0);
        } else if (step == QLatin1String("bottom")) {
            // 滚到当前页底部：通用页末尾才是「设置备份」，不滚下去截图看不全两个按钮。
            // 当前页本身就是一个 QScrollArea（页内容挂在它的 widget() 上）。
            if (m_stack) {
                if (auto *sa = qobject_cast<QScrollArea *>(m_stack->currentWidget()))
                    sa->verticalScrollBar()->setValue(sa->verticalScrollBar()->maximum());
            }
            result = QStringLiteral("ok=1");
        } else if (step.startsWith(QLatin1String("export|"))) {
            const QString path = step.mid(7);
            QString err;
            const bool ok = exportSettingsTo(path, &err);
            showSettingsToast(ok ? pageSetioTr("设置已导出") : pageSetioTr("导出失败"), ok);
            result = QStringLiteral("ok=%1 path=%2 err=%3").arg(ok ? 1 : 0).arg(path, err);
        } else if (step.startsWith(QLatin1String("import|"))) {
            const QString path = step.mid(7);
            const bool ok = importSettingsPath(path);
            result = QStringLiteral("ok=%1 path=%2").arg(ok ? 1 : 0).arg(path);
        } else if (step.startsWith(QLatin1String("grab|"))) {
            const bool ok = grab().save(step.mid(5));
            result = QStringLiteral("ok=%1 out=%2").arg(ok ? 1 : 0).arg(step.mid(5));
        } else {
            result = QStringLiteral("ok=0 err=未知步骤");
        }
        ts << "step=" << step << ' ' << result << '\n';
        ts.flush();
    }
}
