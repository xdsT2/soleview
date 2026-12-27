#include "SettingsDialog.h"
#include "Config.h"
#include "DecodeService.h"
#include "MainWindow.h"
#include "PillToggle.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTextStream>
#include <QTimer>

// —— 验收探针（--smoke iprobe / ipcancel / ipesc / ipclose / ipsave，
//    见 MainWindow::runSmokeCommand）——
// spec: "strong_sharpen=on+cache_image=off+cache_size=64+align_top_when_large=off"
// （+ 分隔：--smoke 用逗号拆命令）。每项走真实控件链路：
// PillToggle::click → applyLiveCheck → applyLiveSetting → 写盘；数值框 setValue →
// applyCacheSizeLive → applyLiveSetting → 写盘。每切一项 dump 一次，最后按 closeMode
// 走真实关闭链路再 dump after-close，用于三链路回滚取证。
void SettingsDialog::probeImageProcLive(const QString &spec, int closeMode, bool thenSave)
{
    // 失败注入会弹模态 warning：探针先挂自动点掉它的定时器，顺带留一张提示原文。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            mb->grab().save(QStringLiteral("Temp/ip-live-fail.png"));
            if (auto *ok = mb->button(QMessageBox::Ok))
                ok->click();
        }
    });
    autoOk->start();
    setAttribute(Qt::WA_DeleteOnClose, false);   // 关窗后还要 dump 回滚结果

    const auto dump = [this](const QString &tag) {
        Config &cfg = Config::instance();
        QSettings &s = cfg.settings();
        const auto stored = [&s](const char *full) {
            return s.value(QString::fromLatin1(full)).toBool() ? "true" : "false";
        };
        const auto present = [&s](const char *full) {
            return s.contains(QString::fromLatin1(full)) ? 1 : 0;
        };
        QString out;
        QTextStream ts(&out);
        ts << "[" << tag << "]\n";
        const struct { const char *key; const char *full; QString getter; } rows[] = {
            { "imageproc/strong_sharpen", "config/imageproc/strong_sharpen",
              cfg.strongSharpen() ? QStringLiteral("true") : QStringLiteral("false") },
            { "imageproc/cache_image", "config/imageproc/cache_image",
              cfg.cacheNextImage() ? QStringLiteral("true") : QStringLiteral("false") },
            { "imageproc/cache_size_mb", "config/imageproc/cache_size_mb",
              QString::number(cfg.cacheSizeMb()) },
            { "imageproc/align_top_when_large", "config/imageproc/align_top_when_large",
              cfg.alignTopWhenLarge() ? QStringLiteral("true") : QStringLiteral("false") },
        };
        for (const auto &r : rows) {
            QString checked = QStringLiteral("na");
            for (PillToggle *t : findChildren<PillToggle *>()) {
                if (t->property("cfgKey").toString() == QLatin1String(r.key)) {
                    checked = t->isChecked() ? QStringLiteral("true") : QStringLiteral("false");
                    break;
                }
            }
            if (QLatin1String(r.key) == QLatin1String("imageproc/cache_size_mb") && m_cacheSize)
                checked = QString::number(m_cacheSize->value());
            ts << r.key << " checked=" << checked
               << " getter=" << r.getter
               << " stored=" << stored(r.full)
               << " present=" << present(r.full);
            if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
                ts << " runtime=" << host->liveSettingValue(QString::fromLatin1(r.key)).toString();
            ts << "\n";
        }
        if (MainWindow *host = qobject_cast<MainWindow *>(parentWidget()))
            ts << "mainwin " << host->imageProcLiveStateDump() << "\n";
        ts << "dialogVisible=" << (isVisible() ? 1 : 0) << " note=\""
           << (m_imageProcLiveNote && m_imageProcLiveNote->isVisible()
                   ? m_imageProcLiveNote->text() : QStringLiteral("(hidden)"))
           << "\"\n";
        QFile f(QStringLiteral("Temp/ip-live-probe.txt"));
        if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            f.write(out.toUtf8());
    };

    QTimer::singleShot(400, this, [this, spec, closeMode, thenSave, dump, autoOk]() {
        // 四项分居「渲染与画质」（#20）与「缓存与载入」（#21/#22）、「浏览」（#23）：
        // 先补齐全部页再切到「缓存与载入」，保证 status line 截图与所有控件都已在位。
        ensureAllPagesBuilt();
        int pageIdx = -1;
        for (int i = 0; i < m_pageTitles.size(); ++i) {
            if (m_pageTitles.at(i).contains(tr("缓存与载入"))) {
                pageIdx = i;
                break;
            }
        }
        if (pageIdx >= 0)
            selectPage(pageIdx);
        QTimer::singleShot(500, this, [this, spec, closeMode, thenSave, dump, autoOk]() {
            QFile::remove(QStringLiteral("Temp/ip-live-probe.txt"));
            dump(QStringLiteral("before"));
            const QStringList items = spec.split(u'+');
            for (const QString &item : items) {
                const int eq = item.indexOf(u'=');
                if (eq < 0)
                    continue;
                const QString key0 = item.left(eq).trimmed();
                // 允许简写：cache_size → imageproc/cache_size_mb；其余无页前缀时补 imageproc/。
                QString key = key0;
                if (key == QLatin1String("cache_size"))
                    key = QStringLiteral("imageproc/cache_size_mb");
                else if (!key.contains(u'/'))
                    key = QStringLiteral("imageproc/") + key;
                const QString value = item.mid(eq + 1).trimmed();
                if (key == QLatin1String("imageproc/cache_size_mb")) {
                    // setValue 会同步发 valueChanged → applyCacheSizeLive（真实链路）；
                    // keyboardTracking=false 只影响键入过程，不影响程序化赋值。
                    if (m_cacheSize)
                        m_cacheSize->setValue(value.toInt());
                } else {
                    const bool want = value == QLatin1String("on");
                    for (PillToggle *t : findChildren<PillToggle *>()) {
                        if (t->property("cfgKey").toString() != key)
                            continue;
                        if (t->isChecked() != want)
                            t->click();   // 真实链路
                        break;
                    }
                }
                dump(QStringLiteral("step:") + item);
            }
            // 预读是异步的（单飞解码）：留一段时间让「打开后真的读了相邻图」
            // 在 cache_insert / preload_start 日志里落下来。
            QTimer::singleShot(1500, this, [this, closeMode, thenSave, dump, autoOk]() {
                dump(QStringLiteral("after"));
                grab().save(QStringLiteral("Temp/ip-live-settings.png"));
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
                }
                autoOk->stop();
            });
        });
    });
}

// —— 验收探针（--smoke iprobe:<k=v+k=v> / ipstep:<k=v+…> / ipclose:<mode>）——
// 全走真实控件链路：下拉 currentIndexChanged → applyLiveCombo → applyLiveSetting
// → 写盘；开关 → applyLiveCheck。不直接改 QSettings，验的是「切一下即时生效」本身。
void SettingsDialog::probeImgProcDump(const QString &tag)
{
    // 一行一档：「控件当前值 / ini 原始值 / 主窗口运行态」，外加主窗运行态串与
    // 三条页内状态行的可见性与文案——验收看的是「画面/运行态真的变了」。
    const QSettings &s = Config::instance().settings();
    MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
    QString outPath = qEnvironmentVariable("SOLEVIEW_PROBE_OUT");
    if (outPath.isEmpty())
        outPath = qEnvironmentVariable("QUIKVIEW_PROBE_OUT",
                                       QStringLiteral("Temp/imgproc-live-probe.txt"));
    QFile f(outPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return;
    QTextStream ts(&f);
    ts << "[" << tag << "]\n";
    const struct { const char *key; const char *full; } rows[] = {
        { "imageproc/interpolate", "config/imageproc/interpolate" },
        { "imageproc/preview_mode", "config/imageproc/preview_mode" },
        { "imageproc/pageturn_fx", "config/imageproc/pageturn_fx" },
        { "imageproc/gif_transparent", "config/imageproc/gif_transparent" },
        { "imageproc/canvas_bg", "config/imageproc/canvas_bg" },
    };
    for (const auto &r : rows) {
        const QString key = QString::fromLatin1(r.key);
        QString ui = QStringLiteral("(unbuilt)");
        for (const LiveCombo &item : m_liveCombos)
            if (item.key == key)
                ui = item.combo->currentData().toString();
        for (const LiveCheck &item : m_liveChecks)
            if (key == QString::fromLatin1(item.key))
                ui = item.cb->isChecked() ? QStringLiteral("on") : QStringLiteral("off");
        ts << key << " ui=" << ui
           << " ini=\"" << s.value(QString::fromLatin1(r.full)).toString() << "\""
           << " present=" << (s.contains(QString::fromLatin1(r.full)) ? 1 : 0);
        if (host)
            ts << " runtime=\"" << host->liveSettingValue(key).toString() << "\"";
        ts << "\n";
    }
    if (host)
        ts << "mainwin " << host->imageProcLiveStateDump() << "\n";
    for (const QLabel *n : { m_imageProcLiveNote, m_viewLiveNote, m_browseLiveNote })
        ts << "note[" << (n && n->isVisible() ? "shown" : "hidden") << "]=\""
           << (n ? n->text() : QString()) << "\"\n";
    ts << "dialogVisible=" << (isVisible() ? 1 : 0) << "\n";
}

// #96：四档「性能预算」+ 缓存大小联动的自动化取证探针。
// 每步一行，字段口径：
//   step=<原样 step>  tier=<下拉当前 data>  cache=<数值框当前值>
//   ini_tier / ini_cache = QSettings 原始值（present=0 表示从未落盘）
//   cfg_tier / cfg_cache = Config getter（cfg_tier=-1 即「自动」）
//   ledger_main_mb / ledger_inflight_mb = 账本当前档位（按本机物理内存自动选档）
//   runtime_cache = 主窗口运行态真实值（ImageCache 淘汰水位）
void SettingsDialog::probePerfBudget(const QString &spec)
{
    // 下发失败会弹模态 warning：挂一个自动点掉它的定时器，否则后续 dump 出不来。
    // 「取消关闭」若撞上「保存更改？」确认框（意外出现草稿），点「不保存」继续，
    // 否则 box.exec() 会把整个用例挂到超时。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, []() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            if (auto *ok = mb->button(QMessageBox::Ok)) {
                ok->click();
                return;
            }
            const auto buttons = mb->buttons();
            for (QAbstractButton *b : buttons) {
                if (mb->buttonRole(b) == QMessageBox::DestructiveRole) {
                    b->click();
                    return;
                }
            }
        }
    });
    autoOk->start();
    // 关窗（取消）后还要 dump 回滚结果：对象留到进程退出。
    setAttribute(Qt::WA_DeleteOnClose, false);

    QTimer::singleShot(400, this, [this, spec]() {
        ensureAllPagesBuilt();
        int pageIdx = -1;
        for (int i = 0; i < m_pageTitles.size(); ++i) {
            if (m_pageTitles.at(i).contains(tr("缓存与载入"))) {
                pageIdx = i;
                break;
            }
        }
        if (pageIdx >= 0)
            selectPage(pageIdx);
        QTimer::singleShot(500, this, [this, spec]() {
            QString outPath = qEnvironmentVariable("SOLEVIEW_PROBE_OUT");
            if (outPath.isEmpty())
                outPath = qEnvironmentVariable("QUIKVIEW_PROBE_OUT",
                                               QStringLiteral("Temp/perfbudget-probe.txt"));
            QFile::remove(outPath);
            const auto dump = [this, outPath](const QString &step) {
                MainWindow *host = qobject_cast<MainWindow *>(parentWidget());
                const QSettings &s = Config::instance().settings();
                const MemoryBudgetLedger::Limits lim =
                    DecodeService::instance().ledger().limits();
                QFile f(outPath);
                if (!f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                    return;
                QTextStream ts(&f);
                const QString tierKey = QStringLiteral("config/imageproc/perf_budget");
                const QString cacheKey = QStringLiteral("config/imageproc/cache_size_mb");
                ts << "step=" << step
                   << " tier=" << (m_perfBudget ? m_perfBudget->currentData().toString()
                                                : QStringLiteral("(unbuilt)"))
                   << " cache=" << (m_cacheSize ? QString::number(m_cacheSize->value())
                                                : QStringLiteral("(unbuilt)"))
                   << " ini_tier=\"" << s.value(tierKey).toString() << "\""
                   << " ini_tier_present=" << (s.contains(tierKey) ? 1 : 0)
                   << " ini_cache=\"" << s.value(cacheKey).toString() << "\""
                   << " ini_cache_present=" << (s.contains(cacheKey) ? 1 : 0)
                   << " cfg_tier=" << Config::instance().perfBudgetTier()
                   << " cfg_cache=" << Config::instance().cacheSizeMb()
                   << " ledger_main_mb=" << (lim.mainCacheBytes / (1024 * 1024))
                   << " ledger_inflight_mb=" << (lim.inFlightBytes / (1024 * 1024));
                if (host)
                    ts << " runtime_cache="
                       << host->liveSettingValue(QStringLiteral("imageproc/cache_size_mb"))
                              .toString()
                       << " runtime_tier="
                       << host->liveSettingValue(QStringLiteral("imageproc/perf_budget"))
                              .toString();
                ts << "\n";
            };
            dump(QStringLiteral("initial"));
            for (const QString &raw : spec.split(u'+', Qt::SkipEmptyParts)) {
                const QString item = raw.trimmed();
                const int eq = item.indexOf(u'=');
                const QString op = eq < 0 ? item : item.left(eq).trimmed();
                const QString arg = eq < 0 ? QString() : item.mid(eq + 1).trimmed();
                if (op == QLatin1String("tier") && m_perfBudget) {
                    const int idx = m_perfBudget->findData(arg);
                    if (idx >= 0)
                        m_perfBudget->setCurrentIndex(idx);   // 真实链路：currentIndexChanged
                } else if (op == QLatin1String("cache") && m_cacheSize) {
                    bool ok = false;
                    const int mb = arg.toInt(&ok);
                    if (ok)
                        m_cacheSize->setValue(mb);   // 真实链路：valueChanged → applyCacheSizeLive
                } else if (op == QLatin1String("save")) {
                    // 走「保存设置」真实链路（accept）。必须放在最后一步：accept 会关窗并
                    // 因 WA_DeleteOnClose 销毁本对象，之后不能再 dump。
                    if (m_btnOk)
                        m_btnOk->click();
                    return;
                } else if (op == QLatin1String("close")) {
                    // 走「取消」真实链路（reject）：挡位与缓存大小必须一起回到进入设置时
                    // 的基线，不能留「档位保留、缓存回滚」的半状态。切档/改缓存都是
                    // 即时项，无待保存草稿时 reject 不弹确认框；关窗后仍然 dump。
                    reject();
                    dump(QStringLiteral("after-close"));
                    return;
                }
                dump(item);
            }
        });
    });
}

void SettingsDialog::probeImgProcApply(const QString &spec)
{
    const auto pageFor = [this](const QString &key) {
        if (key == QLatin1String("imageproc/pageturn_fx"))
            return tr("浏览");
        if (key == QLatin1String("imageproc/gif_transparent")
            || key == QLatin1String("imageproc/canvas_bg"))
            return tr("画面信息");
        if (key == QLatin1String("dock/style"))
            return tr("底栏与工具栏");
        // 拆页后原「图像处理」分两页：插值 / 强锐化在「渲染与画质」，
        // 预读 / 缓存 / 性能预算在「缓存与载入」。
        if (key == QLatin1String("imageproc/interpolate")
            || key == QLatin1String("imageproc/strong_sharpen"))
            return tr("渲染与画质");
        return tr("缓存与载入");
    };
    // 涉及的页先点开（延后构建页与用户点导航同一条路径）。
    QStringList pages;
    for (const QString &item : spec.split(u'+')) {
        const int eq = item.indexOf(u'=');
        if (eq < 0)
            continue;
        const QString p = pageFor(item.left(eq).trimmed());
        if (!pages.contains(p))
            pages << p;
    }
    for (const QString &p : pages) {
        for (QPushButton *b : findChildren<QPushButton *>(QStringLiteral("navItem"))) {
            if (b->text().contains(p)) {
                b->click();
                break;
            }
        }
    }
    for (const QString &item : spec.split(u'+')) {
        if (item.trimmed().isEmpty())
            continue;
        const int eq = item.indexOf(u'=');
        if (eq < 0)
            continue;
        const QString key = item.left(eq).trimmed();
        const QString want = item.mid(eq + 1).trimmed();
        bool acted = false;
        for (LiveCombo &lc : m_liveCombos) {
            if (lc.key != key)
                continue;
            const int idx = lc.combo->findData(want);
            if (idx >= 0 && lc.combo->currentIndex() != idx)
                lc.combo->setCurrentIndex(idx);   // 真实链路：currentIndexChanged
            acted = true;
            break;
        }
        if (!acted) {
            for (PillToggle *t : findChildren<PillToggle *>()) {
                if (t->property("cfgKey").toString() != key)
                    continue;
                const bool on = want == QLatin1String("on") || want == QLatin1String("1");
                if (t->isChecked() != on)
                    t->click();   // 真实链路：applyLiveCheck
                acted = true;
                break;
            }
        }
        probeImgProcDump(acted ? QStringLiteral("step:") + key + QStringLiteral("=") + want
                               : QStringLiteral("step-missing:") + item);
    }
}

void SettingsDialog::probeImgProcLive(const QString &spec, const QString &closeMode)
{
    // 失败注入会弹模态 warning：挂一个自动点掉它的定时器，否则后面 dump 出不来。
    auto *autoOk = new QTimer(this);
    autoOk->setInterval(120);
    connect(autoOk, &QTimer::timeout, this, [this]() {
        if (auto *mb = qobject_cast<QMessageBox *>(QApplication::activeModalWidget())) {
            mb->grab().save(QStringLiteral("Temp/imgproc-live-fail.png"));
            if (auto *ok = mb->button(QMessageBox::Ok))
                ok->click();
        }
    });
    autoOk->start();

    // 一条命令跑完整链路：切档 → 当屏 dump + 画布像素截图 → 按方式关窗 →
    // 关窗后再 dump（用主窗口指针，避开 WA_DeleteOnClose 把 this 销毁）。
    QObject *keepAlive = new QObject(qApp);   // 关窗后仍存活的上下文
    QPointer<MainWindow> host = qobject_cast<MainWindow *>(parentWidget());
    QPointer<QTimer> autoOkGuard(autoOk);
    QTimer::singleShot(400, this, [this, spec]() {
        QString probeOut = qEnvironmentVariable("SOLEVIEW_PROBE_OUT");
        if (probeOut.isEmpty())
            probeOut = qEnvironmentVariable("QUIKVIEW_PROBE_OUT",
                                            QStringLiteral("Temp/imgproc-live-probe.txt"));
        if (!QFile::exists(probeOut))
            probeImgProcDump(QStringLiteral("before-open"));
        if (!spec.isEmpty())
            probeImgProcApply(spec);
    });
    // 可选动作（翻页 / 旋转这类要看画面的场景）：SOLEVIEW_PROBE_ACTIONS=next,rotateright
    QTimer::singleShot(700, this, [this, host]() {
        QString acts = qEnvironmentVariable("SOLEVIEW_PROBE_ACTIONS");
        if (acts.isEmpty())
            acts = qEnvironmentVariable("QUIKVIEW_PROBE_ACTIONS");
        if (!host || acts.isEmpty())
            return;
        for (const QString &a : acts.split(u','))
            if (!a.trimmed().isEmpty())
                host->runSmokeCommand(a.trimmed());
    });
    QTimer::singleShot(1500, this, [this, closeMode, host, autoOk]() {
        probeImgProcDump(QStringLiteral("before-close"));
        QString shot = qEnvironmentVariable("SOLEVIEW_PROBE_SHOT");
        if (shot.isEmpty())
            shot = qEnvironmentVariable("QUIKVIEW_PROBE_SHOT");
        if (!shot.isEmpty())
            grab().save(shot);
        QString canvasShot = qEnvironmentVariable("SOLEVIEW_PROBE_CANVAS");
        if (canvasShot.isEmpty())
            canvasShot = qEnvironmentVariable("QUIKVIEW_PROBE_CANVAS");
        if (host && !canvasShot.isEmpty())
            host->grabCanvasTo(canvasShot);
        QString jsonOut = qEnvironmentVariable("SOLEVIEW_PROBE_JSON");
        if (jsonOut.isEmpty())
            jsonOut = qEnvironmentVariable("QUIKVIEW_PROBE_JSON");
        if (host && !jsonOut.isEmpty()) {
            QFile jf(jsonOut);
            if (jf.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                jf.write(QStringLiteral("%1\n").arg(host->imageProcLiveStateDump()).toUtf8());
        }
        if (closeMode == QLatin1String("cancel")) {
            for (QPushButton *b : findChildren<QPushButton *>())
                if (b->text() == tr("取消")) { b->click(); break; }
        } else if (closeMode == QLatin1String("esc")) {
            QKeyEvent ev(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(this, &ev);
        } else if (closeMode == QLatin1String("close")) {
            close();
        } else if (closeMode == QLatin1String("save")) {
            if (m_btnOk)
                m_btnOk->click();
        }
    });
    QTimer::singleShot(2400, keepAlive, [host, autoOkGuard, keepAlive]() {
        if (host) {
            QString outPath = qEnvironmentVariable("SOLEVIEW_PROBE_OUT");
            if (outPath.isEmpty())
                outPath = qEnvironmentVariable(
                    "QUIKVIEW_PROBE_OUT", QStringLiteral("Temp/imgproc-live-probe.txt"));
            QFile f(outPath);
            if (f.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
                QTextStream ts(&f);
                ts << "[after-close] " << host->imageProcLiveStateDump() << "\n";
            }
            QString jsonOut = qEnvironmentVariable("SOLEVIEW_PROBE_JSON");
            if (jsonOut.isEmpty())
                jsonOut = qEnvironmentVariable("QUIKVIEW_PROBE_JSON");
            if (!jsonOut.isEmpty()) {
                QFile jf(jsonOut);
                if (jf.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
                    jf.write(QStringLiteral("%1 | after-close\n")
                                 .arg(host->imageProcLiveStateDump()).toUtf8());
            }
            QString afterShot = qEnvironmentVariable("SOLEVIEW_PROBE_CANVAS_AFTER");
            if (afterShot.isEmpty())
                afterShot = qEnvironmentVariable("QUIKVIEW_PROBE_CANVAS_AFTER");
            if (!afterShot.isEmpty())
                host->grabCanvasTo(afterShot);
        }
        if (autoOkGuard)
            autoOkGuard->stop();
        keepAlive->deleteLater();
    });
}
