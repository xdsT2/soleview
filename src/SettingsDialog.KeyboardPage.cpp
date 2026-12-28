// 设置页「键盘页面」（从 SettingsDialog.cpp 原样搬出）。
#include "SettingsDialog.h"
#include "CommandCatalog.h"
#include "Config.h"
#include "MainWindow.h"
#include "PillToggle.h"
#include "SettingsKeyCapture.h"
#include "UiStyle.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSet>
#include <QStyle>
#include <QVBoxLayout>

void SettingsDialog::buildKeyboardPage(QWidget *page)
{
    auto *pageLay = qobject_cast<QVBoxLayout *>(page->layout());
    if (!pageLay)
        return;

    // 退出行为（2026-11-21 九页重组）：原「一般」页的 Esc 退出挪到键盘页，
    // 与热键表同处一页；键名、默认值、即时下发链路均不变。
    {
        QWidget *escSec = beginSection(page, tr("退出行为"));
        auto *escExit = addSwitchRow(escSec, tr("按 ESC 退出"),
                                     tr("查看器主窗口下按 Esc 直接关闭程序"),
                                     "esc_exit", false, true);
        m_liveChecks.append({ escExit, "esc_exit", false, false });
    }

    // 页首说明：默认态 / 录入态两种文案（规格 §焦点与键盘状态）。冲突时由
    // 红条顶替，不叠两条提示（原型同页只留一条）。
    m_keyHint = new QLabel(page);
    m_keyHint->setObjectName(QStringLiteral("pageHint"));
    m_keyHint->setWordWrap(true);
    m_keyHint->setContentsMargins(12, 12, 12, 2);
    m_keyHint->setText(tr("点击右侧键帽即可按下新快捷键录入（按 Esc 清空）。"
                          "启用开关即时生效，改绑后点击底栏「保存更改」落盘。"));
    pageLay->addWidget(m_keyHint);

    // 冲突红条：原型 .ap-banner-err（红底淡染 + 32% 红描边 + 18px 感叹号圆点）。
    m_keyBanner = new QWidget(page);
    m_keyBanner->setObjectName(QStringLiteral("keyBanner"));
    m_keyBanner->setAttribute(Qt::WA_StyledBackground, true);
    auto *bannerLay = new QHBoxLayout(m_keyBanner);
    bannerLay->setContentsMargins(13, 10, 13, 10);
    bannerLay->setSpacing(9);
    auto *bannerIcon = new QLabel(QStringLiteral("!"), m_keyBanner);
    bannerIcon->setObjectName(QStringLiteral("keyBannerIcon"));
    bannerIcon->setAlignment(Qt::AlignCenter);
    bannerIcon->setFixedSize(18, 18);
    bannerLay->addWidget(bannerIcon, 0, Qt::AlignVCenter);
    m_keyBannerText = new QLabel(m_keyBanner);
    m_keyBannerText->setObjectName(QStringLiteral("keyBannerText"));
    m_keyBannerText->setWordWrap(true);
    m_keyBannerText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    bannerLay->addWidget(m_keyBannerText, 1);
    m_keyBanner->hide();
    pageLay->addWidget(m_keyBanner);

    // 默认键位 = MainWindow 出厂硬编码值（PortableText；幻灯片出厂无单键）。
    // 四个分组按文件、浏览、显示与缩放、编辑与其他排列（规格 §焦点与键盘状态）。
    struct KeyDef {
        const char *group;
        const char *action;
        const char *hotkey;
        const char *label;
    };
    static const KeyDef defs[] = {
        { "file", "open",        "Ctrl+O",     QT_TR_NOOP("打开") },
        // 「打开文件夹」并入统一「打开」后，F 仍是可用键位：本行是 open 的第二键位槽
        // （槽位 id 沿用 openfolder，旧配置的键位/启用态继续生效，不会变成死键）。
        { "file", "openfolder",  "F",          QT_TR_NOOP("打开（备用键）") },
        { "nav",  "next",        "Right",      QT_TR_NOOP("翻下一张") },
        { "nav",  "prev",        "Left",       QT_TR_NOOP("翻上一张") },
        { "nav",  "next_frame",  "Ctrl+Right", QT_TR_NOOP("下一帧") },
        { "nav",  "prev_frame",  "Ctrl+Left",  QT_TR_NOOP("上一帧") },
        { "nav",  "slideshow",   "",           QT_TR_NOOP("幻灯片") },
        { "view", "zoom_in",     "Ctrl++",     QT_TR_NOOP("放大") },
        { "view", "zoom_out",    "Ctrl+-",     QT_TR_NOOP("缩小") },
        { "view", "actual_size", "0",          QT_TR_NOOP("实际大小") },
        { "view", "fit",         "9",          QT_TR_NOOP("适配窗口") },
        { "edit", "favorite",    "B",          QT_TR_NOOP("收藏") },
        { "edit", "del",         "Del",        QT_TR_NOOP("删除") },
    };
    static const struct { const char *id; const char *title; } groups[] = {
        { "file", QT_TR_NOOP("文件") },
        { "nav",  QT_TR_NOOP("浏览") },
        { "view", QT_TR_NOOP("显示与缩放") },
        { "edit", QT_TR_NOOP("编辑与其他") },
    };

    // #110：原型是「分组标题 + 卡片 + 行（名称 / 冲突标 / 键帽 / 开关）」，
    // 不再用带表头的老表格；每行仍是 settingRow，行高与控件列由 applyPageRhythm 统一。
    for (const auto &g : groups) {
        QWidget *sec = beginSection(page, tr(g.title));
        for (int i = 0; i < int(sizeof(defs) / sizeof(defs[0])); ++i) {
            const KeyDef &def = defs[i];
            if (qstrcmp(def.group, g.id) != 0)
                continue;

            SettingsDialog::SettingRowParts parts = addSettingRow(sec, tr(def.label), QString());
            // 冲突标记：固定 34px 槽位常驻，红字出现/消失时键帽不会横向跳动。
            auto *tagHost = new QWidget(parts.row);
            tagHost->setFixedWidth(34);
            auto *tagLay = new QHBoxLayout(tagHost);
            tagLay->setContentsMargins(0, 0, 0, 0);
            tagLay->setSpacing(0);
            auto *stateLab = new QLabel(tagHost);
            stateLab->setObjectName(QStringLiteral("keyRowState"));
            stateLab->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
            stateLab->hide();
            tagLay->addWidget(stateLab);
            parts.controls->addWidget(tagHost, 0, Qt::AlignVCenter);

            // 键帽：原型 .ap-kbd-cap（26 高、最小 96 宽、等宽字体、文字居中）。
            auto *edit = new QKeySequenceEdit(parts.row);
            edit->setObjectName(QStringLiteral("keyCap"));
            edit->setFixedHeight(26);
            edit->setMinimumWidth(96);
            edit->setMaximumWidth(112);
            new KeySeqPlaceholderFixer(edit);
            new KeySeqEscClearFilter(edit);
            new KeySeqStateFilter(edit, [this]() { refreshKeyEditingState(); });
            if (auto *le = edit->findChild<QLineEdit *>()) {
                le->setAlignment(Qt::AlignCenter);
                QFont mono(QStringLiteral("Consolas"));
                mono.setPixelSize(12);
                mono.setWeight(QFont::Medium);
                le->setFont(mono);
            }
            parts.controls->addWidget(edit, 0, Qt::AlignVCenter);

            auto *chk = new PillToggle(parts.row);
            chk->setObjectName(QStringLiteral("keyEnable"));
            chk->setAccessibleName(tr("%1 启用").arg(tr(def.label)));
            parts.controls->addWidget(chk, 0, Qt::AlignVCenter);

            // 任一字段改动即重算冲突：红条、行内标记与保存按钮一起变。
            connect(chk, &QCheckBox::toggled, this, [this]() { refreshKeyConflictBanner(); });
            connect(edit, &QKeySequenceEdit::keySequenceChanged, this,
                    [this]() { refreshKeyConflictBanner(); });

            KeyRow kr;
            kr.cb = chk;
            kr.edit = edit;
            kr.actionLab = parts.label;
            kr.row = parts.row;
            kr.action = QString::fromUtf8(def.action);
            // 旧槽位名 → 命令 ID（CommandCatalog 的 legacy 列）。键盘页从此按命令
            // 读写键位；找不到映射时留空，读写退回旧键行为。
            if (const CommandCatalog::Entry *ce =
                    CommandCatalog::findLegacy(kr.action)) {
                kr.cmd = QString::fromLatin1(ce->id);
            }
            kr.defHotkey = QString::fromUtf8(def.hotkey);
            kr.label = tr(def.label);
            kr.stateLab = stateLab;
            m_keyRows.append(kr);

            // 批次13：行建好即按当前配置判定「启用」可用性（出厂空键的动作在没有任何
            // 热键时灰显，避免出现勾了却永远按不动的假开关）。
            refreshKeyRowAvail(m_keyRows.size() - 1);
        }
    }

    pageLay->addStretch();
    applyPageRhythm(page);
}

// 高亮以整行为单位（QSS QWidget[conflict="true"]，行 widget 已开 WA_StyledBackground）
void SettingsDialog::setKeyRowConflict(int index, bool on)
{
    if (index < 0 || index >= m_keyRows.size())
        return;
    QWidget *row = m_keyRows[index].row;
    if (row->property("conflict").toBool() == on)
        return;
    row->setProperty("conflict", on);
    row->style()->unpolish(row);
    row->style()->polish(row);
    row->update();
}

void SettingsDialog::clearKeyConflicts()
{
    for (int i = 0; i < m_keyRows.size(); ++i)
        setKeyRowConflict(i, false);
}

// 实时冲突反馈：与保存前的检测同一套判定，但每次键位/勾选变化都重算一次
// （规格 §焦点与键盘状态：冲突态要指出动作与键位、键帽与行内文字标红、
// 保存按钮不可用；修正后自动清除并恢复保存）。
void SettingsDialog::refreshKeyConflictBanner()
{
    if (m_keyRows.isEmpty())
        return;
    const QString msg = keyboardConflicts();   // 内部会逐行设置 conflict 属性
    const bool has = !msg.isEmpty();

    if (m_keyBanner && m_keyBannerText) {
        m_keyBannerText->setText(msg.split(QLatin1Char('\n')).join(QStringLiteral("  ")));
        m_keyBanner->setVisible(has);
        m_keyBanner->setAccessibleName(msg);
        m_keyBanner->setAccessibleDescription(msg);
    }
    // 冲突时用红条顶替页首说明，避免两条提示叠在一起（设计图 06）。
    if (m_keyHint)
        m_keyHint->setVisible(!has);
    if (m_btnOk) {
        // 冲突时保存不可用：enabled=false 负责拦截点击/回车，颜色用控件级声明
        // 覆盖（Qt 的 QStyleSheetStyle 对运行期 :disabled 伪状态不重解析，实测
        // 对话框级 `#btnPrimary:disabled` 不生效；控件级声明优先级最高，稳）。
        // #110 原型：冲突时主按钮文案变成「存在冲突」并置灰。
        m_btnOk->setEnabled(!has);
        m_btnOk->setText(has ? tr("存在冲突") : tr("完成"));
        if (has) {
            m_btnOk->setStyleSheet(QStringLiteral("background:%1; color:%2;")
                                       .arg(QLatin1String(UiStyle::apple::fieldBg()),
                                            QLatin1String(UiStyle::apple::disabled())));
        } else {
            m_btnOk->setStyleSheet(QString());
        }
        m_btnOk->style()->unpolish(m_btnOk);
        m_btnOk->style()->polish(m_btnOk);
        m_btnOk->update();
    }
    if (m_footerNote) {
        if (has) {
            // 原型：冲突时底栏说明直接换成冲突信息（琥珀色）。
            m_footerNote->setText(msg.split(QLatin1Char('\n')).join(QStringLiteral("  ")));
            m_footerNote->setProperty("dirty", true);
            m_footerNote->style()->unpolish(m_footerNote);
            m_footerNote->style()->polish(m_footerNote);
        } else {
            updatePendingNote();
        }
    }

    for (const KeyRow &r : m_keyRows) {
        if (!r.stateLab)
            continue;
        const bool bad = r.row->property("conflict").toBool();
        if (bad) {
            r.stateLab->setText(tr("冲突"));
            r.stateLab->setProperty("state", QStringLiteral("conflict"));
            r.stateLab->show();
        } else if (!r.stateLab->property("state").toString()
                       .compare(QLatin1String("conflict"))) {
            // 冲突解除后交还给录入态判定
            r.stateLab->setProperty("state", QString());
            r.stateLab->hide();
        }
        r.stateLab->style()->unpolish(r.stateLab);
        r.stateLab->style()->polish(r.stateLab);
    }
    refreshKeyEditingState();
}

// 批次13：该行当前是否真的挂着键。口径与 MainWindow::applyShortcutConfig 一致：
// 保存过 _key 时以保存值为准（空串 = 用户显式清空），从未保存则取出厂键位。
bool SettingsDialog::keyRowHasEffectiveKey(int index) const
{
    if (index < 0 || index >= m_keyRows.size())
        return false;
    const KeyRow &r = m_keyRows.at(index);
    const Config &cfg = Config::instance();
    QString stored = r.defHotkey;
    if (!r.cmd.isEmpty()) {
        // 命令 ID 化（H1-7）：键位真源是 config/keyboard/<CMD>_keys；用户确认过
        // 绑定（_keys_set）才以保存值为准，从未保存则仍看出厂键位。
        if (cfg.commandKeysSaved(r.cmd))
            stored = cfg.commandKeys(r.cmd).value(0);
    } else if (cfg.hasActionKey(r.action)) {
        // 命令映射缺失的降级路径：退回旧槽位键。
        stored = cfg.actionKey(r.action);
    }
    return !QKeySequence::fromString(stored, QKeySequence::PortableText).isEmpty();
}

// 「启用」可用性：行内没有可用热键时灰显并给出原因，不让用户点出一个永远
// 不响应的开关（出厂空键的幻灯片/裁剪行默认就落在这里）。
void SettingsDialog::refreshKeyRowAvail(int index)
{
    if (index < 0 || index >= m_keyRows.size())
        return;
    const KeyRow &r = m_keyRows.at(index);
    const bool hasKey = keyRowHasEffectiveKey(index);
    if (r.cb->isEnabled() != hasKey)
        r.cb->setEnabled(hasKey);
    const QString tip = hasKey
        ? tr("勾选即时生效：在热键栏按所录键即可触发，不必保存或重启")
        : tr("本行还没有热键：先在热键栏录入并保存，再启用；空热键时勾选不会生效");
    r.cb->setToolTip(tip);
    if (r.row)
        r.row->setToolTip(tip);
    refreshKeyEditingState();
}

// 录入态：只有真正持有键盘焦点的热键框显示「正在录入」，页首说明同步切换。
void SettingsDialog::refreshKeyEditingState()
{
    if (m_keyRows.isEmpty())
        return;
    bool anyEditing = false;
    for (int i = 0; i < m_keyRows.size(); ++i) {
        const KeyRow &r = m_keyRows.at(i);
        const bool editing = r.edit
            && (r.edit->hasFocus() || (r.edit->focusProxy() && r.edit->focusProxy()->hasFocus()));
        if (r.row->property("editing").toBool() != editing) {
            r.row->setProperty("editing", editing);
            r.row->style()->unpolish(r.row);
            r.row->style()->polish(r.row);
            r.row->update();
        }
        if (editing)
            anyEditing = true;
        if (!r.stateLab)
            continue;
        if (r.row->property("conflict").toBool())
            continue;   // 冲突优先，红字不被「正在录入」/「无热键」覆盖
        if (editing) {
            // 原型键帽本身在录入态显示「按下组合键…」，行内不再叠第二份状态字。
            r.stateLab->setText(QString());
            r.stateLab->setProperty("state", QString());
            r.stateLab->hide();
        } else if (!keyRowHasEffectiveKey(i)) {
            // 空热键行：键帽占位已是「未设置」且启用开关灰显，行内不再重复「无热键」。
            r.stateLab->setText(QString());
            r.stateLab->setProperty("state", QString());
            r.stateLab->hide();
        } else {
            r.stateLab->setText(QString());
            r.stateLab->setProperty("state", QString());
            r.stateLab->hide();
        }
        r.stateLab->style()->unpolish(r.stateLab);
        r.stateLab->style()->polish(r.stateLab);
    }
    setKeyHintMode(anyEditing);
}

void SettingsDialog::setKeyHintMode(bool editing)
{
    if (!m_keyHint)
        return;
    const QString text = editing
        ? tr("按下新的组合键。Esc 清空当前热键。")
        : tr("双击热键录入，Esc 清空。勾选即时生效，改绑需保存。");
    if (m_keyHint->text() != text)
        m_keyHint->setText(text);
}

// 键盘页冲突检测（保存前调用）。生效语义与 MainWindow::applyShortcutConfig
// 一一对应，判定基准是「保存后每个动作实际会装什么键」：
//   出厂态行（启用 + 绑自身 + 键为空或等于出厂主键）= 基线，自身不参与冲突，
//   其动作按出厂完整键位表生效；其余为自定义行（将顶掉出厂键位）。
// 多个启用行指向同一动作是合法用法（第 15 期：open 行可改绑 openfolder，
// 两个槽位的键聚合到同一动作）；同一动作内部重复的键只算一次，不报冲突。
// 两类冲突（只由自定义行触发，且目标动作不同）：
//   1) 两个自定义行键位相同；
//   2) 自定义行键位撞上「仍处于出厂态的其他动作」的任何键（含 PageUp/Backspace
//      等副键）或固定动作（打印 Ctrl+P 等 13 个之外的动作）的任何键。
// 有冲突：高亮全部冲突行并返回提示文案（每条冲突一行，指出键位与冲突的两个动作）；
// 无冲突返回空串。
QString SettingsDialog::keyboardConflicts()
{
    struct RowState {
        bool enabled = false;
        QString target;
        QKeySequence key;
        bool factory = false;
    };
    QList<RowState> st;
    for (const KeyRow &r : m_keyRows) {
        RowState s;
        s.enabled = r.cb->isChecked();
        s.target = r.action;   // 动作只读，目标恒等于行自身动作
        s.key = r.edit->keySequence();
        const QKeySequence defSeq =
            QKeySequence::fromString(r.defHotkey, QKeySequence::PortableText);
        s.factory = s.enabled && s.target == r.action
                    && (s.key.isEmpty() || s.key == defSeq);
        st.append(s);
    }

    // 动作 id → 显示名（「操作」列已改只读标签，直接从行里取）
    QHash<QString, QString> labelOf;
    for (const KeyRow &r : m_keyRows) {
        labelOf.insert(r.action, r.label);
    }
    auto label = [&labelOf](const QString &id) { return labelOf.value(id, id); };
    auto rowIndexOfAction = [this](const QString &action) -> int {
        for (int i = 0; i < m_keyRows.size(); ++i) {
            if (m_keyRows[i].action == action)
                return i;
        }
        return -1;
    };

    // 占用表（显示名 → 键位列表）：仍处于出厂态的可配置动作（含副键）+ 固定动作
    QList<QPair<QString, QList<QKeySequence>>> occupied;
    QList<QString> occupiedIds;   // 与 occupied 平行；空串 = 固定动作
    if (MainWindow *mw = qobject_cast<MainWindow *>(parent())) {
        const auto factory = mw->factoryShortcutLists();
        for (auto it = factory.constBegin(); it != factory.constEnd(); ++it) {
            // 只有当该动作自己的行处于出厂态时，它的出厂键位才仍然在岗
            const int own = rowIndexOfAction(it.key());
            if (own >= 0 && st[own].factory) {
                occupied.append({ label(it.key()), it.value() });
                occupiedIds.append(it.key());
            }
        }
        QHash<QString, QList<QKeySequence>> merged;
        const auto fixedEntries = mw->fixedShortcutActions();
        for (const auto &f : fixedEntries)
            merged[f.first].append(f.second);
        for (auto it = merged.constBegin(); it != merged.constEnd(); ++it) {
            occupied.append({ it.key(), it.value() });
            occupiedIds.append(QString());
        }
    }

    QSet<int> bad;
    QStringList msgs;
    auto markBad = [&bad, &msgs](QList<int> rows, const QString &m) {
        for (int r : rows)
            bad.insert(r);
        if (!msgs.contains(m))
            msgs.append(m);
    };
    auto keyText = [](const QKeySequence &s) {
        return s.toString(QKeySequence::NativeText);
    };

    // 1) 两个已启用且已改绑的行键位相同（同目标动作内部重复由 MainWindow 聚合去重，不算冲突）
    for (int i = 0; i < st.size(); ++i) {
        if (!st[i].enabled || st[i].factory || st[i].key.isEmpty())
            continue;
        for (int j = i + 1; j < st.size(); ++j) {
            if (!st[j].enabled || st[j].factory || st[j].key.isEmpty())
                continue;
            if (st[i].target == st[j].target)
                continue;
            if (st[i].key == st[j].key)
                markBad({ i, j },
                        tr("按键「%1」冲突：『%2』与『%3』被绑到同一组合键。")
                            .arg(keyText(st[i].key), label(st[i].target),
                                 label(st[j].target)));
        }
    }
    // 2) 已启用的改绑行 vs 出厂/固定键位（停用行不占键；目标动作自己的出厂表不参与）
    for (int i = 0; i < st.size(); ++i) {
        if (!st[i].enabled || st[i].factory || st[i].key.isEmpty())
            continue;
        for (int k = 0; k < occupied.size(); ++k) {
            if (!occupiedIds[k].isEmpty() && occupiedIds[k] == st[i].target)
                continue;
            if (occupied[k].second.contains(st[i].key)) {
                // 规格：冲突的两行都要标红（键帽 + 行内文字）。占用的若是
                // 可配置动作，把它对应的行一起标记；固定动作没有行，只标自己。
                QList<int> rows{i};
                if (!occupiedIds[k].isEmpty()) {
                    const int other = rowIndexOfAction(occupiedIds[k]);
                    if (other >= 0 && other != i)
                        rows.append(other);
                }
                markBad(rows,
                        tr("按键「%1」冲突：『%2』与『%3』被绑到同一组合键。")
                            .arg(keyText(st[i].key), label(st[i].target),
                                 occupied[k].first));
            }
        }
    }

    for (int i = 0; i < st.size(); ++i)
        setKeyRowConflict(i, bad.contains(i));
    return msgs.join(QStringLiteral("\n"));
}
