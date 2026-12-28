#include "SettingsDialog.h"
#include "PillToggle.h"
#include "SettingsMetrics.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QStandardItemModel>

namespace {
QList<QPair<QString, QString>> actionOptions()
{
    return {
        { QStringLiteral("none"),          QObject::tr("无操作") },
        { QStringLiteral("next"),          QObject::tr("翻下一张") },
        { QStringLiteral("prev"),          QObject::tr("翻上一张") },
        { QStringLiteral("next_frame"),    QObject::tr("下一帧") },
        { QStringLiteral("prev_frame"),    QObject::tr("上一帧") },
        { QStringLiteral("zoom_in"),       QObject::tr("放大") },
        { QStringLiteral("zoom_out"),      QObject::tr("缩小") },
        { QStringLiteral("pan"),           QObject::tr("拖拽平移") },
        { QStringLiteral("actual_size"),   QObject::tr("实际大小") },
        { QStringLiteral("fit"),           QObject::tr("适配窗口") },
        { QStringLiteral("slideshow"),     QObject::tr("幻灯片") },
        { QStringLiteral("fullscreen"),    QObject::tr("全屏切换") },
        { QStringLiteral("close"),         QObject::tr("关闭窗口") },
        { QStringLiteral("context_menu"),  QObject::tr("上下文菜单") },
        { QStringLiteral("open"),          QObject::tr("打开") },
        // 兼容旧配置的别名动作名（旧鼠标映射仍可指到它），行为与「打开」同一条入口。
        // 独立 crop 命令已在 4b643ff 退役，不再列为可选动作。
        { QStringLiteral("openfolder"),    QObject::tr("打开（备用键）") },
        { QStringLiteral("favorite"),      QObject::tr("收藏") },
        { QStringLiteral("del"),           QObject::tr("删除") },
    };
}
} // namespace

void SettingsDialog::buildMousePage(QWidget *page)
{
    QWidget *sec = beginSection(page, tr("鼠标设定"));
    // 两项均已接线：双击最大化/还原走 ImageCanvas::doubleClickRequested →
    // MainWindow 切换窗口；两侧单击翻页走 edgeTurnRequested，且老配置默认值
    // 做过一次性迁移（main.cpp 的 etc/migrated_side_click）。
    addSwitchRow(sec, tr("双击最大化 / 还原"), QString(),
                 "mouse/dblclick_maximize", false, true);
    addSwitchRow(sec, tr("单击屏幕两侧时翻页"), QString(),
                 "mouse/click_side_pageturn", false, false);

    sec = beginSection(page, tr("按键映射"));

    // 翻页批次 2（2026-11-20）：按键与手势独立映射。中键拆成「单击 / 拖动」
    // 两行，滚轮上下各自一行、单向「无」只停用该方向。左/右/X/Y 键由
    // ImageCanvas 判定后发 mouseActionRequested → MainWindow::onMouseAction
    // 派发；中键单击与滚轮翻页走同一派发器；none 保留内置行为（左键拖拽、
    // 右键菜单等）。支持矩阵外的档位灰显并说明原因，不做假开关。
    struct BtnDef { const char *key; const char *label; const char *def; bool configurable; };
    static const BtnDef btns[] = {
        { "mouse/btn_left",         QT_TR_NOOP("鼠标左键"),   "none",       true },
        { "mouse/btn_middle_click", QT_TR_NOOP("中键单击"),   "fullscreen", true },
        { "mouse/btn_middle_drag",  QT_TR_NOOP("中键拖动"),   "pan",        true },
        { "mouse/btn_right",        QT_TR_NOOP("鼠标右键"),   "none",       true },
        { "mouse/btn_x",            QT_TR_NOOP("X 键"),       "none",       true },
        { "mouse/btn_y",            QT_TR_NOOP("Y 键"),       "none",       true },
        { "mouse/wheel_up",         QT_TR_NOOP("滚轮向上"),   "zoom_in",    true },
        { "mouse/wheel_down",       QT_TR_NOOP("滚轮向下"),   "zoom_out",   true },
    };

    const auto opts = actionOptions();
    for (int i = 0; i < 8; ++i) {
        const BtnDef &b = btns[i];
        SettingsDialog::SettingRowParts parts = addSettingRow(sec, tr(b.label), QString());
        auto *combo = makePopupCombo(parts.row);
        for (const auto &opt : opts)
            combo->addItem(opt.second, opt.first);
        const QString key = QString::fromUtf8(b.key);
        // 支持矩阵（2026-12-13 扩容）：动作表里除「拖拽平移」外，其余动作在
        // 8 个键位上全部可选可用。平移是持续手势，只在带拖动阶段的入口有意义：
        //   左键——拖动已内置平移，再选 pan 等于无操作，灰显；
        //   中键单击 / 滚轮——没有拖动阶段，灰显。
        // 右键 / X / Y 的 pan 走画布「按住拖动平移」；中键拖动选非 pan 档时
        // 在松手且确实拖动过之后触发一次动作（见 ImageCanvas 鼠标事件实现）。
        QString denyPanTip;
        if (key == QLatin1String("mouse/btn_left")) {
            denyPanTip = tr("左键拖动已内置平移，无需再映射「拖拽平移」");
        } else if (key == QLatin1String("mouse/btn_middle_click")) {
            denyPanTip = tr("单击手势没有拖动阶段；平移请用「中键拖动」设置");
        } else if (key == QLatin1String("mouse/wheel_up")
                   || key == QLatin1String("mouse/wheel_down")) {
            denyPanTip = tr("滚轮没有拖动阶段；平移请用鼠标拖动");
        }
        if (!denyPanTip.isEmpty()) {
            for (int j = 0; j < opts.size(); ++j) {
                if (opts[j].first != QLatin1String("pan"))
                    continue;
                if (auto *model = qobject_cast<QStandardItemModel *>(combo->model())) {
                    if (auto *item = model->item(j)) {
                        item->setEnabled(false);
                        item->setToolTip(denyPanTip);
                        item->setData(denyPanTip, Qt::UserRole + 1);
                    }
                }
            }
        }
        // 2026-11-17：与分组页脚同一句话，不再在每个下拉上重复一遍。
        combo->setCursor(Qt::PointingHandCursor);
        combo->setFixedHeight(SettingsMetrics::kComboH);
        combo->setProperty("reqW", 170);
        combo->setFixedWidth(170);
        parts.controls->addWidget(combo, 0, Qt::AlignVCenter);

        if (!b.configurable)
            markUnavailable(parts.row);   // 整行（行标签 + 下拉）一起灰

        m_mouseRows.append({ combo, QString::fromUtf8(b.key), QString::fromUtf8(b.def) });
    }

    addHint(sec, tr("「无」保留内置行为：左键拖拽平移、边缘单击翻页、右键菜单。"
                    "中键单击与拖动分别设置（默认单击全屏、拖动平移）；滚轮上下独立生效，"
                    "单向选「无」只停用该方向。右键 / X / Y 选「拖拽平移」后按住拖动即可平移；"
                    "中键拖动选其它动作时在松手后触发一次。映射在下次触发该按键时生效。"));
    applyPageRhythm(page);
}
