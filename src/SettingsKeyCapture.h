#pragma once

#include "UiStyle.h"

#include <QCoreApplication>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QStyle>
#include <QTimer>

#include <functional>

// 空热键占位修正：QKeySequenceEdit 内部的 QLineEdit 在构造后才挂上，
// 构造期 findChild 拿不到；在 Polish/Show 时再把占位文案换成中文「未设置」（Muted 色）。
class KeySeqPlaceholderFixer : public QObject
{
public:
    explicit KeySeqPlaceholderFixer(QKeySequenceEdit *edit) : QObject(edit)
    {
        edit->installEventFilter(this);
    }
protected:
    bool eventFilter(QObject *, QEvent *ev) override
    {
        if (ev->type() == QEvent::Polish || ev->type() == QEvent::Show) {
            if (auto *le = static_cast<QKeySequenceEdit *>(parent())->findChild<QLineEdit *>()) {
                apply(le);
                // QKeySequenceEdit::clear()/resetState() 会把占位重置回英文
                // "Press shortcut"；文本重新变空时（含 Esc 清空）补回中文占位。
                if (!m_watchingEmpty) {
                    m_watchingEmpty = true;
                    // 延迟到事件循环：resetState() 里 setText 之后紧接着会写回英文占位，
                    // 必须等它写完再覆盖，否则又被冲掉。编辑结束（焦点离开也走
                    // finishEditing→resetState）同样要补一次。
                    auto *edit = static_cast<QKeySequenceEdit *>(parent());
                    auto reapply = [le]() {
                        QTimer::singleShot(0, le, [le]() {
                            if (le->text().isEmpty())
                                apply(le);
                        });
                    };
                    connect(le, &QLineEdit::textChanged, this, [reapply](const QString &t) {
                        if (t.isEmpty())
                            reapply();
                    });
                    connect(edit, &QKeySequenceEdit::editingFinished, this, reapply);
                }
            }
        }
        return false;
    }
private:
    bool m_watchingEmpty = false;
    static void apply(QLineEdit *le)
    {
        // QKeySequenceEdit 不会替内部编辑框保留完整高度；明确固定到键帽的
        // 26px 外形，避免全局 QLineEdit 最小高度把它压成一条矮槽。
        le->setFixedHeight(26);
        const bool editing = le->parentWidget()
            && le->parentWidget()->property("state").toString()
                   == QLatin1String("editing");
        le->setPlaceholderText(editing
            ? QCoreApplication::translate("SettingsDialog", "按下组合键…")
            : QCoreApplication::translate("SettingsDialog", "未设置"));
        QPalette pal = le->palette();
        pal.setBrush(QPalette::PlaceholderText, UiStyle::muted());
        le->setPalette(pal);
    }
};

// Qt 6.11 的 QKeySequenceEdit 会把 Esc 本身记成键位（只有「全选文本后按 Backspace」
// 才清空），而键盘页提示承诺「Esc 清空」。这里在编辑框上补一个过滤器：焦点在热键
// 编辑框内按 Esc → 清空为「未设置」，不再把 Esc 存成快捷键；其余情况 Esc 仍照常
// 交给对话框（关闭设置）。
class KeySeqEscClearFilter : public QObject
{
public:
    explicit KeySeqEscClearFilter(QKeySequenceEdit *edit) : QObject(edit), m_edit(edit)
    {
        edit->installEventFilter(this);
        hookInner();
        // 内部 QLineEdit 在构造后才由 QKeySequenceEdit 挂上；补一次延迟安装，
        // 否则 Esc 会漏到 QDialog::reject 把整个设置窗口关掉（2026-11-11 实测）。
        QTimer::singleShot(0, this, [this]() { hookInner(); });
    }

protected:
    bool eventFilter(QObject *, QEvent *ev) override
    {
        if (ev->type() == QEvent::Show || ev->type() == QEvent::Polish)
            hookInner();
        if (ev->type() == QEvent::KeyPress) {
            auto *ke = static_cast<QKeyEvent *>(ev);
            if (ke->key() == Qt::Key_Escape && !ke->isAutoRepeat()) {
                m_edit->clear();
                return true;   // 吃掉 Esc：不再向上冒泡关闭对话框
            }
        }
        return false;
    }

private:
    void hookInner()
    {
        if (m_hooked)
            return;
        // 焦点实际落在内部 QLineEdit（QKeySequenceEdit 设了 focusProxy），键事件先到它。
        if (auto *le = m_edit->findChild<QLineEdit *>()) {
            le->installEventFilter(this);
            m_hooked = true;
        }
    }

    QKeySequenceEdit *m_edit;
    bool m_hooked = false;
};

// 键盘页热键框状态（2026-11-09 样板）：把「已设置 / 未设置 / 正在录入」写成动态
// 属性 state，交给 QSS 属性选择器；冲突态由整行 [conflict="true"] 级联，不在这里判。
// 属性变化后必须对容器和内部 QLineEdit 都重新 polish，否则后代选择器不会重算。
class KeySeqStateFilter : public QObject
{
public:
    explicit KeySeqStateFilter(QKeySequenceEdit *edit,
                               std::function<void()> onStateChanged = {})
        : QObject(edit), m_edit(edit), m_onStateChanged(onStateChanged)
    {
        edit->installEventFilter(this);
        if (auto *le = edit->findChild<QLineEdit *>())
            le->installEventFilter(this);
        connect(edit, &QKeySequenceEdit::keySequenceChanged, this,
                [this]() { schedule(); });
        schedule();
    }

    void schedule()
    {
        QTimer::singleShot(0, m_edit, [this]() { refresh(); });
    }

    void refresh()
    {
        const bool editing = m_edit->hasFocus()
            || (m_edit->focusProxy() && m_edit->focusProxy()->hasFocus());
        const QString state = editing ? QStringLiteral("editing")
            : (m_edit->keySequence().isEmpty() ? QStringLiteral("empty")
                                               : QStringLiteral("set"));
        if (m_edit->property("state").toString() != state) {
            m_edit->setProperty("state", state);
            m_edit->style()->unpolish(m_edit);
            m_edit->style()->polish(m_edit);
            if (auto *le = m_edit->findChild<QLineEdit *>()) {
                le->style()->unpolish(le);
                le->style()->polish(le);
            }
            m_edit->update();
        }
        // 录入时把旧值从显示上拿掉，键帽直接写「按下组合键…」（设计图 05）。
        // Qt 内部仍保留原序列：直接点走会走 finishEditing→resetState 恢复旧值，
        // 不会把「没按键就离开」误判成清空。
        if (auto *le = m_edit->findChild<QLineEdit *>()) {
            if (editing && !m_wasEditing && !le->text().isEmpty())
                le->clear();
            const QString want = editing ? tr("按下组合键…")
                : (m_edit->keySequence().isEmpty() ? tr("未设置") : QString());
            if (le->placeholderText() != want)
                le->setPlaceholderText(want);
            QPalette pal = le->palette();
            pal.setBrush(QPalette::PlaceholderText, UiStyle::muted());
            le->setPalette(pal);
            if (!editing && !m_edit->keySequence().isEmpty()) {
                QString shown = m_edit->keySequence().toString(QKeySequence::PortableText);
                shown.replace(QStringLiteral("Ctrl+"), QStringLiteral("Ctrl + "));
                shown.replace(QStringLiteral("Shift+"), QStringLiteral("Shift + "));
                shown.replace(QStringLiteral("Alt+"), QStringLiteral("Alt + "));
                shown.replace(QStringLiteral("Meta+"), QStringLiteral("Meta + "));
                shown.replace(QStringLiteral("Right"), QStringLiteral("→"));
                shown.replace(QStringLiteral("Left"), QStringLiteral("←"));
                if (le->text() != shown)
                    le->setText(shown);
            }
        }
        m_wasEditing = editing;

        // 行内「正在录入」与页首说明都靠这一次回调同步（含焦点进出）。
        if (m_onStateChanged)
            m_onStateChanged();
    }

protected:
    bool eventFilter(QObject *, QEvent *ev) override
    {
        const QEvent::Type t = ev->type();
        if (t == QEvent::FocusIn || t == QEvent::FocusOut
            || t == QEvent::Show || t == QEvent::Polish)
            schedule();
        return false;
    }

private:
    QKeySequenceEdit *m_edit;
    std::function<void()> m_onStateChanged;
    bool m_wasEditing = false;
};
