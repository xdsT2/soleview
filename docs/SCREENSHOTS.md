# 界面一览 · Screenshots

[← 返回 README](../README.md)

> 第 7、10 节展示 **SoleView 1.0.0**（2027-01-01）的默认右键菜单和设置预览。其余截图保留自 0.9.3（2026-12-17）。所有截图均由 SoleView 自身渲染。

Sections 7 and 10 show the default menu and its settings in SoleView 1.0.0. The other screenshots show 0.9.3. SoleView rendered all images directly.

---

## 1. 打开即看 · Open and view

双击图片直接看。顶部栏和底部胶囊浮在画面上，鼠标移开就淡出，画面永远是满的。

Double-click any image. The top strip and bottom capsule float over the picture and fade out
when the pointer leaves — the image always gets the whole window.

![主界面](screenshots/01-main.webp)

---

## 2. 缩略图浏览 · Thumbnail browser

底部横向胶片栏：按可见范围异步生成缩略图，保留照片比例，支持滚轮浏览；点击切换时当前项高亮并自动居中，开合不推动主图与控制栏。

A horizontal filmstrip along the bottom: thumbnails are generated asynchronously for the visible
range, keep their aspect ratio, and scroll with the wheel. Clicking one highlights and centers it;
opening or closing the strip never shifts the image or the control island.

![缩略图浏览](screenshots/02-thumbnails.webp)

---

## 3. 图片信息 · Image info

`Tab` 呼出左上角信息卡片：文件名、体积、修改时间、位深、相机制造商 / 型号 / 软件、拍摄时间、
GPS（可一键在地图上查看），直方图折叠在底部。卡片浮在画面上，不挤压图片。EXIF 是自研解析器，
不依赖任何 GPL 库。

`Tab` brings up the info card at the top-left: file name, size, modified time, bit depth, camera
make / model / software, capture time, GPS (with a "show on map" link), and a collapsible
histogram. The card floats over the image instead of squeezing it. The EXIF parser is our own —
no GPL dependency.

![图片信息](screenshots/03-info.webp)

---

## 4. 双页阅览 · Double-page spread

画册、漫画、扫描件并排看，缩放到跨页宽度，翻页一次翻两页。

For photo books, comics and scans: two pages side by side at spread width, one keypress per spread.

![双页阅览](screenshots/04-spread.webp)

---

## 5. 1:1 看像素 · 100% pixel view

点底部缩放胶囊切到 100%，照片按原始像素显示，树叶纹理和噪点都不被插值抹掉。

Tap the zoom capsule to switch to 100%: the photo is shown pixel for pixel, so fine texture and
grain stay visible instead of being smoothed away.

![100% 原图](screenshots/05-zoom.webp)

---

## 6. 图像效果 · Image effects

反色、Gamma 校正、旋转、翻转、缩放插值（最近邻 / 双线性 / Lanczos）。只影响显示，不动原文件。

Invert, gamma, rotate, flip, and resampling mode (nearest / bilinear / Lanczos).
Display only — the file on disk is untouched.

![图像效果](screenshots/06-effects.webp)

---

## 7. 右键菜单 · Context menu

普通图片的默认菜单保留五个快捷按钮，下方有 13 项。可以直接另存或转换当前图片，也可以从「打印与预览」选择操作。升级会保留原有布局。

For a regular image, the default menu has five quick actions and 13 entries. Save or convert the current image directly, or open the print and preview submenu. Upgrading preserves your existing layout.

![SoleView 1.0.0 默认右键菜单](screenshots/07-context-menu-1.0.0.png)

[查看 0.9.3 的菜单截图](screenshots/07-context-menu.webp)


---

## 8. 批量转换 · Batch convert

格式、尺寸、质量、输出目录一次设好，整个列表一起转。原文件默认保留。

Format, size, quality and output folder set once — the whole file list converts in one go.
Originals are kept by default.

![批量转换](screenshots/08-convert.webp)

---

## 9. 设置 · Settings

左侧十三个分类，右侧就地生效的选项：通用、浏览、主题与材质、底栏与工具栏、画面信息、渲染与画质、缓存与载入、键盘、鼠标与滚轮、查看器右键菜单、Windows 集成、扩展、关于。

Thirteen categories on the left, options on the right: general, browsing, theme & materials, dock &
toolbar, image info, rendering & quality, cache & loading, keyboard, mouse & wheel, viewer
right-click menu, Windows integration, extensions, and About.

![设置](screenshots/09-settings.webp)

---

## 10. 查看器右键菜单（设置页） · Viewer context menu settings

在「设置 → 查看器右键菜单」中调整顶部快捷按钮和菜单顺序。点击右侧预览可以展开子菜单或定位到对应的设置。选择「恢复默认菜单」会重置自定义顺序、开关和顶部快捷按钮。

Reorder commands and choose quick actions in the context menu settings. Click the preview to expand a submenu or locate its settings. Restoring the default menu resets the order, visibility and quick actions.

![SoleView 1.0.0 查看器右键菜单设置](../website/assets/img/v1.0.0/menu-settings.png)

[查看 0.9.3 的设置截图](screenshots/10-context-menu-settings.webp)


---

## 11. 启动画面 · Start screen

没打开图的时候也不空着：拖进来、选图片、或者直接打开整个文件夹。

Nothing open? Drop a file in, pick one, or open a whole folder.

![启动画面](screenshots/11-start.webp)

---

## 关于示例照片 · About the sample photos

截图里的照片取自本地测试素材库 `Z049-新西兰风光`（4K 风景原图），**只用于界面演示截图**，
不随程序分发，也不在仓库的其它位置出现。

The photos come from the local test asset set `Z049-新西兰风光` (4K landscape originals) and are
used **only inside these screenshots**; they are not shipped with the program.
