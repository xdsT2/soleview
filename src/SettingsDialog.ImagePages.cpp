#include "SettingsDialog.h"
#include "DecodeService.h"
#include "PerfBudget.h"
#include "PillToggle.h"
#include "TileStore.h"
#include "SettingsMetrics.h"

#include <QComboBox>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>

#include <memory>

void SettingsDialog::buildRenderQualityPage(QWidget *page)
{
    // 2026-12-10 拆分：原「图像处理」的渲染 / 旋转保存 / 色彩管理独立成「渲染与画质」页。
    // 键、默认值、即时链路保持原样。
    QWidget *sec = beginSection(page, tr("渲染"));
    // 批次05 #29：默认值与运行态对齐——首装无 key 时 Config::interpolation() 是
    // bicubic（"1"），旧 UI 写死 "0"（还标成「最近邻」）等于谎报运行档位。
    // 三档名按运行态口径写：0 = 双线性、1 = 双三次、2 = Lanczos。
    // #110：三档插值 → 分段控制器（原型 .ap-seg）。
    auto *interpCombo = addSegRow(sec, tr("插值算法"),
                tr("缩放重采样策略：双线性最快、双三次为默认、Lanczos 最锐利"),
                "imageproc/interpolate", QStringLiteral("1"),
                { { "0", tr("双线性") }, { "1", tr("双三次") },
                  { "2", tr("Lanczos") } });
    pageDescToRowTip(interpCombo, tr("缩放重采样时使用；双线性最快、双三次为默认，Lanczos 最锐"));
    m_liveCombos.append({ interpCombo, QStringLiteral("imageproc/interpolate"),
                          tr("插值算法"), QString() });
    // 批次04 #20：强锐化即时项，切换当场重采样；与批次05 共用同一控件，只建一次。
    // #110：条件联动（原型 disabled: r.interpolate !== '2'）——仅 Lanczos 档可开，
    // 切到双线性 / 双三次时整行控件灰显不可点，避免出现「勾着却不生效」的假开关。
    ToggleRow sharpRow = addToggleRow(sec, tr("使用强锐化滤镜"),
                                      tr("仅在 Lanczos 且缩小到 100% 以下时生效"),
                                      tr("使用强锐化滤镜"));
    PillToggle *sharp = sharpRow.toggle;
    sharp->setProperty("cfgKey", QStringLiteral("imageproc/strong_sharpen"));
    m_chkBinds.append({ sharp, "imageproc/strong_sharpen", false, false });
    m_liveChecks.append({ sharp, "imageproc/strong_sharpen", false, false });
    const auto syncSharp = [sharpRow, interpCombo]() {
        if (!sharpRow.toggle)
            return;
        const bool lanczos = interpCombo
                             && interpCombo->currentData().toString() == QLatin1String("2");
        sharpRow.toggle->setEnabled(lanczos);
        if (sharpRow.label)
            sharpRow.label->setEnabled(lanczos);
        if (sharpRow.desc)
            sharpRow.desc->setEnabled(lanczos);
        if (sharpRow.row) {
            sharpRow.row->setCursor(lanczos ? Qt::PointingHandCursor : Qt::ArrowCursor);
            sharpRow.row->setToolTip(lanczos
                ? tr("Lanczos 且缩小到 100% 以下时生效")
                : tr("仅在插值算法选择 Lanczos 时可启用"));
        }
    };
    if (interpCombo) {
        connect(interpCombo, &QComboBox::currentIndexChanged, this,
                [syncSharp](int) { syncSharp(); });
    }
    syncSharp();

    // 图片旋转保存方式（#6）：三档下拉，键 config/rotate_save_mode，默认仅预览。
    // 写回只改方向元数据、不重编码压缩数据；旧版「旋转后自动保存」布尔开关已并入本档。
    sec = beginSection(page, tr("旋转保存"));
    // #110：三档旋转保存方式 → 分段控制器（原型 .ap-seg）。
    addSegRow(sec, tr("图片旋转保存方式"),
              tr("仅改预览角度，或将旋转 / 翻转无损写回原文件方向元数据"),
              "rotate_save_mode", QStringLiteral("0"),
              { { "0", tr("仅预览") }, { "1", tr("手动保存") },
                { "2", tr("自动保存") } });

    // —— 色彩管理（随本页：与渲染 / 画质同属显示链路）——
    sec = beginSection(page, tr("色彩管理"));
    auto *iccFile = addSwitchRow(sec, tr("使用图片文件的 ICC 设置"), QString(),
                 "imageproc/image_icc", false, true);
    pageDescToRowTip(iccFile, tr("打开带非 sRGB ICC 的图片时按配置转换上屏"));
    auto *iccMonitor = addSwitchRow(sec, tr("使用监视器的 ICC 设置"),
                                    tr("SDR 验证版：显示出口把 sRGB 转到当前屏幕关联配置；"
                                       "已开 Windows 自动颜色管理的屏幕跳过，跨屏自动重估"),
                                    "imageproc/monitor_icc", false, false);
    pageDescToRowTip(iccMonitor, tr("无有效配置或转换失败时保持 sRGB 显示，原因见临时目录日志"));

    // 本页即时项（插值算法 / 强锐化）的状态行，贴在页首。
    m_imageProcLiveNote = addLiveNote(page);
    applyPageRhythm(page);
}

void SettingsDialog::buildCacheLoadPage(QWidget *page)
{
    // 2026-12-10 拆分：原「图像处理」的缓存与载入 + RAW 图片独立成页。
    // 键、默认值、即时下发链路保持原样。
    // 页级「恢复本页默认」：缓存上限是数值框，不在绑定表里。
    registerPageKey(QStringLiteral("imageproc/cache_size_mb"));
    QWidget *sec = beginSection(page, tr("缓存与载入"));
    // #96：四档性能预算。首次默认「自动」——按本机物理内存落档（<7 / 7~28 / ≥28 GiB）。
    // 切档会同步刷新下方「缓存大小」的建议上限；用户之后手改数值框则以手改值为准。
    {
        const qint64 phys = DecodeService::instance().ledger().totalPhysBytes();
        const double gib = double(phys) / (1024.0 * 1024.0 * 1024.0);
        const PerfBudget::Tier autoTier = PerfBudget::autoTierFor(phys);
        const auto tierName = [](PerfBudget::Tier t) {
            switch (t) {
            case PerfBudget::Tier::Low:       return tr("低档");
            case PerfBudget::Tier::Medium:    return tr("中档");
            case PerfBudget::Tier::High:      return tr("高档");
            case PerfBudget::Tier::Unlimited: return tr("无限制");
            }
            return tr("中档");
        };
        m_perfBudget = addComboRow(sec, tr("性能预算"),
            tr("本机物理内存 %1 GiB，自动档推荐「%2」。决定缓存上限建议值，以及大图冷开"
               "是否整图 1:1 直出（超限一律回落单遍流式，不会报错拒开）")
                .arg(gib, 0, 'f', 1).arg(tierName(autoTier)),
            "imageproc/perf_budget", QStringLiteral("-1"),
            { { QStringLiteral("-1"), tr("自动（推荐）") },
              { QStringLiteral("0"), tr("低档") },
              { QStringLiteral("1"), tr("中档") },
              { QStringLiteral("2"), tr("高档") },
              { QStringLiteral("3"), tr("无限制") } });
    }
    // 批次04 #21：缓存下一张改为即时项——打开即当场预读前后相邻图，关闭即停止发新预读。
    auto *cacheNext = addSwitchRow(sec, tr("缓存下一张图片"),
                                   tr("后台静默预读前后相邻图片，提升连续翻页流畅度"),
                                   "imageproc/cache_image", false, true);
    m_liveChecks.append({ cacheNext, "imageproc/cache_image", false, false });
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(sec, tr("缓存大小"),
                                              tr("全尺寸解码缓存占用上限（64–4096 MB）"));
        // #110：原型 .ap-range 118×4 轨道 + 16px 白色滑块 + 72px 数值框。
        auto *slider = new QSlider(Qt::Horizontal, parts.row);
        slider->setObjectName(QStringLiteral("cacheSizeSlider"));
        slider->setRange(64, 4096);
        slider->setSingleStep(64);
        slider->setPageStep(512);
        slider->setFixedWidth(118);
        slider->setCursor(Qt::PointingHandCursor);
        slider->setAccessibleName(tr("缓存大小滑杆"));
        parts.controls->addWidget(slider, 0, Qt::AlignVCenter);

        m_cacheSize = new QSpinBox(parts.row);
        m_cacheSize->setRange(64, 4096);   // 与 Config::cacheSizeMb() 同一夹取口径（批次04 #22）
        // 键入过程不逐字符下发：只有 Enter / 失焦（或按钮）提交一次，避免
        // 「输入 1→2→0→4→8」把缓存上限来回抖成 64 的中间态。
        m_cacheSize->setKeyboardTracking(false);
        m_cacheSize->setButtonSymbols(QAbstractSpinBox::NoButtons);
        m_cacheSize->setFixedHeight(SettingsMetrics::kComboH);
        m_cacheSize->setFixedWidth(72);
        m_cacheSize->setAlignment(Qt::AlignCenter);
        m_cacheSize->setAccessibleName(tr("缓存大小"));
        parts.controls->addWidget(m_cacheSize, 0, Qt::AlignVCenter);
        auto *mb = new QLabel(tr("MB"), parts.row);
        mb->setObjectName(QStringLiteral("rowUnit"));
        parts.controls->addWidget(mb, 0, Qt::AlignVCenter);

        // 滑杆 ↔ 数值框双向同步：数值框仍是唯一落盘入口（valueChanged →
        // applyCacheSizeLive），回滚 / 性能预算改值时滑杆跟着走。
        connect(slider, &QSlider::valueChanged, this, [this](int v) {
            if (m_cacheSize && m_cacheSize->value() != v)
                m_cacheSize->setValue(v);
        });
        connect(m_cacheSize, &QSpinBox::valueChanged, slider, [slider](int v) {
            const QSignalBlocker b(slider);
            slider->setValue(v);
        });
    }
    // K5：持久开关（默认开）。关掉只影响下一次打开，当前画面继续可用。
    {
        auto *tileSwitch = addSwitchRow(sec, tr("使用大图磁盘瓦片缓存"),
            tr("关闭后下一次打开大图走原有解码路径；当前已打开的图不变"),
            "imageproc/tile_store", false, true);
        m_liveChecks.append({ tileSwitch, "imageproc/tile_store", false, true });
    }
    // K5/C11（A11）：大图缓存占用 + 清除。只清磁盘瓦片，绝不触碰
    // ImageCanvas / ImageCache → 当前画面像素不变；失败只用行内文案，不弹模态框。
    {
        SettingsDialog::SettingRowParts parts = addSettingRow(
            sec, tr("大图缓存"),
            tr("PNG 磁盘瓦片占用；清除只删缓存文件，不改变当前画面"));
        m_tileUsageLabel = new QLabel(parts.row);
        m_tileUsageLabel->setObjectName(QStringLiteral("rowTag"));
        m_tileUsageLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_tileClearButton = addButton(parts.row, tr("清除"));
        m_tileClearButton->setObjectName(QStringLiteral("tileStoreClear"));
        connect(m_tileClearButton, &QPushButton::clicked, this, [this]() {
            if (m_tileClearBusy) {
                return;   // 重复点击直接忽略，不排队第二次清理
            }
            m_tileClearBusy = true;
            m_tileClearButton->setEnabled(false);
            refreshTileUsage(false);   // 先显示「统计/清理中…」
            auto failed = std::make_shared<int>(0);
            auto *watcher = new QFutureWatcher<int>(this);
            connect(watcher, &QFutureWatcher<int>::finished, this,
                    [this, watcher, failed]() {
                watcher->deleteLater();
                m_tileClearBusy = false;
                if (m_tileClearButton) {
                    m_tileClearButton->setEnabled(true);
                }
                refreshTileUsage(*failed > 0);   // 仅真实删除失败才提示残留
            });
            watcher->setFuture(DecodeService::instance().submit(
                DecodeService::Lane::Background,
                [failed]() { return TileStore::wipeAll(failed.get()); }));
        });
        parts.controls->addWidget(m_tileUsageLabel, 0, Qt::AlignVCenter);
        parts.controls->addWidget(m_tileClearButton, 0, Qt::AlignVCenter);
        refreshTileUsage(false);
    }
    auto *previewMode = addSwitchRow(sec, tr("先显示低品质图片以加速渲染"), QString(),
                                     "imageproc/preview_mode", false, true);
    pageDescToRowTip(previewMode, tr("开启时大图先按视口尺寸出一张快帧，随后替换为清晰全图；"
                                "关闭后直接等全图上屏"));
    // 批次05 #24：注册为即时项——切换即改解码策略（下一次打开大图就能看到
    // 先模糊后清晰 / 直接清晰），失败注入时开关退回、配置不写。
    m_liveChecks.append({ previewMode, "imageproc/preview_mode", false, false });

    // RAW（原「杂项 · RAW 图片」组）：三条开关的消费点都在解码链路。
    sec = beginSection(page, tr("RAW 图片"));
    auto *noRaw = addSwitchRow(sec, tr("不打开 RAW 图片文件"),
                               tr("开启后打开 RAW 只提示「已在设置中禁用 RAW 解码」；"
                                  "已在屏上的图不撤掉"),
                               "etc/no_raw_load", false, false);
    pageDescToRowTip(noRaw, tr("拦的是「打开」这一步：翻到 RAW 时同样给这条提示，不显示也不解码"));
    // 批次21 #82：即时项——切换即下发运行态并写盘，关闭设置后保留。
    m_liveChecks.append({ noRaw, "etc/no_raw_load", false, false });
    auto *skipRaw = addSwitchRow(sec, tr("打开 JPEG 文件时，不打开同名 RAW 文件"),
                                 tr("只影响打开 JPEG 时是否带出同目录同名 RAW；"
                                    "直接打开 RAW 时列表照旧全带"),
                                 "etc/skip_raw_when_jpg", false, true);
    pageDescToRowTip(skipRaw, tr("切换后立即重扫当前文件夹，不用重新打开目录"));
    // 批次21 #83：即时项——切换即重扫当前目录并写盘，关闭设置后保留。
    m_liveChecks.append({ skipRaw, "etc/skip_raw_when_jpg", false, true });
    // #84 RAW 缩略图：批次22 起为即时项，注册进 m_liveChecks 走「下发运行态 →
    // 写盘 → 失败回退」链路；与 #82 noRawLoad() 的 && 短路联动由消费点保留。
    auto *rawThumb = addSwitchRow(sec, tr("打开 RAW 图片文件时，显示已有缩略图"),
                 QString(),
                 "etc/raw_thumbnail", false, true);
    m_liveChecks.append({ rawThumb, "etc/raw_thumbnail", false, false });
    // 本页即时项的状态行：批次05 起统一由 addLiveNote(page) 贴在页首
    // （批次21 原来的「贴在本页中段」标签已并入同一条，避免一页两条）。

    // 本页即时项（缓存下一张 / 瓦片缓存 / 预读快帧 / RAW 三项）的状态行，贴在页首。
    m_cacheLiveNote = addLiveNote(page);
    applyPageRhythm(page);
}

void SettingsDialog::refreshTileUsage(bool clearFailed)
{
    if (!m_tileUsageLabel) {
        return;
    }
    const quint64 gen = ++m_tileStatsGeneration;   // 每次请求作废上一次迟到回投
    m_tileUsageLabel->setText(tr("统计中…"));
    m_tileUsageLabel->setToolTip(QString());
    // QFutureWatcher 的 finished 在 GUI 线程发出；窗口析构时 watcher 随 parent 销毁，
    // 后台任务继续跑完也不会回调已销毁的控件（避免 shutdown 期跨线程 invokeMethod 竞态）。
    auto *watcher = new QFutureWatcher<qint64>(this);
    connect(watcher, &QFutureWatcher<qint64>::finished, this,
            [this, watcher, gen, clearFailed]() {
        watcher->deleteLater();
        if (gen != m_tileStatsGeneration || !m_tileUsageLabel) {
            return;
        }
        const qint64 bytes = watcher->result();
        QString text;
        if (bytes >= (qint64(1) << 30)) {
            text = tr("%1 GiB").arg(double(bytes) / double(qint64(1) << 30), 0, 'f', 2);
        } else if (bytes >= (qint64(1) << 20)) {
            text = tr("%1 MB").arg(double(bytes) / double(qint64(1) << 20), 0, 'f', 1);
        } else if (bytes >= 1024) {
            text = tr("%1 KB").arg(double(bytes) / 1024.0, 0, 'f', 0);
        } else {
            text = tr("%1 B").arg(bytes);
        }
        if (clearFailed && bytes > 0) {
            text = tr("%1 · 部分文件未能清除").arg(text);
        }
        m_tileUsageLabel->setText(text);
        m_tileUsageLabel->setToolTip(tr("实际占用 %1 字节").arg(bytes));
    });
    watcher->setFuture(DecodeService::instance().submit(
        DecodeService::Lane::Background, []() { return TileStore::totalBytes(); }));
}
