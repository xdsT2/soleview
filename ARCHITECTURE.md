# SoleView 架构

> 当前版本 **1.0.0**（2027-01-01，tag `v1.0.0`）。全项目自 `0.6.2` 起已由 QuikView 统一更名为 SoleView。`0.5.1` 并入 `0.5.2`，`0.6.2` 并入 `0.7.0`，`0.9.0.1` beta 并入 `0.9.1`。本文按 `src/` 实际代码写，改动后请同步。
> 视觉与交互规范另见 [docs/design/SOLEVIEW-DESIGN.md](docs/design/SOLEVIEW-DESIGN.md)；图像与瓦片管线现状核查见 [docs/IMAGE-PIPELINE.md](docs/IMAGE-PIPELINE.md)。

## 打开图片和首次绘制

| 现象 | 从这里读起 | 回归 |
|---|---|---|
| 首次显示前的字体匹配 | [UiFont.h](src/UiFont.h) 用界面语言选择主字体，缺字体时保留候选列表 | `uifont.pure` |
| 从资源管理器启动、连续改选文件 | [BootPreloader.cpp](src/BootPreloader.cpp) 管预读和取消，[ImageSourceStamp.h](src/ImageSourceStamp.h) 用毫秒时间与文件长度验证复用 | `open-pipeline.pure` |
| 小图迟迟不出、旋转预览尺寸、原图缓存 | [ImageCache.Preview.cpp](src/ImageCache.Preview.cpp) 处理预览，[ImageCache.Frames.cpp](src/ImageCache.Frames.cpp) 保存像素与文件信息，[ImageCache.cpp](src/ImageCache.cpp) 调度解码和交付 | `open-pipeline.pure` |
| 长按方向键跳图、反向和停手升清 | [RepeatNavigation.h](src/RepeatNavigation.h) 只保留最新待加载目标，MainWindow 的 loadPageStep 处理方向与松手，ImageProbe::jpegThumbnail 仅在连按时提供临时预览 | `imagecache.pure`、[实窗翻图与无边框倍率](tests/tools/verify_repeat_navigation.py) |
| 无边框透明、缩放和拖窗 | [PictureWindow.cpp](src/PictureWindow.cpp) 同步窗口与位图，[ImageCanvas.cpp](src/ImageCanvas.cpp) 处理滚轮及触边时的拖动，MainWindow 用 sourceZoom 将快帧倍率换算为原图倍率 | [实窗检查](tests/tools/verify_picture_borderless.py)、[翻图升清](tests/tools/verify_repeat_navigation.py) |
| 大型分块 TIFF 整图解码 | [TiffFullFrame.cpp](src/TiffFullFrame.cpp) 检查布局与 ICC，借用空闲解码线程。准入条件和验证方式见[图像管线](docs/IMAGE-PIPELINE.md) | `tiled-parallel.pure` |
| 大文件夹的概览排序、分组、选中项 | [OverviewPanel.cpp](src/OverviewPanel.cpp) 按需取元数据和分批重排，[ImageProbe.cpp](src/ImageProbe.cpp) 读文件头 | `overview-probe.widgets` |
| 普通图片与压缩包排序后选错图 | [MainWindow.cpp](src/MainWindow.cpp) 的 `refreshSortedDirectory` 保留当前图片，`syncFileViews` 更新胶片栏和总览。两处的角标文字由 [ThumbnailBadges.h](src/ThumbnailBadges.h) 提供 | `imagecache.pure`、`overview-probe.widgets` |
| 实况照片和全景识别 | [JpegXmp.h](src/JpegXmp.h) 读取 APP1 数据。[LivePhotoMetadata.cpp](src/LivePhotoMetadata.cpp) 依次尝试旧偏移、目录和厂商标记。[PanoMetadata.cpp](src/PanoMetadata.cpp) 解析 GPano | `livephoto-meta.pure`、`livephoto-inline.smoke` |
| 文件头字段与方向写回 | [ImageBytes.h](src/ImageBytes.h) 负责有边界检查的大小端读取。[RotateLossless.cpp](src/RotateLossless.cpp) 按主图的属性关联定位已有的 HEIF 旋转标记 | `rotate-lossless.pure`、`overview-probe.widgets` |

启用 `SOLEVIEW_PERF_LOG` 时，`first-paint` 记录带图的首次绘制开始。比较两版时让进程逐个运行，固定界面语言、文件、缩放和视图模式，交替新旧顺序。先预热再看中位数，另看 `show-preview` 与 `show-full` 区分预览和全图。屏幕实际显示时间及系统重启后的冷盘延迟需要单独测量。

## 设置和底栏

从 [SettingsDialog.Navigation.cpp](src/SettingsDialog.Navigation.cpp) 的 `registerPages` 查页名和构建函数。通用页随窗口创建，其他页面首次进入时构建。搜索会补建未加载的页面。测试可用 `--smoke settingspage:dock` 一类稳定页名，数字页码仅为兼容保留。

| 需求 | 从这里读起 | 回归 |
|---|---|---|
| 通用、浏览、主题、画面信息 | [GeneralPage](src/SettingsDialog.GeneralPage.cpp)、[ViewPage](src/SettingsDialog.ViewPage.cpp)、[ThemePage](src/SettingsDialog.ThemePage.cpp)、[PicturePage](src/SettingsDialog.PicturePage.cpp) | `settings-navigation.widgets` |
| 渲染、缓存、键盘、鼠标 | [ImagePages](src/SettingsDialog.ImagePages.cpp)、[KeyboardPage](src/SettingsDialog.KeyboardPage.cpp)、[MousePage](src/SettingsDialog.MousePage.cpp)。快捷键捕获见 [SettingsKeyCapture.h](src/SettingsKeyCapture.h) | `settings-navigation.widgets` |
| Windows 集成、扩展、关于 | [WindowsPage](src/SettingsDialog.WindowsPage.cpp)、[ExtensionsPage](src/SettingsDialog.ExtensionsPage.cpp)、[AboutPage](src/SettingsDialog.AboutPage.cpp) | `settings-navigation.widgets` |
| 全景与实况组件的来源、安装、卸载 | [ExtensionPackage](src/ExtensionPackage.cpp) 选源，[ExtensionInstaller](src/ExtensionInstaller.cpp) 校验和安装。[ExtensionsPage](src/SettingsDialog.ExtensionsPage.cpp) 为每个组件绑定独立按钮和进度 | `extension-sources.smoke`、`settings-navigation.widgets` |
| 恢复本页默认、全部重置、导入导出 | [Reset](src/SettingsDialog.Reset.cpp)、[Transfer](src/SettingsDialog.Transfer.cpp)。普通绑定自动归集键，专用控件在所属页调用 `registerPageKey`。本页重置只更新本页的取消回滚值，保留其他页的热键草稿 | `settings-reset.pages` |
| 设置页布局、底栏样式和按钮文案 | [DockPage](src/SettingsDialog.DockPage.cpp)、[DockStyleCard.h](src/DockStyleCard.h) 的 `heightForWidth` 按实际文案计算卡片高度，[DockLabels.h](src/DockLabels.h) 提供按钮文案。编辑状态、键盘操作和撤销栈归 [DockEditor](src/DockEditor.cpp) | `dock-editor.settings` |
| 可以放在哪里、固定项、重复与移除 | [DockEdit](src/DockEdit.cpp) 计算结果，[DockLayout](src/DockLayout.cpp) 处理已存顺序及兼容 | `dock-edit.pure`、`docklayout.pure` |
| 拖动反馈、边缘滚动、候选按钮 | [DockDragController](src/DockDragController.cpp)、[DockPreviewBar](src/DockPreviewBar.cpp)、[DockPalette](src/DockPalette.cpp) 的 `arrangeButtons` 按可用宽度和最长标签排布候选。底栏和右键菜单共用 [SettingsDrag.h](src/SettingsDrag.h) 的起拖与取消逻辑 | `dock-editor.widgets`、`ctxmenu-drag.widgets` |
| 查看器底栏排布、绘制、点击 | [布局](src/ControlBar.Layout.cpp)、[度量](src/ControlBarMetrics.h)、[绘制](src/ControlBar.Paint.cpp)、[交互](src/ControlBar.cpp)。绘制和命中使用同一份几何结果 | `docklayout.pure`、`dock-savepending.pure` |
| 变窄后收入「更多」的项目和弹窗焦点 | [MainWindow.DockMenu.cpp](src/MainWindow.DockMenu.cpp) 按当前溢出列表生成 | `dock-more.popup` |

仅改变按钮样式时，从绘制或样式卡开始。新增命令时，联查布局、编辑器文案、实际动作和「更多」菜单，并补齐翻译。运行 `ctest --test-dir build -R "^(dock|settings-)" --output-on-failure` 检查设置和底栏。

## 右键菜单和汉堡菜单

按需求从下表的一行开始。普通拖动调参不必通读主窗口、解码或整个设置窗。跨分组、增删命令和配置兼容需联查对应接口。下列路径均在 `src/`。

| 改动 | 实现入口 | 首选回归 |
|---|---|---|
| 起拖距离、拖影、Esc、失去捕获 | [MenuDragController.h](src/MenuDragController.h) | `ctxmenu-drag.widgets` |
| 同组排序、跨组、一级菜单、禁止落点 | [MenuOutlineDrop.h](src/MenuOutlineDrop.h) 的 `outlineDrop`，目录约束见 [MenuCatalog.h](src/MenuCatalog.h) | `ctxmenu-quick.pure` |
| 插入线、分组高亮、边缘滚动 | [MenuOutlineWidgets.h](src/MenuOutlineWidgets.h) 的 `OutlineScroll` | `ctxmenu-drag.widgets` |
| 快捷格命中、插入或替换 | [MenuQuickStrip.h](src/MenuQuickStrip.h) 的 `release` 根据松手位置恢复悬停，移除按钮与绘制共用同一格的命中结果 | `ctxmenu-drag.widgets`、`ctxmenu-drag.settings` |
| 设置窗口缩放、拖角及双击上下边缘 | [SettingsWindowGeometry.h](src/SettingsWindowGeometry.h) 计算命中区和纵向伸展目标，[SettingsDialog.Window.cpp](src/SettingsDialog.Window.cpp) 对接 Windows 原生边框、工作区及还原 | `chromelayout.pure` |
| 窄窗口、滚动条和长菜单文字 | [SettingsDialog.MenuPage.cpp](src/SettingsDialog.MenuPage.cpp) 给按钮保留固有宽度，名称用完剩余空间后换行 | `settings-navigation.widgets` |
| 查找、滚动恢复、开关状态 | [MenuOutlineState.h](src/MenuOutlineState.h) | `ctxmenu-drag.settings` |
| 一级菜单和分组折叠 | [MenuOutlineState.h](src/MenuOutlineState.h) 的 `OutlineMainButton`、`OutlineChevron` 和 `refresh`。查找时临时展开匹配路径 | `ctxmenu-drag.settings` |
| 全部收起后查找框与快捷栏的位置 | [SettingsDialog.MenuPage.cpp](src/SettingsDialog.MenuPage.cpp) 中 `leftLay` 将剩余高度交给列表视口，`bodyLay` 把空白留在行下方 | `ctxmenu-drag.settings` 的 `foldall` 场景 |
| 四个折叠标题的高度和间距 | [MenuOutlineWidgets.h](src/MenuOutlineWidgets.h) 中 `kOutlineHeaderHeight`、`kOutlineCardGap` 和 `drawOutlineCard`。首个间距还要考虑一级标题是否可见 | `ctxmenu-drag.settings` 中的 `headers` 坐标检查 |
| 窗口缩放时左侧导航的位置与行高 | [SettingsNavigation.h](src/SettingsNavigation.h) 的 `RailWidth` 和 `RowHeight`。[SettingsDialog.cpp](src/SettingsDialog.cpp) 让正文跟随滚动视口布局，[SettingsDialog.Window.cpp](src/SettingsDialog.Window.cpp) 在调整大小结束后切换紧凑模式 | `ctxmenu-drag.settings` 的 `navigation` 场景 |
| 新配置与恢复默认菜单 | [MenuCatalog.h](src/MenuCatalog.h) 中的 `kDefaultItems` 定义一级和二级的顺序、父级、分段，`kBodyDefaults` 定义开关差异。普通图片保留原五格，正文 13 行含退出。[Config.cpp](src/Config.cpp) 的 `seedDefaultMenu` 仅在空配置、恢复默认菜单或全部重置时写入 `config/appmenu/grouped_submenus`。缺少此键的配置保留既有文件子菜单和顺序 | `ctxmenu-quick.pure`、`ctxmenu-drag.settings` |
| 右键图片转换与批量转换 | [MainWindow.ContextMenu.cpp](src/MainWindow.ContextMenu.cpp) 只传当前已显示的磁盘文件，Ctrl+T 和汉堡菜单仍传目录队列。两者经 [MainWindow.cpp](src/MainWindow.cpp) 的 `openImageConverter` 打开 [BatchConvertDialog](src/BatchConvertDialog.cpp) | `chrome_popup.ctxmenu_default_grouping`、`batch-convert.widgets` |
| 页面装配与写盘 | [SettingsDialog.MenuPage.cpp](src/SettingsDialog.MenuPage.cpp) 的 `commitQuick`、`commitLayout`，存取见 `Config.cpp` | `ctxmenu-drag.settings` |
| 实际菜单与设置预览的顺序和可见性 | [MenuPresentation.h](src/MenuPresentation.h) 的 `visibleQuickIds` 和 `bodyEntries` 同时供 [设置预览](src/SettingsDialog.MenuPreview.cpp) 和 [查看器](src/MainWindow.ContextMenu.cpp) 使用。[MainWindow.cpp](src/MainWindow.cpp) 的 `appMenuContext` 提供实况、GIF、全景和无边框状态。预览按实际显示的快捷按钮和正文行计数 | `ctxmenu-drag.settings`、`chrome_popup.ctxmenu_*` |
| 菜单的勾选和单选标记 | [MenuMark.h](src/MenuMark.h) 绘制勾和单选点。[MenuRowColumns.h](src/MenuRowColumns.h) 统一菜单测宽、提示、绘制和 [预览](src/AppMenuPreview.cpp) 的文字、按键和标记列 | `ctxmenu-width.pure`、`ctxmenu-hints.settings` |
| 汉堡菜单和顶栏子菜单 | [MainWindow.Hamburger.cpp](src/MainWindow.Hamburger.cpp)、[MainWindow.TopMenus.cpp](src/MainWindow.TopMenus.cpp) 共用 [StyledMenu.cpp](src/StyledMenu.cpp)。`trackPointer` 按 Qt 实际命中行更新高亮，键盘导航沿用原生选中项。常规行内空移跳过重复绘制，保留父子层间的移动判断 | `hamburger-submenu.pure`、`ctxmenu-width.pure` |
| 浏览记录和进度条回跳 | [MainWindow.History.cpp](src/MainWindow.History.cpp) 和 [BrowseHistory.h](src/BrowseHistory.h)。最近打开的文件沿用原有配置，翻页记录只在内存中保留。滑条松手时记下出发路径，同一目录或压缩包保留六处，回跳按当前排序找页码 | `zoom-assert.smoke` |
| 按宽度阅读 | [ImageCanvas.cpp](src/ImageCanvas.cpp) 计算宽度并保留阅读位置，[MainWindow.cpp](src/MainWindow.cpp) 的 `showImage` 在预览、高清替换和翻页时应用浏览模式 | `zoom-assert.smoke`、`zoommotion.pure` |
| 实况与全景入口 | [MainWindow.Live.cpp](src/MainWindow.Live.cpp) 负责播放和避让底栏、胶片栏。[LivePlayback.cpp](src/LivePlayback.cpp) 与 [LiveStream.cpp](src/live/LiveStream.cpp) 通过标准流控制播放和定位，共享内存只存一帧。结束、切图或 Esc 清除画布覆盖层 | `livephoto-inline.smoke`、`chromelayout.pure` |
| 右键和汉堡菜单的悬停说明 | [MenuHints.h](src/MenuHints.h) 按命令 ID 查文案，菜单和快捷格分别在 `StyledMenu.cpp`、`CtxMenu.cpp` 处理 ToolTip。提示在窄屏下优先沿标点换行。新增文案同步 `translations/` | `ctxmenu-hints.settings`、`ctxmenu-width.pure`、`ctxmenu-width.hidpi` |
| 快捷键提示随改绑或停用更新 | `MainWindow::applyShortcutConfig` 安装按键，[MainWindow.MenuShortcuts.cpp](src/MainWindow.MenuShortcuts.cpp) 读取绑定。菜单和设置预览只读取显示值 | `ctxmenu-hints.settings` |

悬停和释放共用一次落点判断规则。拖动期间不落盘，成功释放后只提交一次。快捷项回正文时，移出快捷格与新位置一起保存。设置页重建后用命令 ID 找回原行。

在固定的 `build/` 完成编译后，运行 `ctest --test-dir build -R "^ctxmenu-" --output-on-failure`。控件测试使用 Qt 事件，设置页测试用隔离配置重启进程。完整回归入口仍是 `ctest --test-dir build --output-on-failure`。

在明确设置 `QT_QPA_PLATFORM=offscreen` 的测试环境里，`--smoke menuhints` 向 `SOLEVIEW_PROBE_OUT` 指定的文件写入各层菜单项和提示。`--smoke menuhintshots` 另存控件截图及行坐标，不触发被检查的命令。示例和隔离配置见 [menu_hints.cmake](tests/menu_hints.cmake)。

## 模块划分

2026-12-21 的统计快照中，`src/` 共 94 个 `.cpp` + 108 个 `.h`，合计 202 个文件、92,661 行（`.cpp` 77,881 + `.h` 14,780），其中 `src/pano/` 与 `src/live/` 分别属于独立可执行目标（见「子项目」）。按职责分五层（表内行数为 2026-12-21 实测快照，以文件实际内容为准）。

**入口与外壳**

| 模块 | 行数 | 职责 |
|---|---|---|
| `main.cpp` | 572 | 入口、单实例双管道并行探测（共用 300ms 截止）、命令行解析（`--smoke` / `--screenshot` / `--screenshot-ui` / `--compare`）、翻译装载与后台启动预解码衔接 |
| `MainWindow` | 12024+4819+488 + 1011 | 主窗口生命周期、看图调度和交互。右键菜单、汉堡菜单、顶栏和底栏菜单各有独立的 `MainWindow.*.cpp`。`MainWindow.Smoke.cpp` 和 `MainWindow.Probe.cpp` 用于验收 |
| `Chrome` | 3690 + 631 (+85) | 沉浸式顶栏、动画播放条和信息浮层。顶栏与 [ControlBar](src/ControlBar.cpp) 共用 [Chrome.h](src/Chrome.h) 的焦点和键盘激活规则。`ChromePaint` 共享绘制工具，`ChromeLayoutMath.h` 定义显隐几何 |
| `PillToggle` | 234 + 63 | Apple HIG 38×22 蓝开关（滑块 18、内边距 2、无轨道描边） |
| `PanoChip` | 102 + 28 | 主窗「360° 查看」胶囊：高 30 / 半径 15 / 12px DemiBold、`Qt::NoFocus`、悬停提亮；只在**完整球形全景图**上出现，居中贴底岛上沿 10px |

**画布与图像**

| 模块 | 行数 | 职责 |
|---|---|---|
| `ImageCanvas` | 3049 + 461 | 画布：缩放 / 平移 / 适配 / 裁剪框 / 鸟瞰导航器 / 自绘与 RHI 桥接；手动缩放 0.01~64，长图纵向溢出时横向轴锁 |
| `ZoomMotion` / `MinimapMath.h` | 113+27 / 108 | 对数空间平滑缩放动画状态机与鸟瞰导航器几何计算（含纯逻辑单元测试） |
| `ImageCache` | 2256 + 274 | 多车道解码与二级缓存：前台导航单飞、快帧、拖动通道、预读与缩略图缓存；代次隔离 + `PerfBudget` 跨源预算淘汰 |
| `BootPreloader` | 352 + 42 | 启动预解码（#40）：命令行带图时在建窗前起后台解码，路径 / 图源 mtime+size / 成帧选项全一致才由 `ImageCache` 消费一次；超 `DecodeLimits` 门限、RAW / PSD / SVG / 视口相关矢量直接跳过；token + `reset()` / `forget()` 保证不常驻大图 |
| `PyramidEngine` / `RegionProvider` / `RhiCanvas` | 750+135 / 414+87 / 602+156 (+61) | 超大图瓦片金字塔（`tiles/v3` 256 行带 `.svp` 磁盘缓存、条带 TIFF 按需读盘、并发句柄池）、区域瓦片提供器与 Qt RHI / D3D11 硬件多瓦片渲染（`RhiTileMath.h`） |
| `PerfBudget` | 69 + 50 | 设置页四档「性能预算」（低 / 中 / 高 / 无限制）：控制缓存上限与整图直出 / 流式加载回落阈值 |
| `ImageEffects` | 90 + 12 | 像素处理：反色、裁剪、旋转等 |
| `MainWindow.Hdr` / `HdrScreen` / `HdrOutput` | [显示管线](docs/IMAGE-PIPELINE.md) | 按显示器状态选择原生 scRGB 输出或 SDR 预览，处理曝光刷新、遮挡恢复与控件避让 |
| `ToneMap` / `HdrPreview` | 155+20 / 235+67 | `ToneMap` 基础曲线与 `HdrPreview` 统一 HDR 显示管线：中灰锚定自动曝光、AgX / ACES Fitted / Khronos PBR Neutral / Reinhard 四曲线、曝光 EV 会话态与 8bit 抖动 |
| `CompareWindow` | 244 + 44 | 双图并排对比窗口（`Ctrl+Shift+D` / `--compare`）：左右对照画布、同步缩放与归一化中心同步平移 |
| `GammaDialog` | 125 + 23 | Gamma 调节对话框 |
| `OverviewPanel` | 1194 + 170 | 底栏「图片总览」：全窗网格、五档缩放、按日期/大小分组、单击选中 / 双击或 Enter 打开 / `Esc` 返回 |
| `RotateLossless` | 1170 + 52 | 无损方向元数据写回（不重编码像素）：格式 probe 放行 / 拦截口径、D4 方向合成表、原子临时文件 → fsync → 替换；JPEG / WebP / 单页 TIFF / 已有 irot 的 HEIC 原位改方向，其余格式跳过并保留预览 |

**解码与数据**

| 模块 | 行数 | 职责 |
|---|---|---|
| `DirectoryLoader` | 635 + 123 | 目录扫描、文件序列与排序；`QFileSystemWatcher` 800ms 防抖重扫，同名重写作废缓存 |
| `RawJpgGroup` | 138 + 44 | RAW+JPG（含 PSD+JPG）分组：目录列表构建层的纯函数，只做字符串与路径判断，可在后台线程调用 |
| `RawImageLoader` | 739 + 58 | RAW 解码（libraw，可选） |
| `HeifLoader` / `UltraHdrLoader` | 540+33 / 202+24 | HEIC / AVIF 解码（libheif，可选）与 Ultra HDR JPEG 增益图解码（静态 `libultrahdr`，还原高光走统一 HDR 链路） |
| [FrameNavigator](src/FrameNavigator.cpp) | — | 多帧 GIF 点击后按各帧延迟播放一轮，结束时回到首帧。[MainWindow.Live.cpp](src/MainWindow.Live.cpp) 负责与实况共用的按钮和控制栏布局。其他动图仍自动播放，多页 TIFF 手动翻页。回归测试为 `gif-inline.smoke` |
| `ExifParser` / `SaveMetadata` | 502+37 / 410+47 | 自研 EXIF / GPS 解析（无 GPL 依赖）与另存为元数据搬运/方向归 1 回写 |
| `ImageFacts` | 185 + 22 | 只读文件头取像素尺寸与 EXIF 拍摄日期，供图片总览按日期 / 大小分组；读不到即「未知」，不拿文件修改时间冒充 |
| `SvgLoader` | 348 + 88 | SVG / SVGZ 打开：头部嗅探 + `QSvgRenderer` 栅格化，8MB 读入上限、单边 4096px / 800 万像素栅格上限，100% 按原生尺寸且连续缩放落点重栅格化 |
| `ZipArchive` / `RarArchive` | 522+66 / 454+48 | ZIP / CBZ / Office / EPUB / APK 及 RAR4 / RAR5 只读解析：内存映射或流式解压，不落盘、不解密、不支持分卷 |
| `ArchiveStore` | 440 + 69 | 压缩包「虚拟目录」唯一入口：包注册表、虚拟路径拼装/拆分、条目解码；**包内条目路径 = 包路径 + `/` + 条目名** |
| `PsdLoader` | 536 + 55 | PSD/PSB 解析：`psd_sdk`（BSD-2，vendor）适配层，只覆盖 8bit RGB / PSD v1；整图用文件内原始合成预览，逐层重合成不在范围内 |
| `LoadError.h` | 40 | 解码失败类别枚举（`Corrupt` / `Unsupported` / `NoCompatPreview` / `TooLarge` / `ShortMemory` / `CompressedRaw`），判定只在 loader 层，UI 只按类别取文案 |
| `PanoMetadata` | 349 + 51 | **全景识别**：只扫 JPEG 段头（SOI→SOS 按段长 seek，不整文件读），取 APP1 里 xap/1.0 包，`QXmlStreamReader` 读 GPano 字段，失败退回已知字段名字节扫描；输出 `Complete` / `Suppressed` / `AspectOnly` / `Unsupported` / `NotFound` 与初始视角（heading / pitch / roll / fov）。纯逻辑，可在后台线程调，主窗用代次令牌丢弃过期结果 |

**界面**

| 模块 | 行数 | 职责 |
|---|---|---|
| `SettingsDialog` | 9545+3658 + 756+1649 | 13 页设置，按页构建。导航、样式、重置、导入导出和验收探针分别维护。底栏布局和样式关闭即保留。详见[设置和底栏](#设置和底栏) |
| `MetadataPanel` | 1845 + 203 | 图片信息 HUD：标题栏 + 键值栅格 + 直方图 + 「性能」分栏（`Tab` 呼出）；打印尺寸按 EXIF DPI 计算，无 DPI 时按 96 估算并标 `@96` |
| `PhotoFolderPanel` | 252 + 37 | 照片文件夹 1–20 管理面板（`Alt+P`）：增删改排序、一键复制/移动（`Insert` / `Ctrl+Insert`） |
| [DialogShell.h](src/DialogShell.h) | — | `buildTitledLayout` 为 Gamma、重命名和照片文件夹提供普通标题栏。各窗口保留自己的附加控件和关闭处理 |
| `BatchRename` / `RenameDialog` | 233+44 / 297+46 | `F6` 单文件与目录批量重命名：模板变量（`{name}` / `{index}` / `{date}` / `{time}` / `{ext}`）、实时预览与冲突拦截 |
| [PrintPreviewDialog](src/PrintPreviewDialog.cpp) / [PrintWorkflow](src/PrintWorkflow.cpp) | 打印 | Ctrl+Shift+P 预览与 Ctrl+P 共用系统确认和输出。PrintSettings 选择设备并在输出成功后记住名称，PrintLayout 计算边距，PrintRender 只在输出时转灰度 |
| `HudShell` | 391 + 93 | 画布浮层共用外壳：磨砂底板 `HudBackdrop`、缓存投影 `HudEffect`、28×28 标题栏按钮 `HudToolButton` 与 110/85ms 开合动效；底栏 / 信息面板 / 图层面板共用同一套柔和投影 |
| `LayerPanel` | 609 + 71 | PSD 图层面板：右侧浮层，整图 / 图层预览 / 分组折叠 / 独立眼睛显隐；外壳走 `HudShell`，Esc 优先收起；高度 92 去掉常驻 2px 滚动条，长名省略 + tooltip |
| `ThumbnailBrowser` | 537 + 83 | 底部胶片栏，绘制并异步解码可见项 |
| `CtxMenu` / `StyledMenu` / `MenuCatalog.h` / `MenuIcons` | 521+96 / 496+91 / 747 / 23+20 | 应用内菜单体系：`StyledMenu` 为纯菜单自绘基类（汉堡菜单 / 顶栏下拉 / 各级子菜单），`CtxMenu` 继承之并托管顶层右键菜单；采用 Apple HIG 13px 圆角毛玻璃实底（`menuSolid()` + 1px 发丝边框与顶高光）、父子菜单的鼠标命中区域相接；目录提供三层收纳、全量可见性（`config/appmenu/*`）、自由布局与顶部 0–5 格可自定义快捷区（`config/appmenu/quick_actions`，上限可切至 6 格），五个根组全关时不再弹空面板。**图标自 2026-11-18 起不再自绘**：`MenuIcons` 只剩把历史 id 转成 `AppIcon` 语义 id 的转发层 |
| `AppMenuPreview` | 910 + 153 | 「查看器右键菜单」设置页的常驻一级预览 + 浮动二级预览：只呈现当前可见两级菜单与两级内交互，不改任何配置 |
| `AppIcon` | 293 + 33 | **功能图标唯一入口**：语义 id → Fluent 家族映射表（一份，98 条），按目标像素取 16/20/24 档，`QSvgRenderer` 渲染 + 按主题重新着色，`QPixmap` 按 id/px/style/dpr/ink 缓存；qrc 缺失时 `available()==false` 优雅回退成无图标 |
| [BatchConvertDialog](src/BatchConvertDialog.cpp) / [BatchConvertJob](src/BatchConvertJob.cpp) | 图片转换 | Ctrl+T 从当前图片所在目录进入，资源管理器由 shell-ext 通过 main.cpp 的 --batch 传入选中文件。对话框管理队列，后台任务处理尺寸、格式和同名文件，验收见 batch-convert.widgets |

**基础设施**

| 模块 | 行数 | 职责 |
|---|---|---|
| `Config` | 1267 + 269 | QSettings INI、便携判定、快捷键、窗口几何与设置导入导出。普通图片和压缩包在非临时打开时调用 [recordOpenedFile](src/Config.cpp)，按各自开关更新自动收藏和最近文件 |
| `CommandCatalog.h` | 412 | 命令注册表唯一来源：稳定 `CMD_*` ID、旧槽位与别名映射、出厂键位与可配置标记，供快捷键 / 设置页 / 冒烟探针 / CLI 共用 |
| [LanguageRuntime.h](src/LanguageRuntime.h) | 295 | `LangRuntime::languages` 提供设置页语言顺序、显示名和可加载语言代码。记录型 `QTranslator` 和管理器负责启动装载、运行期切换、整窗重译与测试目录覆盖 |
| [UpdateChecker](src/UpdateChecker.cpp) / [UpdateSource](src/UpdateSource.h) | — | 启动检查默认开，优先从发布页的跳转或 JSON 获取正式版，必要时使用 API。成功后间隔 24 小时，失败后间隔 1 小时，手动检查共用在途结果。回归测试为 `update-check.local` |
| `Wallpaper` | 23 + 4 | 设为壁纸 |
| `UiStyle.h` | 1069 | **UI 令牌唯一来源**：颜色 / 间距 / 字号，83 条 `inline constexpr`（其中颜色 45 条）；v0.9.3 新增 `UiStyle::apple::`（含 `apple::main::`）Apple HIG 令牌层与 `polishMenu()` / `polishSubmenu()` 13px 圆角实底策略（不再调用 DWM Acrylic） |
| `Theme.h` | 134 | 深 / 浅主题切换 |
| `FlipProbe.h` / `PerfProbe.h` / `ThemeProbe.h` | 68 / 145 / 70 | 验收计时探针（翻图 / 打开分段 / 主题切换），环境变量开启，未开启时首判即返回，零开销 |
| [PanoExtension](src/PanoExtension.cpp) / [LivePhotoExtension](src/LivePhotoExtension.cpp) | 574+72 / 562+69 | 两个 Manager 保留各自的文件名、进程参数和翻译上下文。共用的 [Installer](src/ExtensionInstaller.cpp) 处理安装和卸载。选源依次检查环境变量、`config/ext/` 和安装目录的 `components/` |
| `NetworkIo` | 14 + 11 | 网络与 UNC 路径存在性/探测封装，与目录监听一起移出 GUI 线程防网络盘卡顿 |

## 子项目

| 目录 | 说明 |
|---|---|
| `shell-ext/` | 资源管理器缩略图（`IThumbnailProvider`）和右键菜单（`IContextMenu`）共用 [COM 工厂模板](shell-ext/src/module.cpp)，各自创建对应类型的对象，共用 DLL 锁计数。纯 Win32，无 Qt 依赖，主交付物是 64 位 MinGW 静态构建的 `solethumb.dll` |
| `src/pano/` | **360° 全景查看器**：独立可执行目标 `soleview-pano.exe`（在根目录 `CMakeLists.txt` 定义；`PanoGlobe` 每像素反投视线求经纬 + 双线性采样、`PanoWindow` 交互 + 底部 HUD），支持标准等距柱状图及 `.hdr`/`.exr` 全景与 16K（2GB）大图。链接 `Qt6::Widgets`、`Qt6::Network` 与可选 `OpenEXR`（复用主程序 `HdrPreview` / `HdrExrDecode`），**不引第三方全景库、不用 OpenGL**：软件光栅，交互期半分辨率、停手 120ms 补全分辨率 |
| `src/live/` | **实况照片查看器**：独立可执行目标 `soleview-live.exe`（`LiveVideoDecoder`、`LiveWindow`），支持苹果 Live Photo 与安卓 Motion Photo 的播放控制、逐帧浏览与按帧选存；链接 `Qt6::Widgets`、`Psd`（复用 `ZipArchive` / miniz）及 Windows Media Foundation 系统导入库（零新增 DLL，解码失败时回落 `PATH` 里的 `ffmpeg.exe`） |
| `shared/` | 跨目标共享头（`sole_config_keys.h`），统一主程序与辅助工具配置键口径 |
| `tests/` | 纯逻辑单元测试与契约/集成测试套件（共 62 个 `.cpp` 测试/工具源码与 6 个 `.cmake` 脚本［新增 `tests/zoom_assert.cmake`］，对应 61 个测试/基准可执行目标，Windows 下共注册 89 条 CTest 用例：60 条纯逻辑/离屏单测 + 4 条脚本端到端回归［含 `zoom-assert.smoke`］+ 25 条 `chrome_popup.*` 显隐回归） |
| `shell/` | 早期壳扩展实现（缩略图 + 预览窗格），保留备查，不再是主交付物 |
| `packaging/` | [NSIS 安装脚本](packaging/soleview.nsi) 按安装模式选择组件。[SetupAssociations.nsh](packaging/SetupAssociations.nsh) 提供注册候选与卸载共用的格式清单 |
| `translations/` | 8 个 `.ts` 翻译文件（繁中、英、日、韩、法、德、西、俄；简体中文内建，共 9 种界面语言） |
| `resources/` | 图标与界面皮肤，来源记录见 `PROVENANCE.json` |
| `tools/` | 皮肤生成器（`03_gen_skin.py`）与打包脚本 |
| `docs/` | 截图、素材来源、设计规范与 `docs/design/prototype/` Apple HIG 设计原型 |

## 关键选型与取舍

| 决策点 | Honeyview 的做法（逆向） | SoleView 的做法 | 理由 |
|---|---|---|---|
| 解码层 | 自研 Ark + 内嵌 libbpg/libraw | Qt 图像插件 + libraw/libheif | 用成熟开源，不重复造轮子 |
| 遥测 | config 驱动，默认上报 ana.bandi.so | **默认关，opt-in** | 逆向揭示的坑，反着做 |
| 便携 | config.ini 里 is_portable 标志 | 配置与程序同目录即自动判定 | 少一个隐藏开关 |
| 推广 | 打包 coupang.exe 联盟推广器 | **无** | 产品底线 |
| 多语言 | 自研 ini 机制 | Qt Linguist `.ts` | 标准化，工具链现成 |
| 配置格式 | 自研 config.ini（`[config]` 节） | QSettings INI | 与 Honeyview 同思路，跨平台 |
| EXIF | 内嵌第三方库 | 自研解析（`ExifParser`） | 避开 libexiv2 的 GPL |
| 壳扩展 | HVShell32/64.dll | `shell-ext/` 独立工程 | 不把 Qt 运行时拖进 explorer.exe |
| 360° 全景查看 | 内置球面视图 | **自研独立进程**（软件光栅，Qt Widgets 自绘） | 不引第三方全景库 / OpenGL：可选功能不该给主程序绑图形栈依赖，组件 exe 仅 183 KB；代价是 8K 全分辨率约 66ms/帧，交互期走半分辨率 |

## 「单一来源」硬规则

1. **版本号**由 `CMakeLists.txt` 的 `project(VERSION ...)` 定义。[AppVersion.h](src/AppVersion.h) 统一处理 `SOLEVIEW_VERSION` 缺失时的旧宏 `QUIKVIEW_VERSION` 和缺省值。`setApplicationVersion()` 与「关于」使用同一版本。文档以 tag 和 `发布产物/README.md` 的发布状态为准。
2. **UI 令牌**：只有 `src/UiStyle.h`。QSS 里写 `@Token@` 占位符，运行时由 `withColorTokens()` 替换成常量——界面代码不出现裸色值。
3. **翻译**：只有 `translations/*.ts`，运行时编译成 `.qm` 由 `QTranslator` 装载；中文（简体）是源语言，不额外装载。
4. **图标**：只有 `src/AppIcon.cpp` 的映射表。`resources/icons/fluent/` 里的 SVG 由 `tools/install-fluent-icons.py` 依该表复制、`resources/ui.qrc` 的登记段也由它生成——不要在页面里各自拼路径，也不要手工往 qrc 里加图标，更不要把一个家族的多档尺寸全塞进来。
5. **压缩包虚拟路径**：只有 `src/ArchiveStore.cpp`。包内条目的路径一律是 **包文件的绝对路径 + `/` + 包内条目名**（例：`E:/comics/book.cbz/001.jpg`）——这样 `QFileInfo(path).fileName()` 就是条目名，胶片栏 / 标题 / 缩略图的既有代码不必为虚拟路径另写取名逻辑，`lastIndexOf('/')` 之前就是包路径。**禁止**各模块自行拼 `包 + 分隔符 + 条目`，或用 `:`、`::`、「包名 + 空格」之类自造写法（详见 `ArchiveStore.h` 顶部注释）。
6. **组件状态**统一由 [ExtPackage::Installer::status()](src/ExtensionInstaller.cpp) 判断。全景与实况分别检查 `soleview-pano.exe` 和 `soleview-live.exe`，从对应的 `pano-version.txt` 或 `live-version.txt` 首行读版本。安装向导与主程序沿用同一个 `project(VERSION)`。设置页、主窗和右键菜单都通过 `PanoExt::Manager::instance().status()` 或 `LivePhotoExt::Manager::instance().status()` 读取，各实例独立维护请求、超时与进度。

## 依赖清单

- 构建：CMake ≥ 3.16 + Ninja；Qt 6（Widgets / Concurrent / PrintSupport / Network / Svg / LinguistTools，Windows 下另需 `Qt6::GuiPrivate` 用于 `RhiCanvas` / D3D11 渲染）
- `Qt6::Svg`（2026-11-18 起）：功能图标全部由 `QSvgRenderer` 渲染，`find_package(Qt6 ... Svg)` 是硬依赖（构建机必须补上这一模块）。运行期若安装目录缺 `Qt6Svg.dll`，`AppIcon::available()` 变 false，图标整体缺席但界面照常可用、不黑块不崩溃；打包时 `tools/package.sh` 硬校验 `Qt6Svg.dll` 在 staging 里，缺了直接失败。
- 必需解码库（pkg-config，缺失则 configure 报错）：`libtiff-4`（分块与条带 TIFF 瓦片引擎，复用包内 `libtiff-6.dll`）、`libjpeg`（超大 JPEG 流式建层及 `libultrahdr` 静态库依赖，复用包内 `libjpeg-8.dll`）
- 可选解码/容器库（pkg-config，缺失时降级而非编译失败）：`libraw`（39 种相机 RAW）、`libheif`（HEIC/AVIF）、`libpng`（大图全览与 PNG 流式建层，优先静态链接并配随仓 `zlib-ng`）、`libjxl` / `libjxl_threads`（JXL 静图与动图）、`libopenjp2`（JP2/J2K）、`libwebpdemux` / `libwebp`（动图 WebP）、`OpenEXR`（`.exr` 线性 HDR，主程序与 `soleview-pano` 共用）、`libarchive`（RAR4/RAR5 直读）
- 内嵌第三方（`third_party/`，随源码编译、不额外装 DLL）：`libultrahdr`（MIT / Apache-2.0，静态库，关闭 GLES 以支持 Ultra HDR JPEG 增益图）、`zlib-ng`（zlib 许可，`ZLIB_COMPAT=ON` 静态库，加速 PNG 与瓦片压缩读解）、`psd_sdk`（BSD-2，PSD/PSB 二进制解析，`PsdLoader` 只做适配）、`nanosvg`（zlib，壳扩展的 SVG 缩略图软渲染）、miniz（public domain，供 `ZipArchive` 解压与校验），以及参考 `qlementine` Switch 绘制结构的 `PillToggle`（MIT）
- Windows 专有系统库：主程序链 `winmm`（翻页音效，运行时合成 WAV 走 `PlaySoundW` 异步播放）、`dwmapi`、`psapi`、`ole32`、`shell32`、`uuid`、`imm32`、`windowscodecs`（WIC，`.jxr`/`.wdp`/`.hdp` 与 DDS BC6H/BC7 回退）、`gdiplus`（WMF/EMF）；`soleview-live` 另链 Media Foundation（`mfplat`、`mfreadwrite`、`mfuuid`、`ole32`）
- 打包期约定（0.9.1 起更新）：360° 全景与实况照片两个可选组件在 NSIS 安装向导中**默认勾选**；组件 zip 随构建 `staging\components\` 一并打包（供便携版与安装版在设置页离线安装），安装向导可选节直接引用对应载荷，不再在脚本内重复拷贝。
- 说明：Honeyview 用到的 libbpg 生态已停更，BPG 支持列为可选、不阻塞主线

## 冒烟入口

`--smoke <cmd[,cmd2]>` / `--screenshot` / `--screenshot-ui` 三个模式都会把配置重定向到临时 ini（环境变量 `SOLEVIEW_CONFIG_PATH`，兼容 `QUIKVIEW_CONFIG_PATH`，优先级高于便携模式），**不污染用户 `config.ini`**。新增测试入口必须沿用这条路径。

全景相关入口：`panoinfo:<path>`（同步跑一次识别并追加写 `Temp/pano-probe.txt`）、`panoopen`（走主窗真实入口链路）、`panochip[:out]`（当前图入口可见性与几何）、`extpage`（定位「设置 → 扩展」组件行并写 `Temp/ext-row.txt`）、`extstatus[:out]`、`extinstall` / `extcancel` / `extuninstall`。查看器自身另有 `--bench` / `--bench-out` / `--bench-shot` 三个验收参数。

## 许可证

本项目代码 MIT（见 LICENSE）。依赖库各自保留其许可证（libraw=LGPL/自定、libheif=LGPL、libwebp=BSD、psd_sdk=BSD-2、nanosvg=zlib、miniz=public domain）。壳扩展为独立 COM 实现，不链接 Qt。
