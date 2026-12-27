#include "SettingsDialog.h"

#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>
#include <memory>
#include <utility>

// ===========================================================================
// 关于页（派单 2026-11-22）
// ===========================================================================
// 原侧栏底部的「关于 SoleView」弹窗入口改成设置内的普通页面，层级沿用参考图：
// 页标题「关于」→ SoleView 产品信息卡片 → 链接卡片。卡片 / 行高 / 字号 / 令牌
// 全部复用 v2 母版，不另造样式；版本号取 QCoreApplication::applicationVersion()
// （CMakeLists.txt 的 project(VERSION) 单一来源），界面里不写版本字面量。
// 本页只有只读内容：不登记待保存项、不参与「恢复默认」、不会让页脚出现待保存提示。
void SettingsDialog::buildAboutPage(QWidget *page)
{
    const QString version = QCoreApplication::applicationVersion();

    // —— 产品 Hero 卡（原型 .ap-about-hero：64px 圆角图标 + 19px 名称 + 12px 元信息）——
    {
        QWidget *secHero = beginSection(page, QString());
        QWidget *heroCard = groupCard(secHero);
        auto *heroLay = qobject_cast<QVBoxLayout *>(heroCard->layout());
        auto *hero = new QWidget(heroCard);
        auto *hv = new QVBoxLayout(hero);
        hv->setContentsMargins(20, 24, 20, 20);
        hv->setSpacing(8);
        hv->setAlignment(Qt::AlignHCenter);

        auto *icon = new QLabel(hero);
        icon->setObjectName(QStringLiteral("aboutHeroIcon"));
        icon->setFixedSize(64, 64);
        icon->setAlignment(Qt::AlignCenter);
        icon->setPixmap(QIcon(QStringLiteral(":/soleview.ico")).pixmap(
            QSize(64, 64), hero->devicePixelRatioF()));
        hv->addWidget(icon, 0, Qt::AlignHCenter);

        auto *name = new QLabel(QStringLiteral("SoleView"), hero);
        name->setObjectName(QStringLiteral("aboutHeroName"));
        name->setAlignment(Qt::AlignCenter);
        name->setMinimumHeight(28);
        hv->addWidget(name, 0, Qt::AlignHCenter);

        auto *ver = new QLabel(
            tr("版本 %1 · MIT 开源许可 · C++ & Qt 6 构建").arg(version.isEmpty() ? tr("未知") : version),
            hero);
        ver->setObjectName(QStringLiteral("aboutHeroVer"));
        ver->setAlignment(Qt::AlignCenter);
        ver->setMinimumHeight(20);
        hv->addWidget(ver, 0, Qt::AlignHCenter);

        auto *tagline = new QLabel(
            tr("专注速度与纯粹观感的开源 Windows 图片查看器，不收集任何使用数据，"
               "不含任何广告与推广内容。"), hero);
        tagline->setWordWrap(true);
        tagline->setAlignment(Qt::AlignCenter);
        tagline->setMaximumWidth(440);
        tagline->setMinimumWidth(360);
        tagline->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
        tagline->setObjectName(QStringLiteral("aboutHeroTagline"));
        hv->addWidget(tagline, 0, Qt::AlignHCenter);

        if (heroLay)
            heroLay->addWidget(hero);
    }

    // —— 链接：官网、GitHub 与 QQ 交流群 ——
    QWidget *secLinks = beginSection(page, tr("链接与社区"));
    const auto addLinkRow = [this, secLinks](
                                const QString &label,
                                const QString &desc,
                                const QString &text,
                                const QString &tip,
                                const QString &objName,
                                const QString &accName,
                                std::function<void(QPushButton *)> onClick) {
        SettingsDialog::SettingRowParts parts = addSettingRow(secLinks, label, desc);
        auto *link = new QPushButton(text, parts.row);
        link->setObjectName(objName);
        link->setCursor(Qt::PointingHandCursor);
        link->setAccessibleName(accName);
        link->setToolTip(tip);
        link->setFocusPolicy(Qt::TabFocus);   // 指针点击不抢焦点，环只随键盘来
        link->setProperty("settingsLink", true);
        parts.controls->addWidget(link, 0, Qt::AlignVCenter);
        connect(link, &QPushButton::clicked, this, [link, cb = std::move(onClick)]() {
            cb(link);
        });
        return link;
    };

    const auto openExternalUrl = [this](const QString &title, const QString &url) {
        // 外部网页：与语言页同一口径，只报告系统是否接受了打开请求，
        // 网络可达性不在应用内验证。
        if (!QDesktopServices::openUrl(QUrl(url))) {
            QMessageBox::warning(this, title,
                                 tr("无法打开浏览器。请手动访问：\n%1").arg(url));
        }
    };

    const QString websiteUrl = QStringLiteral("https://xdst2.github.io/soleview/");
    addLinkRow(tr("官方网站"), tr("项目主页与更新日志"),
               QStringLiteral("xdst2.github.io/soleview"), websiteUrl,
               QStringLiteral("websiteLinkBtn"), tr("打开 SoleView 官网"),
               [openExternalUrl, this, websiteUrl](QPushButton *) {
                   openExternalUrl(tr("官网"), websiteUrl);
               });

    const QString repoUrl = QStringLiteral("https://github.com/xdsT2/soleview");
    addLinkRow(tr("GitHub 仓库"), tr("源代码、Issue 反馈与 Release 下载"),
               QStringLiteral("github.com/xdsT2/soleview"), repoUrl,
               QStringLiteral("linkBtn"), tr("打开 SoleView GitHub 仓库"),
               [openExternalUrl, this, repoUrl](QPushButton *) {
                   openExternalUrl(tr("GitHub"), repoUrl);
               });

    const QString qqGroup = QStringLiteral("1134122173");
    auto qqCopyGen = std::make_shared<quint64>(0);
    addLinkRow(tr("QQ 交流群"), tr("点击群号可直接复制到剪贴板"), qqGroup,
               tr("点击复制 QQ 群号：%1").arg(qqGroup),
               QStringLiteral("qqGroupBtn"), tr("复制 SoleView QQ 交流群号"),
               [qqGroup, qqCopyGen](QPushButton *btn) {
                   if (QClipboard *cb = QApplication::clipboard()) {
                       cb->setText(qqGroup);
                   }
                   const quint64 gen = ++(*qqCopyGen);
                   btn->setText(tr("%1（已复制）").arg(qqGroup));
                   QPointer<QPushButton> safeBtn(btn);
                   QTimer::singleShot(2000, btn, [safeBtn, qqGroup, qqCopyGen, gen]() {
                       if (safeBtn && *qqCopyGen == gen) {
                           safeBtn->setText(qqGroup);
                       }
                   });
               });

    addHint(secLinks, tr("官网与 GitHub 在默认浏览器中打开；点击 QQ 交流群号可复制到剪贴板。"));

    applyPageRhythm(page);
}
