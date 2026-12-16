#!/usr/bin/env bash
# SoleView 完整发布产物：免安装 zip（package.sh）+ NSIS 安装包（makensis）。
#
# 用法：
#   tools/package-installer.sh [build目录] [输出目录]
#
# 为什么要这个脚本：以前安装包是人工按 packaging/README.md 手敲 4 条命令产出的，
# 于是出现过「setup 比最后一次代码提交还早」的过期包。现在只有一条命令，
# 版本从 CMakeLists.txt 读，zip 与 setup 用同一份 staging payload。
#
# 版本链路（唯一真源 → 四个消费点）：
#   CMakeLists.txt project(VERSION 0.4.0)
#     ├─ zip 名            soleview-0.4.0-win64.zip
#     ├─ setup 名          SoleView-0.4.0-setup.exe
#     ├─ /DAPPVERSION      安装向导显示名 + DisplayVersion
#     └─ /DAPPVERSION_RC   VIProductVersion 0.4.0.0
#   exe 内的 VERSIONINFO 由 CMake configure_file 生成，无需脚本介入。
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD_DIR="${1:-$REPO_ROOT/build}"
OUT_DIR="${2:-$REPO_ROOT/dist}"

# shellcheck source=lib/version.sh
source "$REPO_ROOT/tools/lib/version.sh"

VERSION="$(qv_read_version "$REPO_ROOT")" || exit 1
VERSION_RC="$(qv_version_rc "$VERSION")"

case "$BUILD_DIR" in /*|[A-Za-z]:*) ;; *) BUILD_DIR="$PWD/$BUILD_DIR" ;; esac
case "$OUT_DIR"   in /*|[A-Za-z]:*) ;; *) OUT_DIR="$PWD/$OUT_DIR"     ;; esac

STAGE="$OUT_DIR/soleview-${VERSION}-win64"
ZIP="$OUT_DIR/soleview-${VERSION}-win64.zip"
SETUP="$OUT_DIR/SoleView-${VERSION}-setup.exe"

# makensis 不一定在 PATH 里（NSIS 装在 Program Files）
MAKENSIS="${MAKENSIS:-}"
if [ -z "$MAKENSIS" ]; then
    if command -v makensis >/dev/null 2>&1; then
        MAKENSIS="$(command -v makensis)"
    else
        for cand in "/c/Program Files (x86)/NSIS/makensis.exe" \
                    "/c/Program Files/NSIS/makensis.exe"; do
            if [ -x "$cand" ]; then MAKENSIS="$cand"; break; fi
        done
    fi
fi
[ -n "$MAKENSIS" ] || { echo "找不到 makensis（装 NSIS 3.x，或用 MAKENSIS=<路径> 指定）" >&2; exit 1; }

echo "版本：${VERSION}（安装包 RC ${VERSION_RC}）"
echo "makensis：$MAKENSIS"

echo "[1/3] payload —— tools/package.sh 产 staging 与 zip（同一份 payload）"
# 正式发布包必须带自建纯解码 libheif：退回 MSYS2 版会多约 50MB 编码器 DLL。
SOLEVIEW_REQUIRE_DECODE_ONLY_LIBHEIF=1 QUIKVIEW_REQUIRE_DECODE_ONLY_LIBHEIF=1 "$REPO_ROOT/tools/package.sh" "$BUILD_DIR" "$OUT_DIR"

# MUI_ICON 直接引用 ${SRC}\soleview.ico，缺了就编不过；这里先给出明确信息
[ -f "$STAGE/soleview.ico" ] || { echo "staging 缺 soleview.ico（MUI_ICON 依赖），中止" >&2; exit 1; }

echo "[2/3] makensis 编译安装包"
# makensis 只吃 Windows 路径；Git Bash 会把 /D... 当成路径改写，必须关掉转换
SRC_WIN="$(cygpath -w "$STAGE")"
OUT_WIN="$(cygpath -w "$SETUP")"
# 360° 全景查看器载荷目录：可选安装节（SEC_PANO）从这里取 exe。
# 组件**不在 staging 里**（package.sh 把它放在 $OUT_DIR/_pano-payload）：
# 主安装节的 File /r 因此不可能把它递归解出，装不装只由向导里那一节决定。
# 早期用 /x "extensions\*.*" 排除的做法实测没拦住（0.5.6 静默安装后组件照样
# 落进安装目录的 extensions\），改成目录隔离后不再依赖排除规则。
EXT_WIN="$(cygpath -w "$OUT_DIR/_pano-payload")"
# beta 独立通道：SOLEVIEW_BETA=1 时给 NSIS 打开 BETA_CHANNEL（独立 APPNAME /
# 安装目录 / 卸载项，并跳过壳扩展与文件关联注册），正式版不带这个开关。
BETA_DEFINE=()
if [ "${SOLEVIEW_BETA:-0}" = "1" ]; then
    BETA_DEFINE=("/DBETA_CHANNEL")
fi
rm -f "$SETUP"
cd "$REPO_ROOT"
MSYS2_ARG_CONV_EXCL='*' "$MAKENSIS" \
    "/DSRC=$SRC_WIN" \
    "/DEXTSRC=$EXT_WIN" \
    "/DOUTFILE=$OUT_WIN" \
    "/DAPPVERSION=$VERSION" \
    "/DAPPVERSION_RC=$VERSION_RC" \
    "${BETA_DEFINE[@]}" \
    "packaging/soleview.nsi"

echo "[3/3] 校验产物"
[ -f "$SETUP" ] || { echo "安装包没产出：$SETUP" >&2; exit 1; }

echo
for f in "$ZIP" "$SETUP"; do
    [ -f "$f" ] || { echo "缺产物：$f" >&2; exit 1; }
    printf '%s\n  大小 %s B（%s）\n  SHA256 %s\n' \
        "$f" "$(stat -c %s "$f")" "$(du -h "$f" | cut -f1)" \
        "$(sha256sum "$f" | cut -d' ' -f1)"
done
