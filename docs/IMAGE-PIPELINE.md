# 图像管线：现状核查与演进路线

## 2026-12-27 更新

原生 TIFF 瓦片浏览仍保留 ICC 限制。另有一条**整图解码**路径，供至少 6400 万像素、通过整图尺寸与内存检查的本地分块 TIFF 使用。[TiffFullFrame](../src/TiffFullFrame.cpp) 只接单页正向、8 位交错 RGB、LZW、含有效 RGB 配置文件及物理分辨率的图。各线程独立打开文件、核对布局，按行填充同一张 RGB32 图。后续色彩管理、复制和另存继续用整图流程。线程池满时由当前线程读完。条件不符或读取失败时沿用 Qt 插件，过期任务直接放弃。

诊断日志中的 `read-decode-done` 带 `tiff-full-tiles` 表示命中。启用 libtiff 的构建可运行 `soleview-tiled-parallel-test.exe --compare-icc <文件.tif>`，核对 Qt 插件与并行解码的分辨率、ICC、原始像素和转换到 sRGB 后的像素。比较需同时保留多张全图，预检按 12 字节每像素且不超过可用物理内存的 60% 计算。

以下保留 0.9.2 核查记录。

> 原于 2026-12-11 基于 `src/` 实际代码核查，2026-12-16 对照 `v0.9.2`（`0e5802e`）补充最新进展，非文档推断。
> 结论先行：**调度层已到生产级，不构成瓶颈；成像层在 0.9.2 已补齐中灰曝光、四条全局色调映射曲线、Ultra HDR JPEG 与流式瓦片 ICC，剩余真短板集中在局部自适应色调映射与原生分块 TIFF 的 ICC 互斥。**

---

## 一、核查结论

`ARCHITECTURE.md` 已于 2026-12-14 同步至 `v0.9.2` 并覆盖瓦片 / 金字塔 / RHI 概览；本文聚焦图像管线的现状核查与成像层演进。按代码实际形态，管线分两段：

**调度层（读哪块、什么时候读、读多少）** —— 完备。

| 机制 | 位置 | 说明 |
|---|---|---|
| 瓦片源抽象 | `ITileSource.h` | 换源不改调用方；`PyramidEngine` 与 `TileStoreSource` 两个实现 |
| 瓦片持久化 | `TileStore.h` / `TileStoreSource.h` | `tiles/v3` 256 行带打包（`.svp` 块索引 + CRC32 + 原子整带写盘），已落盘层由 `TileStoreSource` 走后台异步并发读盘（GUI 线程零同步读盘） |
| 性能预算闸门 | `PerfBudget.h` | 四档预算（低 / 中 / 高 / 无限制）控制冷开整图直出上限，超档位或超可用物理内存 60% 自动回落单遍流式 |
| LOD 选层 | `PyramidMath::chooseLevel()` | `|log2(ratio)|` 打分，选「每层像素最接近 1 屏幕像素」的层 |
| 视口命中 | `PyramidMath::visibleTileSpan()` | 边界块必含、不越界 |
| 句柄池 | `PyramidEngine::m_readPool` | 每 worker 独占 `TIFF*`；池锁与 `m_ioMutex` 分离，借还不串行化并发读块 |
| 并发上限 | `PyramidEngine::maxReadHandles()` | `min(核数/2, 4)`，受独立 raster 缓冲约束 |
| 多车道 | `ImageCache.h` | 全图 FIFO 单飞 / 预览快车道 / 拖动通道 / 预读 / 缩略图两级 |
| 代次隔离 | `ImageCache::bumpGeneration()` | 连续翻页旧结果作废，A→B→A 可区分 |
| 取消检查点 | `ImageCache::m_cancelToken` | QtConcurrent 不可中断，worker 自埋检查点 |
| 全局预算 | `MemoryBudgetLedger` + `evictForBudget()` | 跨源淘汰，瓦片源可被 `trimTileCache()` 回收 |

**成像层（读到像素之后怎么变成屏幕上的颜色）** —— 0.9.2 已补齐基础 HDR 链路，但仍有结构性缺口。

---

## 二、短板分级

### P0（顺带修，非攻坚）

**`PyramidTileCache` 的 LRU 是 O(n) 线性操作。**

`ITileSource.h:219` 的 `m_lru` 是 `QVector<quint64>`，`find()` 走 `removeOne()`（线性扫描 + 整段搬移），`insert()` 淘汰走 `takeFirst()`（同类搬移）。

规模核实：`PyramidEngine.cpp:784` 的 `kCacheLimit = 96 MB`，约 **384 块** 256² RGBA。

按 384 元素、单帧命中约 20 块估算，每帧开销在**几十微秒**量级，占 16ms 帧预算不到千分之三。**不是瓶颈。**

但这是「免费的正确性」：改成 `QHash<key, QList<key>::iterator>` + `QList`，命中 O(1) 提尾，约 30 行，不触碰任何线程语义。有空再做，别为它停下手里的事。

### P1（真短板，值得排期）

**P1-1：tone mapping 仍全为全局曲线，缺局部自适应。**

当前代码存在两条并行的 SDR 映射实现：

- **线性 HDR 专用链路（`HdrPreview.cpp`，0.9.2 重写）**：服务 Radiance `.hdr`/`.pic`、OpenEXR `.exr`（`HdrExrDecode`）以及 0.9.2 新增的 **Ultra HDR JPEG 增益图**（`UltraHdrLoader`，随仓静态 `libultrahdr`）。相比 0.9.1 已完成关键升级：
  - 自动曝光改为有效非黑像素亮度的**对数平均（几何平均）锚定中灰 `kMidGreyKey = 0.18`**（`whitePoint()` 的 99.5% 分位仅保留作高光参考，不再参与曝光归一化），解决有太阳就整幅发暗、无极端高光就过曝的基准漂移；
  - 在 RGB 域内置四条公开色调映射曲线（`CurveKind`）：**AgX（默认）**、**ACES Fitted**（Stephen Hill 拟合）、**Khronos PBR Neutral**、**亮度域 Reinhard**，避免逐通道压缩导致高光偏色；
  - 输出 8bit sRGB 时叠加确定性 **Interleaved Gradient Noise（IGN）抖动**消色带，保证多线程分块与单线程逐像素一致。
- **主窗口 HDR 输出**由 `MainWindow.Hdr.cpp` 协调。自动模式尊重 JPEG 元数据识别开关，开启模式允许已验证的增益图，关闭模式使用 JPEG 底图。Radiance 和 OpenEXR 在关闭模式仍有正常的 SDR 预览。曝光只在当前会话有效。大尺寸 JPEG 先检查 APP1/APP2，避免增益图被只读底图的分块路径截走。
  - 屏幕状态按窗口所在的显示器查询。Windows HDR 激活、内存足够时，主解码保留线性 Rec.709 半浮点像素。D3D11 使用 [scRGB 浮点交换链](https://learn.microsoft.com/en-us/windows/win32/direct3darticles/high-dynamic-range)和[当前屏幕的 SDR 参考白](https://learn.microsoft.com/en-us/windows/win32/api/wingdi/ns-wingdi-displayconfig_sdr_white_level)，由 DirectComposition 在图片区域呈现，避开浮层和按钮。只有成功提交后面板才标记 HDR 输出。
  - 原生帧上限为单边 16384 像素、总计 64 × 1024² 像素，还受内存预算限制。普通屏幕、驱动不支持、旋转翻转、反色、Gamma、图片效果、裁剪、实况、双页及资源不足时继续显示 SDR。截图、复制、导出仍使用 SDR 帧。大幅增益图在 SDR 屏幕拖动曝光时复用测光样本，松手后再更新完整分辨率。同图刷新会保留视口和编辑状态。
  - 已知 HDR 候选在发出主解码请求前探测屏幕，普通图片将首次探测推迟到开图后。如遇 [DXGI_STATUS_OCCLUDED](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/dxgi-status)，保留交换链并延迟探测可见性，恢复时重新提交当前视图。切图、最小化或退出原生输出会结束重试。
  - `hdr-viewer.smoke` 验证主窗口分流、开关、曝光、保留旋转和反色及回退。Windows 上 `soleview-hdr-output-test.exe --composition` 验证浮点读回、控件遮挡、模拟呈现中断和隐藏窗口的交换链。实际亮度和跨屏切换仍需在已开启 HDR 的系统上验收。
- **16bit / 浮点通用回退链路（`ToneMap.cpp`，172 行）**：保留 Narkowicz 2015 ACES 近似 + 99.5% 分位白点 + 采样封顶 40 万点 + 65536 项 16bit LUT（8bit SDR 一像素不动）；该旧开关 `Config::hdrTonemap()` 当前恒为 `false`。

**仍存的短板**：`HdrPreview` 与 `ToneMap` 均属于**全局算子**（零空间自适应），且 `HdrPreview::CurveKind` 的四条曲线目前尚未在 UI 暴露切换（`HdrExrDecode` / `UltraHdrLoader` 默认走 `AgX`）。面对极高对比场景（窗外过曝 + 室内偏暗），全局曲线仍只能在保亮部与保暗部之间二选一——这正是局部自适应算子要解决的问题。

**P1-2：原生分块 TIFF 的瓦片路径仍与 ICC 互斥。**

- **流式磁盘瓦片路径已打通 ICC（`TileBuilder` / `RegionProvider` / `TileRowPump` / `TileStoreSource`）**：覆盖 PNG（`#93-b` iCCP 逐行转换）、baseline JPEG 与条带 TIFF（`stripTileEligible(pi, useIcc)`）。开启「使用 ICC」时，建层或按需读带阶段会把非 sRGB ICC 逐行/逐带转换成 sRGB 后落盘或出块；关闭「使用 ICC」时则按资格判定回落整图，避免未开 ICC 的视图误命中已转 sRGB 的 `tiles/v3` 缓存。
- **原生分块 TIFF（`PyramidEngine`）仍互斥**：`PyramidMath::isEligibleInfo()` 仍以 `info.hasIcc` 拒绝接管（`docs/acceptance/S3a-20261130/` 中的 `icc-576mp-reject.png` / `icc-72mp-fallback.png` 仍对应这一分支），带 ICC 的分块 TIFF 会弹提示并回落原有安全整图/超限路径。

**代价**：带 ICC 的超大**原生分块 TIFF** 一旦要求色彩正确，仍无法享受瓦片按需加载，只能付全图解码代价或被超限门限拒绝。

方向：参照流式瓦片路径的口径，把 ICC→sRGB 转换补进 `PyramidEngine` 的瓦片解码/内存缓存层，并在 `imageIcc` 开关切换时同步失效内存瓦片缓存。

---

## 三、tone mapping 算子选型

按「效果增益 / 实现代价 / 可瓦片化」排序，全部为公开论文，可独立实现。

**可瓦片化的定义**：算子在每个 tile 内可独立求值。需要邻域数据的，tile 必须带 halo（重叠边），halo 半径决定代价。

### 1. Drago 2003 —— 建议第一个做

> Drago et al., *Adaptive Logarithmic Mapping For Displaying High Contrast Scenes*, Computer Graphics Forum (Eurographics) 2003.

逐像素对数映射 + 自适应亮度参数。**零 halo，可直接嵌进现有瓦片路径**，`sampleLuma16()` 的全局统计可直接复用为输入。

效果相比 ACES：暗部细节保留明显更好，且高光滚降更自然。改动面最小，见效最快。

### 2. Reinhard 2002 全局版

> Reinhard et al., *Photographic Tone Reproduction for Digital Images*, SIGGRAPH 2002.

需要 log-average luminance（全局一次统计），之后每像素独立求值。**零 halo**。

比 Drago 更「摄影感」，但暗部不如 Drago 强。二者可共存为两个选项，让用户选。

### 3. Reinhard 2002 局部版（dodging & burning）/ Durand 2002

> Durand & Dorsey, *Fast Bilateral Filtering for the Display of High Dynamic Range Images*, SIGGRAPH 2002.

base/detail 分离：base 层做大尺度压缩，detail 层保留局部对比。这是「效果明显上一个台阶」的分界线。

**代价**：双边滤波 / 多尺度高斯都需要邻域，tile 要带 halo（半径由空间核尺寸决定）。halo 意味着边界 tile 要重复解码，缓存占用上升——需要重新测算 `kCacheLimit`。

### 4. Mantiuk 2008

> Mantiuk et al., *Display Adaptive Tone Mapping*, SIGGRAPH 2008.

感知模型 + 对比敏感度函数，效果最好的那一档，也是计算最重的。放最后。

### 不建议：Fattal 2002

> Fattal et al., *Gradient Domain High Dynamic Range Compression*, SIGGRAPH 2002.

需要**全局求解泊松方程**，与流式瓦片架构根本冲突——分块求解会引入块间接缝竖线，不仔细做迭代收敛就是一格一格的网格。除非整图路径专用，否则别碰。

---

## 四、外部参考物的红线

| 项目 | 许可 | 能不能用 |
|---|---|---|
| libvips | LGPL-2.1 | **动态链接可用**，不改其源码则无传染。但它是批处理/服务端模型，与交互式查看器取向相反；真正可借鉴的是「拉模型 + 按块计算 + 有界 LRU + access hint」这套骨架（本项目已具备其中大部分），不是它的 300 个算子 |
| Luminance HDR (qtpfsgui) | **GPL v2** | **代码零接触。** 连「参考着重写」都应规避到只看论文的程度。它的价值仅在两点：算子名单（= 论文地图）、color managed workflow 的流程思路 |

关于「抄架构」的边界：**架构思想不受著作权保护，具体表达受保护。** 读论文后独立实现合法；照着别人源码逐行改写，即使换语言换命名，也是衍生作品。

---

## 五、建议动手顺序

1. **暴露 `HdrPreview` 曲线切换并按需补 Drago 2003** —— 0.9.2 已落地 AgX / ACES Fitted / PBR Neutral / Reinhard 四条全局曲线；先按实测决定是否在 HDR 面板暴露切换，以及是否补入零 halo 的 Drago 2003
2. **测一遍真实高对比样张** —— 找窗景、逆光、夜景，对比 AgX / 其余全局曲线与 Drago 的暗部表现，用数据决定是否需要上局部算子
3. **补齐原生分块 TIFF（`PyramidEngine`）的 ICC 路径** —— 流式磁盘瓦片（PNG / JPEG / 条带 TIFF）已支持开 ICC 转换，剩 `PyramidEngine` 补齐瓦片级 ICC 转换与开关失效口径
4. **局部算子（Reinhard 局部 / Durand）** —— 需引入 halo，要连带重算 `kCacheLimit`，作为一次独立的架构演进
5. **`PyramidTileCache` 换 O(1) LRU** —— 顺手做，任何时候都行

前三条做完，"大图能看"与"HDR 看得准"的剩余缝隙就会彻底闭合。
