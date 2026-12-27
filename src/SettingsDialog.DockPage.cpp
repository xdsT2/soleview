#include "SettingsDialog.h"
#include "SettingsMetrics.h"

#include "Config.h"
#include "DockEditor.h"
#include "DockLayout.h"
#include "DockStyleCard.h"
#include "MainWindow.h"

#include <QBoxLayout>
#include <QComboBox>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>

void SettingsDialog::buildDockToolbarPage(QWidget *page)
{
    QWidget *dockSec = beginSection(page, tr("底栏自定义"));
    QWidget *dockCardHost = groupCard(dockSec);
    auto *dockCardRows = qobject_cast<QVBoxLayout *>(dockCardHost->layout());
    auto *cardsRow = new QWidget(dockCardHost);
    auto *dockCardLay = new QHBoxLayout(cardsRow);
    dockCardLay->setContentsMargins(SettingsMetrics::kGenRowPadX, SettingsMetrics::kRowPadY, SettingsMetrics::kGenRowPadX, SettingsMetrics::kRowPadY);
    dockCardLay->setSpacing(10);
    if (dockCardRows)
        dockCardRows->addWidget(cardsRow);

    m_dockStyleCombo = makePopupCombo(dockCardHost);
    m_dockStyleCombo->hide();
    m_liveCombos.append({ m_dockStyleCombo, QStringLiteral("dock/style"), tr("底栏样式"), {} });
    m_comboBinds.append({ m_dockStyleCombo, "dock/style", QStringLiteral("floating") });
    registerPageKey(QStringLiteral("dock/buttons"));

    struct DockOption { QString key; QString title; QString desc; };
    const QList<DockOption> dockOpts = {
        { QStringLiteral("floating"), tr("悬浮控制岛"), tr("圆角短岛，浮在画布下缘") },
        { QStringLiteral("capsule"), tr("长胶囊"), tr("全圆角长胶囊，长轨道与大滑块") },
        { QStringLiteral("edge"),    tr("贴底工具条"), tr("扁平贴住窗口下沿，滑条更长") },
    };
    for (const DockOption &opt : dockOpts) {
        m_dockStyleCombo->addItem(opt.title, opt.key);
        auto *card = new DockStyleCard(cardsRow);
        card->key = opt.key;
        card->title = opt.title;
        card->desc = opt.desc;
        card->setAccessibleName(opt.title);
        card->setObjectName(QStringLiteral("dockStyle_") + opt.key);
        card->setToolTip(opt.desc);
        card->setAccessibleDescription(opt.desc);
        connect(card, &QAbstractButton::clicked, this, [this, card]() {
            m_dockStyleCombo->setCurrentIndex(m_dockStyleCombo->findData(card->key));
        });
        m_dockCards.append(card);
        dockCardLay->addWidget(card);
    }

    auto *reset = new QPushButton(tr("恢复默认"));
    reset->setObjectName(QStringLiteral("dockResetLink"));
    reset->setCursor(Qt::PointingHandCursor);
    reset->setFlat(true);
    reset->setAutoDefault(false);
    reset->setProperty("settingsLink", true);
    QWidget *toolSec = beginSection(page, tr("工具栏按钮"), -1, reset);
    QWidget *card = groupCard(toolSec);
    m_dockEditor = new DockEditor(card);
    card->layout()->addWidget(m_dockEditor);
    m_dockEditor->apply = [this](const QStringList &keys) { return applyDockLayout(keys); };
    connect(reset, &QPushButton::clicked, m_dockEditor, &DockEditor::resetOrder);
    connect(m_dockStyleCombo, &QComboBox::currentIndexChanged,
            this, &SettingsDialog::refreshDockStyleCards);

    loadDockEditor();
    addHint(toolSec, tr("在预览条上按 Ctrl + 左右键换位，Delete 移出，Ctrl + Z 撤销。"
                        "无损保存仅在旋转后显示。"));
    applyPageRhythm(page);
}

void SettingsDialog::refreshDockStyleCards()
{
    if (!m_dockStyleCombo)
        return;
    const QString key = m_dockStyleCombo->currentData().toString();
    for (auto *card : m_dockCards)
        card->setChecked(card->key == key);
    if (m_dockEditor)
        m_dockEditor->setStyleKey(key);
}

void SettingsDialog::refreshDockIcons()
{
    if (m_dockEditor)
        m_dockEditor->refreshIcons();
}

bool SettingsDialog::applyDockLayout(const QStringList &keys)
{
    const auto custom = DockLayout::customOrder(keys);
    const QString value = custom.join(QLatin1Char(','));
    const QString key = QStringLiteral("dock/buttons");
    QString error;
    auto *host = qobject_cast<MainWindow *>(parentWidget());
    if (host && !host->applyLiveSetting(key, value, &error)) {
        QMessageBox::warning(this, tr("设置"),
                             tr("底栏按钮布局未能即时生效：%1（已恢复原值）").arg(error));
        return false;
    }
    // 出厂序删除配置键。写失败时同样进入即时项的重试队列，覆盖旧的待写顺序。
    applyInstantValue(key, custom.isEmpty() ? QVariant() : QVariant(value));
    return true;
}

void SettingsDialog::loadDockEditor()
{
    if (!m_dockEditor)
        return;
    const auto &cfg = Config::instance();
    const QString style = cfg.dockStyle();
    const QSignalBlocker blocker(m_dockStyleCombo);
    m_dockStyleCombo->setCurrentIndex(m_dockStyleCombo->findData(style));
    for (auto &item : m_liveCombos) {
        if (item.combo == m_dockStyleCombo)
            item.lastData = style;
    }
    m_dockEditor->load(cfg.dockButtons());
    refreshDockStyleCards();
}

void SettingsDialog::resetDockRuntime()
{
    loadDockEditor();
    if (auto *host = qobject_cast<MainWindow *>(parentWidget())) {
        const auto &cfg = Config::instance();
        host->applyLiveSetting(QStringLiteral("dock/style"), cfg.dockStyle(), nullptr);
        host->applyLiveSetting(QStringLiteral("dock/buttons"),
                               cfg.dockButtons().join(QLatin1Char(',')), nullptr);
    }
}
