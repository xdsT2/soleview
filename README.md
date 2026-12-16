# SoleView

SoleView 是一款开源的 Windows 看图器，支持目录翻页、双页阅览、EXIF 查看和批量转换。使用 C++ 和 Qt 6 构建，采用 MIT 许可证。

[![CI](https://github.com/xdsT2/soleview/actions/workflows/ci.yml/badge.svg)](https://github.com/xdsT2/soleview/actions/workflows/ci.yml)
[![下载](https://img.shields.io/github/v/release/xdsT2/soleview?include_prereleases&label=%E4%B8%8B%E8%BD%BD)](https://github.com/xdsT2/soleview/releases)

**简体中文** | [English](README.en.md)

> **Windows x64 下载** · 到[最新发布页](https://github.com/xdsT2/soleview/releases/latest)选择安装版或便携 ZIP。便携版解压即可运行，无需另装 Qt。
> **官方网站**：[https://xdst2.github.io/soleview/](https://xdst2.github.io/soleview/) · **QQ 交流群**：`1134122173`

> **0.9.2** 已发布：新增 **Ultra HDR JPEG（增益图）** 解码（随仓静态 `libultrahdr`）；HDR / EXR 自动曝光改为中灰锚定，可选 **AgX（默认）/ ACES Fitted / Khronos PBR Neutral / Reinhard** 四条色调映射曲线与 8bit 防色带抖动，曝光补偿仅本次会话有效；设置页支持每页「恢复本页默认」，补全 8 键鼠标/滚轮映射（右键 / X / Y 支持拖拽平移），翻页效果默认改为「无」；延续 0.9.1 的双图并排对比、110 种文件关联、360° 全景与实况照片组件默认安装及离线源兜底。完整清单见 [更新日志](CHANGELOG.md) 与 [v0.9.2 发布说明](https://github.com/xdsT2/soleview/releases/tag/v0.9.2)。

![SoleView 主窗口：顶部栏与底部控制胶囊浮在照片上](docs/screenshots/01-main.webp)

> 想先知道**实现到什么程度、哪些还没做**？看 [ROADMAP.md](ROADMAP.md)。
> 自测入口（`--smoke` / `--probe`）与架构取舍见 [ARCHITECTURE.md](ARCHITECTURE.md)。

本项目**从零重写**，不包含任何第三方专有代码或二进制。其功能范围与架构理解，来自对 Honeyview（Bandisoft 已停更的免费看图器）官方安装包的逆向分析——但这是两个独立的工程：SoleView 是原创实现。

## 界面一览

截图全部由 SoleView 自己渲染（不是系统抓屏），点开任意一张看细节。

| 浏览与查看 | 效果与配置 |
|:--:|:--:|
| [![缩略图浏览](docs/screenshots/02-thumbnails.webp)](docs/SCREENSHOTS.md) | [![图片信息](docs/screenshots/03-info.webp)](docs/SCREENSHOTS.md) |
| **缩略图浏览**<br>底部横排，按需异步生成 | **图片信息**<br>EXIF / GPS / 直方图，`Tab` 呼出 |
| [![双页阅览](docs/screenshots/04-spread.webp)](docs/SCREENSHOTS.md) | [![图像效果](docs/screenshots/06-effects.webp)](docs/SCREENSHOTS.md) |
| **双页阅览**<br>画册、漫画并排看 | **图像效果**<br>反色 / Gamma / 旋转 / 插值 |
| [![右键菜单](docs/screenshots/07-context-menu.webp)](docs/SCREENSHOTS.md) | [![设置](docs/screenshots/09-settings.webp)](docs/SCREENSHOTS.md) |
| **右键菜单**<br>按功能分组，标快捷键 | **设置**<br>统一布局，支持深浅主题 |
| [![查看器右键菜单设置页](docs/screenshots/10-context-menu-settings.webp)](docs/SCREENSHOTS.md) | [![启动画面](docs/screenshots/11-start.webp)](docs/SCREENSHOTS.md) |
| **查看器右键菜单**<br>大纲 + 实时预览 | **启动画面**<br>拖入、选图或整夹打开 |

**[全部 11 张截图（含说明）→](docs/SCREENSHOTS.md)**


## 功能

**看图核心**
- 缩放（含对数空间平滑缩放）/ 平移 / 适配窗口 / 实际大小 / 全屏 / 无边框贴图模式 / 鸟瞰导航器
- 旋转 90° / 水平垂直翻转（支持无损方向元数据写回，提供仅预览 / 手动 / 自动三档）/ 交互式裁剪 / 按比例调整大小
- **双图并排对比**（`Ctrl+Shift+D` / `--compare`，同步缩放与归一化中心平移）
- 幻灯片（间隔可配）、设壁纸

**浏览与管理**
- 目录序列切换（方向键 / 翻页 / 空格）、照片文件夹 1–20（`Alt+P` 面板，`Insert` / `Ctrl+Insert` 一键复制或移动）
- 底部横向胶片栏（异步缩略图）、图片总览网格（五档缩放与按日期/大小分组）
- 动图（GIF / WebP / APNG / ANI / AVIF / HEICS / JXL）与多页 TIFF 播放控制栏、逐帧步进与「复制当前帧」
- ZIP / CBZ / RAR（RAR4/5）及 `.docx` / `.pptx` / `.xlsx` / `.epub` / `.apk` / `.jar` 虚拟目录直读
- F6 文件与批量重命名（模板预览 + 冲突拦截）、收藏夹 + 最近打开

**格式与色彩**（支持 110 种扩展名）
- 常规与专业：PNG / JPEG / BMP / GIF / WebP / TIFF / ICO / PSD / PSB / SVG / SVGZ / QOI / JXL / Netpbm / XBM / XPM 等
- HDR 与广色域：**Ultra HDR JPEG（增益图）**、Radiance `.hdr`、OpenEXR `.exr`（中灰锚定自动曝光 + AgX / ACES Fitted / Khronos PBR Neutral / Reinhard 四曲线）、显示器 ICC（SDR 转换与 ACM 感知）
- RAW 与现代静态：39 种相机 RAW（`libraw`）及 RAW+JPG 分组；HEIC / AVIF（`libheif`）
- 超大图引擎：磁盘瓦片金字塔（`tiles/v2`–`v3`）、按需流式解码与四档性能预算

**可选扩展组件**（安装向导默认勾选，随包提供 `components\` 本地源支持离线安装）
- **360° 全景查看器**（`soleview-pano.exe`）与 **实况照片组件**（`soleview-live.exe`，支持播放与逐帧选存）

**元数据与文件**
- EXIF / GPS 面板（自研解析器，无 GPL 依赖）、GPS 一键跳转地图、直方图、性能分析页
- 另存为、批量格式转换、独立打印预览与布局

**产品化**
- 13 页分类设置（每页独立「恢复本页默认」与配置导入/导出）、三档底栏样式（悬浮 / 长胶囊 / 贴边）与按钮拖拽排序
- 深色 / 浅色主题、9 种界面语言（简繁中文、英、日、韩、法、德、西、俄）、便携模式、零遥测、零推广

**系统集成**（`shell-ext/` 子项目，纯 Win32 COM + WIC，不依赖 Qt）
- 资源管理器缩略图（含带内嵌缩略图的 PSD / PSB 与 SVG）与右键浏览、转换、预览、图片信息，覆盖 110 种文件关联

## 构建

前置：CMake ≥ 3.16、Qt 6（Widgets / Concurrent / PrintSupport / Network / Svg / LinguistTools，Windows 另需 `Qt6::GuiPrivate`）、必需解码库 `libtiff` / `libjpeg`（pkg-config），以及可选 `libraw` / `libheif` / `libpng` / `libjxl` / `libopenjp2` / `libwebpdemux` / `OpenEXR` / `libarchive`（pkg-config）。

主程序：

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/Qt
cmake --build build
```

壳扩展（仅 Windows，`shell-ext/`）：

```bash
cmake -S shell-ext -B build-shell64 -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build-shell64
# 管理员注册：shell-ext/scripts/Register-SoleThumb.ps1
```

32 位交叉构建、自测与卸载见 [shell-ext/README.md](shell-ext/README.md)。

MSYS2 一键：

```bash
pacman -S --needed mingw-w64-x86_64-{toolchain,cmake,ninja,qt6-base,qt6-svg,qt6-imageformats,qt6-tools,libtiff,libjpeg-turbo,libraw,libheif}
# 可选扩展格式与容器支持：mingw-w64-x86_64-{libpng,libjxl,openjpeg2,libwebp,openexr,libarchive}
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/mingw64
cmake --build build
```

## 目录结构

```
src/          主程序源码（94 个 .cpp + 108 个 .h，约 8.8 万行 C++，含 pano/ 与 live/ 独立组件）
shared/       主程序与工具共享配置键定义
shell-ext/    资源管理器壳扩展：缩略图 + 右键菜单（COM）
shell/        早期壳扩展实现：缩略图 + 预览窗格（保留备查）
tests/        单元测试与契约/端到端测试集（62 个测试源码文件）
third_party/  内嵌第三方库（psd_sdk、nanosvg、qlementine、zlib-ng、libultrahdr）
translations/ 语言文件（9 种语言的 .ts）
resources/    图标与界面素材（全部原创绘制，见 docs/ATTRIBUTION.md）
config/       便携配置（config.ini，不入库）
docs/         截图、管线文档、素材来源与设计规范
website/      官方静态网站源码（部署至 https://xdst2.github.io/soleview/）
packaging/    NSIS 安装包脚本
```

## 素材与许可

界面素材（`resources/skin/`）与保留图标（`resources/quikview.ico`）为本项目程序化绘制，
并启用全新 SoleView 应用图标（`resources/soleview.ico`），不含任何第三方图像素材。每个文件的尺寸、字节数与 SHA-256 记在
`resources/skin/PROVENANCE.json`（`source` 字段区分脚本生成与烘焙两类）；
生成器与设计参数见 [docs/ATTRIBUTION.md](docs/ATTRIBUTION.md)。

第三方库与商标声明见 [NOTICE](NOTICE)。

## 致谢

SoleView 由作者与以下 AI 协作工具共同完成设计、实现、测试与文档工作：

- **Agent 平台**：ChatGPT、WorkBuddy、Trae、豆包、ZCode、OpenCode。
- **模型**：DeepSeek-V4.1 flash、GLM-5.3 flash、GLM 5.3、ChatGPT 6.1 solo、ChatGPT 6.2 solo。

## 免责声明

- 本项目为独立实现，与 Honeyview / Bandisoft 无任何从属、授权或背书关系。
- 不包含任何 Honeyview 的代码、二进制、图标、皮肤素材或语言文件；
  界面尺寸、帧序与热区布局参照其公开可观察行为自行实现。
- "Honeyview" 及相关商标归其权利人所有。

## 许可证

[MIT](LICENSE)
