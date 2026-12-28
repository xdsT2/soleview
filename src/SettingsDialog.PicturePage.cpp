#include "SettingsDialog.h"
#include "PillToggle.h"
#include "SettingsDialogWidgets.h"
#include "SettingsMetrics.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>

void SettingsDialog::buildPictureInfoPage(QWidget *page)
{
    // 2026-12-10 拆分：原「外观与显示」的画面信息 + 画布与透明背景独立成页。
    // 键、默认值与即时下发链路（m_liveChecks / m_liveCombos）全部不变。
    QWidget *sec = nullptr;

    // —— 画面信息（原浏览页视觉项整体搬入）——
    sec = beginSection(page, tr("画面信息"));
    auto *sideArrows = addSwitchRow(sec, tr("显示侧边箭头"),
                                    tr("鼠标移近左右边缘时显示翻页箭头"),
                                    "view/show_side_arrow", false, true);
    auto *overlayName = addSwitchRow(sec, tr("显示文件名浮层"),
                                     tr("隐藏顶端菜单时按 Shift+Tab 显隐"),
                                     "view/overlay_filename", false, false);
    auto *animInfo = addSwitchRow(sec, tr("显示动画播放控制"),
                                  tr("GIF / MNG 时显示底部播放控制栏与帧号"),
                                  "view/show_anim_control", false, true);
    pageDescToRowTip(animInfo, tr("GIF / MNG 时显示底部播放控制栏，并在信息行显示「第 n/N 帧」；关闭后两者一并隐藏"));
    auto *zoomInfo = addSwitchRow(sec, tr("显示缩放浮标"),
                                  tr("缩放时在画面角落浮现当前倍率"),
                                  "view/show_zoom_control", false, true);
    auto *tooltip = addSwitchRow(sec, tr("显示鼠标悬浮提示"),
                                 tr("悬停工具按钮时显示功能说明"),
                                 "view/show_tooltip", false, true);
    auto *smallFont = addSwitchRow(sec, tr("用小字体显示 EXIF / 文件信息"),
                                   tr("以更紧凑的字号展示拍摄参数与元数据"),
                                   "view/exif_small_font", false, false);
    m_liveChecks.append({ smallFont, "view/exif_small_font", false, false });
    m_liveChecks.append({ sideArrows, "view/show_side_arrow", false, false });
    m_liveChecks.append({ zoomInfo, "view/show_zoom_control", false, false });
    m_liveChecks.append({ animInfo, "view/show_anim_control", false, false });

    m_liveChecks.append({ overlayName, "view/overlay_filename", false, false });
    m_liveChecks.append({ tooltip, "view/show_tooltip", false, false });

    // —— 画布与透明背景（原「图像处理 · 透明背景」组）——
    sec = beginSection(page, tr("画布与透明背景"));
    // UI-001 §3.8：画布背景只有「棋盘 / 纯色」二选一，颜色自动跟随应用深浅
    // 主题；背景由绘制层铺满整个画布视口，不烘焙进图像。
    // #110：棋盘 / 纯色两档 → 分段控制器（原型 .ap-seg）。
    auto *canvasBgCombo = addSegRow(sec, tr("画布背景"),
                tr("铺满整个画布视口，颜色随深浅主题自动适配"),
                "imageproc/canvas_bg", QStringLiteral("checker"),
                { { "checker", tr("棋盘格") }, { "solid", tr("纯色") } });
    pageDescToRowTip(canvasBgCombo, tr("铺满整个画布视口，颜色随深浅主题自动变化，切换主题即时生效"));
    auto *transparency = addSwitchRow(sec, tr("显示透明区域"),
                 tr("关闭后透明像素直接透出画布背景"),
                 "imageproc/show_transparency", false, true);
    pageDescToRowTip(transparency, tr("棋盘格固定在屏幕坐标，不随图片缩放和平移"));
    addSwitchRow(sec, tr("图片阴影"),
                 tr("在图片边缘增加一圈柔和阴影，浅色背景下也清晰可见边界（仅预览）"),
                 "imageproc/canvas_shadow", false, false);

    // GIF 透明背景（翻页批次 2，2026-11-20 重新暴露 + 自定义取色）：
    // 只影响 GIF 显示铺底，源文件/复制/导出保持原透明信息。旧 0..3 档语义
    // 不变；新增第 5 档「自定义颜色」，选色独立存 imageproc/gif_custom_color。
    registerPageKey(QStringLiteral("imageproc/gif_custom_color"));
    m_gifBgCombo = addComboRow(sec, tr("GIF 透明背景"),
                               tr("仅影响 GIF 屏幕铺底，源文件、复制与导出保持原透明信息"),
                               "imageproc/gif_transparent", QStringLiteral("0"),
                               {{QStringLiteral("0"), tr("默认调色板")},
                                {QStringLiteral("1"), tr("白色")},
                                {QStringLiteral("2"), tr("黑色")},
                                {QStringLiteral("3"), tr("中灰背景")},
                                {QStringLiteral("4"), tr("自定义颜色")}},
                               SettingsMetrics::kPageCtlW);
    pageDescToRowTip(m_gifBgCombo, tr("只影响 GIF 显示铺底；源文件、复制与导出保持原透明信息"));
    // #110：自定义铺底色改为 22px 圆形色板（原型 .ap-swatch），
    // 隐藏的取色按钮保留「任意取色」能力与既有探针锚点。
    auto gifColorParts = addSettingRow(
        sec, tr("自定义铺底颜色"),
        tr("当上方选择「自定义颜色」时生效"));
    m_gifColorBtn = new QPushButton(gifColorParts.row);
    m_gifColorBtn->setObjectName(QStringLiteral("gifColorBtn"));
    m_gifColorBtn->hide();
    auto *swatchHost = new QWidget(gifColorParts.row);
    swatchHost->setObjectName(QStringLiteral("gifSwatchHost"));
    auto *swatchLay = new QHBoxLayout(swatchHost);
    swatchLay->setContentsMargins(0, 0, 0, 0);
    swatchLay->setSpacing(6);
    static const char *kSwatches[] = { "#2C2C2E", "#FFFFFF", "#000000",
                                      "#8E8E93", "#0A84FF", "#30D158" };
    for (const char *hex : kSwatches) {
        auto *sw = makeAppleSwatch(QString::fromLatin1(hex), false, swatchHost);
        sw->setProperty("colorHex", QString::fromLatin1(hex));
        connect(sw, &QPushButton::clicked, this, [this, hex]() {
            const QString value = QString::fromLatin1(hex);
            applyInstantValue(QStringLiteral("imageproc/gif_custom_color"), value);
            syncGifColorRow();
        });
        swatchLay->addWidget(sw, 0, Qt::AlignVCenter);
    }
    gifColorParts.controls->addWidget(swatchHost, 0, Qt::AlignVCenter);
    pageDescToRowTip(swatchHost, tr("点击色板选择 GIF 透明区域的铺底颜色，选色即时重绘当前 GIF"));
    // 三个控件都即时预览（批次05 #27/#28 复验口径）：写盘与运行态下发统一走
    // applyLiveCombo / applyLiveCheck —— 下拉变更先下发画布，成功才写盘；
    // 失败把选中项退回上次成功值，不留下「配置变了、画面没变」的分叉。
    m_liveCombos.append({ m_gifBgCombo, QStringLiteral("imageproc/gif_transparent"),
                          tr("GIF 透明背景"), QString() });
    m_liveCombos.append({ canvasBgCombo, QStringLiteral("imageproc/canvas_bg"),
                          tr("画布背景"), QString() });
    m_liveChecks.append({ transparency, "imageproc/show_transparency", false, false });
    for (const ChkBind &b : m_chkBinds) {
        if (qstrcmp(b.key, "imageproc/canvas_shadow") != 0)
            continue;
        m_liveChecks.append({ b.cb, "imageproc/canvas_shadow", false, false });
    }
    m_browseLiveNote = addLiveNote(page);

    applyPageRhythm(page);
}
