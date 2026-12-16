# 支持的图片格式

> 本页是 `src/DirectoryLoader.cpp` 中 `kImageGroups` 的镜像：目录扫描、文件对话框、压缩包内抽图都从那张表派生。
> 新增或移除格式请**先改代码里的表**，再同步本页；两处不一致以代码为准。
>
> 当前白名单 **110 个扩展名**（不含下方的「压缩包与文档容器」）。扩展名一律小写、不带点。

## 常用图片（14）

`png` `jpg` `jpeg` `jpe` `jif` `jfi` `jfif` `bmp` `dib` `rle` `gif` `webp` `tif` `tiff`

## 图标与光标（4）

`ico` `cur` `icns` `ani`

## 其他图片（47）

`tga` `mng` `wbmp` `ppm` `pgm` `pbm` `pnm` `xbm` `xpm` `psd` `psb` `svg` `svgz` `wmf` `emf` `qoi` `hdr` `pic` `dds` `jxr` `wdp` `hdp` `pcx` `sgi` `rgb` `rgba` `bw` `int` `inta` `pam` `pfm` `ras` `sun` `ff` `xwd` `dpx` `apng` `jp2` `j2k` `j2c` `jpf` `jpx` `jxl` `exr` `kra` `ora` `livp`

## 相机与无损（45）

`heic` `heif` `hif` `avif` `avifs` `heics` `dng` `nef` `cr2` `cr3` `crw` `arw` `sr2` `srf` `srw` `rw2` `orf` `raf` `pef` `raw` `nrw` `3fr` `fff` `iiq` `rwl` `x3f` `mrw` `dcr` `kdc` `erf` `mef` `mos` `k25` `mdc` `ptx` `pxn` `bay` `cap` `dcs` `drf` `eip` `gpr` `rwz` `sti` `ari`

## 压缩包与文档容器（19）

这些后缀本身不是图片，打开时自动抽出内嵌图片；定义在 `src/ArchiveKinds.h`。

`zip` `cbz` `rar` `cbr` `docx` `docm` `dotx` `pptx` `pptm` `potx` `xlsx` `xlsm` `xltx` `odt` `ods` `odp` `epub` `apk` `jar`

- `rar` `cbr`（RAR4 / RAR5）：走 `RarArchive`（基于可选 `libarchive`；不支持加密、固实或分卷包）。
- 其余 17 种 ZIP 系容器：走 `ZipArchive`（自研中央目录解析 + miniz；内存解压不落盘，不解密）。

## 能力备注

| 能力 | 覆盖格式 |
|---|---|
| 动图 / 多帧 | `gif` `webp`（`libwebpdemux`）`apng`（含多帧 `.png`）`ani` `mng` `jxl`（`libjxl`）`avif` `avifs` `heics` `heic`；多页 `tif` `tiff` 可逐帧 |
| 透明通道 | `png` `webp` `gif` `tif` `ico` `cur` `icns` `psd` `dds` `exr` `jxl` `avif` |
| 16bit / 浮点 / HDR | `hdr` `pic` `exr` `pfm` `tif` `psd` `dds` `jxl`，以及 **Ultra HDR JPEG**（`.jpg` / `.jpeg` 内含增益图，由随仓静态 `libultrahdr` 合成线性 HDR 后走 `HdrPreview` 统一色调映射） |
| 实况照片 | `livp`（Apple 实况图容器，主程序通过 `ExtraImageLoader` 解内嵌静图，视频播放与逐帧选存在可选组件 `soleview-live`；另支持 iPhone 同名侧车与 Android Motion Photo 探测） |
| 专用解码器与扩展库 | `psd` `psb` → `PsdLoader`（内嵌 `psd_sdk`）；`svg` `svgz` → `SvgLoader`（`Qt6::Svg`）；39 种 RAW → `RawImageLoader`（`libraw`）；`heic` 系 → `HeifLoader`（`libheif`）；Ultra HDR JPEG → `UltraHdrLoader`（随仓静态 `libultrahdr`）；`exr` / `hdr` / `pic` → `HdrExrDecode`（`OpenEXR` + Radiance HDR）；`ExtraImageLoader` 覆盖 `libopenjp2`（`jp2` 系）、`libjxl`（`jxl`）、`libwebpdemux`（动图 `webp`）、Windows WIC（`jxr`/`wdp`/`hdp` 及 DDS BC6H/BC7 回退）、Windows GDI+（`wmf`/`emf`）与自研软解（`qoi`/`dds`/`ani`/`apng`/`pcx`/`sgi` 系/`pam`/`pfm`/Netpbm/`xbm`/`xpm`/`ras`/`sun`/`ff`/`xwd`/`dpx`/`kra`/`ora`/`livp` 静图）；另 `libtiff`、`libjpeg`、`libpng`（配随仓 `zlib-ng`）用于超大图流式行源与瓦片金字塔 |
| 压缩包内**不可**直接读 | 由 `DirectoryLoader.cpp` 的 `isArchiveDecodableExt()` 与 `ExtraImageLoader::isArchiveExcludedExt()` 联合排除（共 90 种）：`psd` `psb`、`svg` `svgz`、全部 39 种相机 RAW、6 种 HEIF/AVIF（`heic` `heif` `hif` `avif` `avifs` `heics`），以及全部 41 种走 `ExtraImageLoader::isExtraPath()` 的格式（`ani` `apng` `dds` `dpx` `emf` `exr` `ff` `hdp` `hdr` `j2c` `j2k` `jp2` `jpf` `jpx` `jxl` `jxr` `kra` `livp` `ora` `pam` `pbm` `pcx` `pfm` `pgm` `pic` `pnm` `ppm` `qoi` `ras` `rgb` `rgba` `bw` `int` `inta` `sgi` `sun` `wdp` `wmf` `xbm` `xpm` `xwd`）。包内可直接解码其余 **20 种** 走 `QImageReader` / `QIODevice` 内存解码的常规与图标格式 |
| 超限门限与流式回落 | **全量整图门限**：单边 `65536` 像素 / 总量 `4.5 亿像素` / 单次分配 `3072 MB`，并按实际每像素字节数预检可用物理内存（超当前可用物理内存 **60%** 即在解码前拒绝并提示，避免换页卡死），见 `src/DecodeLimits.h`。<br>**瓦片管线与性能预算**：原生分块 TIFF（`PyramidEngine`）及满足流式白名单的超大图（PNG / JPEG / BMP / 条带 TIFF）不整图驻留，独立准入门限为单边 `262144` 像素 / 总量 `160 亿像素`（`DecodeLimits::exceedsTilePipeline()`）；设置页四档「性能预算」（低 / 中 / 高 / 无限制，`src/PerfBudget.h`）控制冷开整图直出上限，超出档位上限或安全内存占比时自动无感回落单遍流式瓦片，不报错拒开 |

> **白名单不等于一定能解码**：实际能力取决于打包进安装包的 Qt `imageformats` 插件、Windows WIC/GDI+，以及 `libtiff` / `libjpeg` / `libpng` / `libraw` / `libheif` / `libjxl` / `libopenjp2` / `libwebpdemux` / `OpenEXR` / `libarchive` / 随仓 `libultrahdr` 等扩展库。发布包缺插件或可选库时，表现为「格式头有效但读不出数据」或「不支持」，不会崩溃。

## 已知限制

- **`jp2` `j2k` `j2c` `jpf` `jpx` 走内置 `libopenjp2`，不再依赖 Qt 的 jasper 插件**：`tools/package.sh` 的「[4/7] 剔除不支持的格式插件」段仍会删除 `qjp2.dll` 与 `libjasper.dll`（规避 MSYS2 jasper 断言崩溃），但 `ExtraImageLoader` 已直接链接 **`libopenjp2`** 解码 JPEG 2000，且 `tools/package.sh` 已将 `libopenjp2-*.dll` 纳入发布包。当前仅在未启用 `libopenjp2` 的自编构建中不可用；另外 `ExtraImageLoader::decodeJp2()` 仅识别标准 JP2 文件盒头与 J2K 码流头，暂不支持色度子采样分量（subsampled components）与 JPM 变体。
- **本表是白名单，不是实测清单**：冷门格式（`int` `inta` `bw` `ff` `pic` `rgb` `rgba` `sgi` `pcx` `xwd` `dpx` `pfm` `ras` `sun` 等）与各厂商 RAW 尚未逐个实测能否打开。实测进度见 [Issue #46](https://github.com/xdsT2/soleview/issues/46)。

## 新增一个格式的步骤

1. 在 `src/DirectoryLoader.cpp` 对应数组里加扩展名（小写、不带点）。
2. 需要专用解码器的，在 `PsdLoader` / `SvgLoader` / `ExtraImageLoader` / `HdrExrDecode` / `UltraHdrLoader` 里接入，并在 `isArchiveDecodableExt()` / `ExtraImageLoader::isArchiveExcludedExt()` 里决定是否允许包内读。
3. 加样本到 `tests/fixtures/format-samples/`，补对应单测或冒烟命令。
4. 同步本页；用户能感知的变化写进 `CHANGELOG.md`。
