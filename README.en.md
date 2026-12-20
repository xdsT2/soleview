# SoleView

SoleView is an open-source Windows image viewer with folder navigation, two-page spreads, EXIF inspection, and batch conversion. Built with C++ and Qt 6 under the MIT license.

[![CI](https://github.com/xdsT2/soleview/actions/workflows/ci.yml/badge.svg)](https://github.com/xdsT2/soleview/actions/workflows/ci.yml)
[![Download](https://img.shields.io/github/v/release/xdsT2/soleview?include_prereleases&label=download)](https://github.com/xdsT2/soleview/releases)

[简体中文](README.md) | **English**

> **Windows x64 downloads** · Choose the installer or portable ZIP from the [latest release](https://github.com/xdsT2/soleview/releases/latest). Extract and run the portable version without installing Qt.
> **Website**: [https://xdst2.github.io/soleview/](https://xdst2.github.io/soleview/) · **QQ Group**: `1134122173`

> **0.9.3** is now available: the Settings center, main-window top/bottom chrome, HUD/HDR panels, and context/hamburger/top-bar menus have been rebuilt in an **Apple HIG** style with rounded frosted-glass surfaces, consistent colors and 5 px submenu spacing; all 13 Settings pages are redesigned with search highlighting and free-form layout; the single-image view defaults to an immersive canvas with edge-reveal or lockable top/bottom chrome and a new long-capsule groove dock style; fixes include lost zoom when shrinking from a magnified image, clicking the image area now closes the HDR panel, faster context menus, no hover white block on the top bar, and no dark first row on the Windows integration page. See the [changelog](CHANGELOG.md) and [v0.9.3 release notes](https://github.com/xdsT2/soleview/releases/tag/v0.9.3).

![SoleView main window: top strip and bottom control capsule floating over the photo](docs/screenshots/01-main.webp)

> Most documentation is currently written in Chinese. This page mirrors `README.md`;
> for what is implemented and what is still missing
> see [ROADMAP.md](ROADMAP.md). Testing entry points (`--smoke` / `--probe`) and
> architecture trade-offs are in [ARCHITECTURE.md](ARCHITECTURE.md).

This is a from-scratch rewrite and contains no third-party proprietary code or binaries.
Its feature scope and architectural understanding came from reverse-engineering the installer of
Honeyview (a discontinued free viewer by Bandisoft) — but the two are separate works:
SoleView is an original implementation.

## Screenshots

Every screenshot is rendered by SoleView itself (not captured from the screen). Click one to see it
full size.

| Browsing & viewing | Effects & configuration |
|:--:|:--:|
| [![Thumbnail browser](docs/screenshots/02-thumbnails.webp)](docs/SCREENSHOTS.md) | [![Image info](docs/screenshots/03-info.webp)](docs/SCREENSHOTS.md) |
| **Thumbnail browser**<br>Bottom filmstrip with on-demand previews | **Image info**<br>EXIF / GPS / histogram on `Tab` |
| [![Double-page spread](docs/screenshots/04-spread.webp)](docs/SCREENSHOTS.md) | [![Image effects](docs/screenshots/06-effects.webp)](docs/SCREENSHOTS.md) |
| **Double-page spread**<br>Photo books and comics side by side | **Image effects**<br>Invert / gamma / rotate / resampling |
| [![Context menu](docs/screenshots/07-context-menu.webp)](docs/SCREENSHOTS.md) | [![Settings](docs/screenshots/09-settings.webp)](docs/SCREENSHOTS.md) |
| **Context menu**<br>Grouped, with shortcuts | **Settings**<br>Consistent layout in light and dark themes |
| [![Viewer context menu settings](docs/screenshots/10-context-menu-settings.webp)](docs/SCREENSHOTS.md) | [![Start screen](docs/screenshots/11-start.webp)](docs/SCREENSHOTS.md) |
| **Viewer context menu**<br>Outline plus live preview | **Start screen**<br>Drop a file, pick one, open a folder |

**[All 11 screenshots (with captions) →](docs/SCREENSHOTS.md)**

## Features

**Viewing core**

- Zoom (with log-space smooth zoom animation) / pan / fit to window / actual size / full screen / frameless pin mode / interactive minimap
- Rotate 90° / flip horizontally and vertically (lossless orientation metadata write-back in preview-only, manual, or auto mode) / interactive crop / proportional resize
- **Side-by-side comparison** (`Ctrl+Shift+D` / `--compare`) with synchronized zoom and normalized-center pan
- Slideshow with configurable interval, set as wallpaper

**Browsing & file workflow**

- Directory sequence navigation (arrow keys / Page Up-Down / Space), Photo Folders 1–20 (`Alt+P` panel, `Insert` / `Ctrl+Insert` copy or move)
- Bottom filmstrip with asynchronously decoded thumbnails, overview grid (5 zoom steps and date/size grouping)
- Animated image playback bar (GIF / WebP / APNG / ANI / AVIF / HEICS / JXL) and multi-page TIFF frame stepping with one-click copy current frame
- Direct in-memory browsing of ZIP / CBZ / RAR (RAR4/5) and `.docx` / `.pptx` / `.xlsx` / `.epub` / `.apk` / `.jar` image containers
- F6 single/batch rename with live template preview and collision guard, favorites and recent files

**Formats & color** (110 supported extensions)

- Standard & pro: PNG / JPEG / BMP / GIF / WebP / TIFF / ICO / PSD / PSB / SVG / SVGZ / QOI / JXL / Netpbm / XBM / XPM and more
- HDR & color management: **Ultra HDR JPEG (gain map)**, Radiance `.hdr`, OpenEXR `.exr` (mid-gray auto-exposure + AgX / ACES Fitted / Khronos PBR Neutral / Reinhard curves), display ICC transform (ACM-aware)
- RAW & modern: 39 camera RAW extensions (`libraw`) with RAW+JPG pairing; HEIC / AVIF (`libheif`)
- Giant-image pipeline: disk tile pyramid (`tiles/v2`–`v3`), on-demand streaming decode, and 4-tier performance budgets

**Optional components** (selected by default in installer, shipped locally under `components\` for offline install)

- **360° Panorama Viewer** (`soleview-pano.exe`) and **Live Photo Viewer** (`soleview-live.exe` with playback and per-frame export)

**Metadata & file operations**

- EXIF / GPS panel with a hand-written parser (no GPL dependency), one-click jump to map, histogram, and Performance tab
- Save as, batch format conversion, built-in print preview and layout

**Product details**

- 13-page categorized Settings dialog (per-page reset to defaults, config export/import), 3 bottom-bar styles (floating / capsule / edge) with drag-reorderable buttons
- Dark and light themes, 9 UI languages (Simplified/Traditional Chinese, English, Japanese, Korean, French, German, Spanish, Russian), portable mode, no telemetry, no promotion

**Explorer integration** (`shell-ext/`, bare Win32 COM + WIC, no Qt dependency)

- File Explorer thumbnails (including embedded PSD / PSB previews and SVG) plus context-menu commands for browsing, conversion, preview, and image info across 110 registered extensions

## Build

Prerequisites: CMake ≥ 3.16, Qt 6 (Widgets / Concurrent / PrintSupport / Network / Svg / LinguistTools, plus `Qt6::GuiPrivate` on Windows), required `libtiff` / `libjpeg` (pkg-config), and optional `libraw` / `libheif` / `libpng` / `libjxl` / `libopenjp2` / `libwebpdemux` / `OpenEXR` / `libarchive` (pkg-config).

Main application:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/path/to/Qt
cmake --build build
```

Shell extension (Windows only, `shell-ext/`):

```bash
cmake -S shell-ext -B build-shell64 -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build-shell64
# run shell-ext/scripts/Register-SoleThumb.ps1 as administrator to register
```

32-bit cross-build, self-test and unregistration: see [shell-ext/README.md](shell-ext/README.md).

One-liner with MSYS2:

```bash
pacman -S --needed mingw-w64-x86_64-{toolchain,cmake,ninja,qt6-base,qt6-svg,qt6-imageformats,qt6-tools,libtiff,libjpeg-turbo,libraw,libheif}
# Optional extra formats & archives: mingw-w64-x86_64-{libpng,libjxl,openjpeg2,libwebp,openexr,libarchive}
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/mingw64
cmake --build build
```

## Layout

```
src/          application sources (94 .cpp + 108 .h, ~93k lines of C++, incl. pano/ and live/)
shared/       shared config key definitions
shell-ext/    Explorer shell extension: thumbnail + context menu (COM)
shell/        earlier shell extension: thumbnail + preview pane (kept for reference)
tests/        unit and integration test suite (62 test source files)
third_party/  vendored libraries (psd_sdk, nanosvg, qlementine, zlib-ng, libultrahdr)
translations/ 8 .ts translation files (+ built-in Simplified Chinese, 9 UI languages)
resources/    icons and UI artwork, all drawn for this project (see docs/ATTRIBUTION.md)
config/       portable configuration (config.ini, not tracked)
docs/         screenshots, pipeline notes, asset provenance, design guidelines
website/      official static website source (https://xdst2.github.io/soleview/)
packaging/    NSIS installer script
```

## Assets and licensing

All UI artwork (`resources/skin/`), the new application icon (`resources/soleview.ico`), and the legacy fallback icon (`resources/quikview.ico`) were drawn
for this project. No third-party image assets are included. Size, byte count and SHA-256 of every
file are recorded in `resources/skin/PROVENANCE.json`; the `source` field distinguishes files that
are generated by script from baked bitmaps. The generator and its parameters are documented in
[docs/ATTRIBUTION.md](docs/ATTRIBUTION.md).

Third-party libraries and trademark notices: see [NOTICE](NOTICE).

## Contributors

SoleView was designed, implemented, tested and documented jointly by the author and the following AI collaboration tools:

- **Agent platforms**: ChatGPT, WorkBuddy, Trae, Doubao, ZCode, OpenCode.
- **Models**: DeepSeek-V4.1 flash, GLM-5.3 flash, GLM 5.3, ChatGPT 6.1 solo, ChatGPT 6.2 solo.

## Disclaimer

- This project is an independent implementation. It is not affiliated with, authorized by, or
  endorsed by Honeyview or Bandisoft.
- It contains no Honeyview code, binaries, icons, skin assets or language files. UI dimensions,
  frame order and hit-box layout were implemented independently from publicly observable behavior.
- "Honeyview" and related trademarks belong to their respective owners.

## License

[MIT](LICENSE)
