#!/usr/bin/env bash
# =============================================================================
# tools/bench-open.sh — SoleView 开图性能基线（A 冷启动 / B 窗口内换图 / C 大图与巨图）
#
# 目的：把「开图快不快」统一成一套可对比口径，供 Issue #114 提速前后对照。
#
# 量的是什么
#   A 冷启动→首图可见：外部脚本计时，进程 fork 前起表 → 日志出现 first-paint 止，
#     含 main() 之前的加载/Qt 静态初始化；并附 PerfProbe 内部「startup-main→首帧」
#     以拆分进程外/进程内开销。
#   B 已有窗口收普通照片：一次进程内连开两张（第 2 张走 --smoke openpath:，与用户
#     在窗口里再开一张是同一个 openFile 入口），取 open→first-paint 的进程内间隔。
#   C 8K 图 / 已缓存超大图重开：同样取 open→first-paint，并附外部端到端。
#     「已缓存」= 瓦片库（SOLEVIEW_TILE_ROOT）里该图的层已建好，冷/热由脚本控制。
#
# 判据来源（不改业务源码）
#   src/PerfProbe.h 的环境变量探针 SOLEVIEW_PERF_LOG=<日志>，每次打点追加
#   `seq,stage,elapsed_us,detail`。首帧判定 = ImageCanvas 首帧 paintEvent 里的
#   `first-paint`，语义是「图片像素已上屏」而非「setPixmap 完成」。
#
# 隔离与可重复性
#   * 每轮一份全新空 ini（SOLEVIEW_CONFIG_PATH），避免窗口几何/主题/缓存大小残留；
#   * 瓦片库走 SOLEVIEW_TILE_ROOT，指到本轮临时目录：不污染用户真实缓存，
#     且「清空=冷、保留=热」可控；
#   * 每轮独立日志文件，不追加同一份，避免串轮。
#
# 用法
#   tools/bench-open.sh                 # 全场景，各类 5 次
#   tools/bench-open.sh -n 3            # 每类 3 次（下限 3）
#   tools/bench-open.sh --scene A,B     # 只跑指定场景（A,B,C8K,CHUGE）
#   tools/bench-open.sh --report x.md   # 同时把 markdown 报告写盘
#   tools/bench-open.sh --no-huge       # 跳过 4 GB 巨图（首次建层慢）
#
# 依赖：msys64 的 bash/awk/sort、build/soleview.exe、PowerShell（取机器信息/兜底清理）
# =============================================================================
set -uo pipefail
export LC_ALL=C
export LANG=C
export MSYS2_ARG_CONV_EXCL='*'   # 参数里的 Windows 路径原样交给 exe

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
REPO_ROOT=$(cd -- "$SCRIPT_DIR/.." && pwd)

EXE="${SOLEVIEW_EXE:-$REPO_ROOT/build/soleview.exe}"
TOOLCHAIN_BIN="${SOLEVIEW_TOOLCHAIN_BIN:-/e/Agent/Tencent/WorkBuddy/Workspace/tools/msys64/mingw64/bin}"
SAMPLE_DIR="${SOLEVIEW_BENCH_SAMPLES:-/e/A1/XiaoMiFeng/测试素材/基准测试/4K原素材}"
HUGE_TIF="${SOLEVIEW_BENCH_HUGE:-/e/A1/XiaoMiFeng/测试素材/HDREXR等不同测试数据样本/eso1242a.tif}"

RUNS=5
SCENES="A,B,C8K,CHUGE"
OUT_ROOT="$REPO_ROOT/build/bench"
REPORT=""
PREP_IDLE=20
PREP_TIMEOUT=900
TIMEOUT_DEFAULT=60

usage() { sed -n '3,37p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; }

while [[ $# -gt 0 ]]; do
  case $1 in
    -n|--runs) RUNS=${2:-5}; shift 2 ;;
    --scene|--scenes) SCENES=$2; shift 2 ;;
    --exe) EXE=$2; shift 2 ;;
    --samples) SAMPLE_DIR=$2; shift 2 ;;
    --huge) HUGE_TIF=$2; shift 2 ;;
    --out) OUT_ROOT=$2; shift 2 ;;
    --report) REPORT=$2; shift 2 ;;
    --prep-idle) PREP_IDLE=$2; shift 2 ;;
    --no-huge) SCENES=${SCENES//,CHUGE/}; SCENES=${SCENES//CHUGE,/}; shift ;;
    -h|--help) usage; exit 0 ;;
    *) echo "未知参数: $1" >&2; usage; exit 2 ;;
  esac
done

if (( RUNS < 3 )); then
  echo "每类至少 3 次（当前 $RUNS），按 3 次跑。" >&2
  RUNS=3
fi

die()  { echo "错误: $*" >&2; exit 1; }
note() { printf '%s\n' "$*" >&2; }

[[ -x "$EXE" ]] || die "找不到可执行文件 $EXE（先 cmake -S . -B build && cmake --build build -j8）"
[[ -d "$SAMPLE_DIR" ]] || die "找不到样本目录 $SAMPLE_DIR"
[[ -d "$TOOLCHAIN_BIN" ]] && export PATH="$TOOLCHAIN_BIN:$PATH"
# 这个 Agent 环境的 PATH 里常没有 System32（tasklist/powershell 会找不到），补上
for d in /c/Windows/System32 /c/Windows/System32/WindowsPowerShell/v1.0 /c/Windows; do
  [[ -d $d ]] && export PATH="$PATH:$d"
done

WIN_EXE=$(cygpath -w "$EXE" 2>/dev/null || echo "$EXE")
EXE_BASE=$(basename "$EXE")
EXE_STEM=${EXE_BASE%.exe}

STAMP=$(date +%Y%m%d-%H%M%S)
RUN_DIR="$OUT_ROOT/$STAMP"
mkdir -p "$RUN_DIR" || die "无法创建 $RUN_DIR"
TILES="$RUN_DIR/tiles"
INI_DIR="$RUN_DIR/ini"
mkdir -p "$TILES" "$INI_DIR"

BENCH_START_UNIX_MS=$(( ${EPOCHREALTIME/./} / 1000 ))

# 只清本脚本起的进程：按启动时间过滤，绝不碰用户自己的实例
sweep_own() {
  powershell -NoProfile -Command "
    \$t0 = [datetime]::UnixEpoch.AddMilliseconds($BENCH_START_UNIX_MS)
    Get-Process -Name '$EXE_STEM' -ErrorAction SilentlyContinue |
      Where-Object { \$_.StartTime.ToUniversalTime() -ge \$t0 } |
      Stop-Process -Force -ErrorAction SilentlyContinue" >/dev/null 2>&1
}
trap 'sweep_own' EXIT

OTHER=$(tasklist //FI "IMAGENAME eq $EXE_BASE" 2>/dev/null | grep -c "$EXE_BASE" || true)
if [[ ${OTHER:-0} -gt 0 ]]; then
  note "警告: 已有 $OTHER 个 $EXE_BASE 在跑，数据可能受 CPU 争抢影响。"
fi

GIT_HEAD=$(git -C "$REPO_ROOT" rev-parse --short HEAD 2>/dev/null || echo "unknown")
GIT_BRANCH=$(git -C "$REPO_ROOT" rev-parse --abbrev-ref HEAD 2>/dev/null || echo "unknown")

note "输出目录 : $RUN_DIR"
note "可执行   : $WIN_EXE"
note "样本目录 : $SAMPLE_DIR"
note "基线提交 : $GIT_HEAD ($GIT_BRANCH)"
note "每类次数 : $RUNS"
note ""

# --- 工具 -------------------------------------------------------------------
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }

fresh_ini() {
  cat > "$1" <<'EOF'
[config]
check_updates=false
allow_multiple_instances=true
EOF
}

file_size_mb() {
  local b; b=$(stat -c %s "$1" 2>/dev/null || echo 0)
  awk -v b="$b" 'BEGIN{printf "%.1f", b/1048576}'
}

start_app() {
  local ini=$1 perflog=$2 tileroot=$3
  shift 3
  : > "$perflog"
  export SOLEVIEW_PERF_LOG="$(winpath "$perflog")"
  export SOLEVIEW_CONFIG_PATH="$(winpath "$ini")"
  export SOLEVIEW_TILE_ROOT="$(winpath "$tileroot")"
  APP_T0=${EPOCHREALTIME/./}
  "$WIN_EXE" "$@" >/dev/null 2>&1 &
  APP_PID=$!
}

# 等日志出现第 want 条 first-paint；成功时 PAINT_T = 当时的外部时间戳
wait_first_paint() {
  local log=$1 want=${2:-1} tmo=${3:-$TIMEOUT_DEFAULT}
  local deadline c line
  deadline=$(( ${EPOCHREALTIME/./} + tmo * 1000000 ))
  while :; do
    c=0
    if [[ -f $log ]]; then
      while IFS= read -r line || [[ -n $line ]]; do
        [[ $line == *,first-paint,* ]] && c=$((c+1))
      done < "$log"
    fi
    if (( c >= want )); then PAINT_T=${EPOCHREALTIME/./}; return 0; fi
    if (( ${EPOCHREALTIME/./} >= deadline )); then return 1; fi
  done
}

wait_settle() {
  local log=$1 idle=${2:-$PREP_IDLE} tmo=${3:-$PREP_TIMEOUT}
  local deadline last=-1 cur t_idle
  deadline=$(( ${EPOCHREALTIME/./} + tmo * 1000000 ))
  t_idle=$(( ${EPOCHREALTIME/./} + idle * 1000000 ))
  while :; do
    cur=0
    [[ -f $log ]] && cur=$(wc -l < "$log" 2>/dev/null || echo 0)
    if (( cur != last )); then
      last=$cur
      t_idle=$(( ${EPOCHREALTIME/./} + idle * 1000000 ))
    elif (( ${EPOCHREALTIME/./} >= t_idle )); then
      SETTLE_LINES=$cur; return 0
    fi
    if (( ${EPOCHREALTIME/./} >= deadline )); then SETTLE_LINES=$last; return 1; fi
  done
}

kill_app() {
  local pid=${APP_PID:-}
  if [[ -n $pid ]]; then
    kill -9 "$pid" 2>/dev/null
    wait "$pid" 2>/dev/null
    if kill -0 "$pid" 2>/dev/null; then sweep_own; fi
  fi
  APP_PID=
  sleep 0.3
}

extract_metrics() {
  awk -F',' -v target="$2" '
    { sub(/\r$/, "") }
    $2 == "open"            { op[$1]=$3; if (firstop=="") firstop=$1; lastop=$1 }
    $2 == "first-paint"     { fp[$1]=$3; if (firstfp=="") firstfp=$1; lastfp=$1 }
    $2 == "show-done"       { sd[$1]=$3 }
    $2 == "read-decode-done"{ rd[$1]=$3 }
    $2 == "cache-hit"       { ch[$1]=1 }
    $2 == "cache-miss"      { cm[$1]=1 }
    $2 == "tile-store-hit"  { tsh[$1]=1 }
    $2 == "tile-whole-image"{ twi[$1]=1 }
    $2 == "tile-build"      { tb[$1]=1 }
    $2 == "pyramid-open"    { po[$1]=1 }
    $2 == "startup-main"    { stmain=$3 }
    $2 == "startup-window-shown" { stshown=$3 }
    END {
      s = (target=="last" ? lastfp : (target=="first" ? firstfp : target))
      # 冷启动会先来一条 begin("file")（seq=1），随后 showImage 用 begin("nav") 接管
      # 待定首帧（seq=2），真正落 first-paint 的是后一条；按「首个有 first-paint 的
      # 流程」定位，才不会因为 seq=1 没有首帧而误判成失败。
      if (s == "" || s == "-") { print "SEQ -"; exit }
      print "SEQ", s
      print "CACHE", (ch[s] ? "hit" : (cm[s] ? "miss" : "-"))
      print "STOREHIT", (tsh[s] ? "yes" : "no")
      print "PYRAMID", (po[s] ? "yes" : "no")
      print "TILE", ((tb[s] || twi[s] || tsh[s]) ? "yes" : "no")
      if (op[s] != "" && fp[s] != "") print "OPEN2PAINT", sprintf("%.1f", (fp[s]-op[s])/1000)
      if (op[s] != "" && rd[s] != "") print "OPEN2DECODE", sprintf("%.1f", (rd[s]-op[s])/1000)
      if (op[s] != "" && sd[s] != "") print "OPEN2DONE", sprintf("%.1f", (sd[s]-op[s])/1000)
      if (rd[s] != "" && fp[s] != "") print "DECODE2PAINT", sprintf("%.1f", (fp[s]-rd[s])/1000)
      if (stmain != "" && fp[s] != "") print "MAIN2PAINT", sprintf("%.1f", (fp[s]-stmain)/1000)
      if (stshown != "" && fp[s] != "") print "SHOWN2PAINT", sprintf("%.1f", (fp[s]-stshown)/1000)
    }' "$1"
}

read_metrics() {
  local k v
  M_SEQ="-"; M_CACHE="-"; M_STOREHIT="no"; M_PYRAMID="no"; M_TILE="no"
  M_OPEN2PAINT=""; M_OPEN2DECODE=""; M_OPEN2DONE=""; M_DECODE2PAINT=""
  M_MAIN2PAINT=""; M_SHOWN2PAINT=""
  while read -r k v; do
    case $k in
      SEQ) M_SEQ=$v ;;
      CACHE) M_CACHE=$v ;;
      STOREHIT) M_STOREHIT=$v ;;
      PYRAMID) M_PYRAMID=$v ;;
      TILE) M_TILE=$v ;;
      OPEN2PAINT) M_OPEN2PAINT=$v ;;
      OPEN2DECODE) M_OPEN2DECODE=$v ;;
      OPEN2DONE) M_OPEN2DONE=$v ;;
      DECODE2PAINT) M_DECODE2PAINT=$v ;;
      MAIN2PAINT) M_MAIN2PAINT=$v ;;
      SHOWN2PAINT) M_SHOWN2PAINT=$v ;;
    esac
  done < <(extract_metrics "$1" "$2")
}

median()  { sort -n | awk '{a[NR]=$1} END{ if(NR==0){print "NA"; exit}
            if(NR%2){printf "%.1f", a[(NR+1)/2]} else {printf "%.1f", (a[NR/2]+a[NR/2+1])/2} }'; }
val_min() { sort -n | head -1; }
val_max() { sort -n | tail -1; }

CSV="$RUN_DIR/results.csv"
echo "scene,run,ext_ms,open2paint_ms,open2decode_ms,open2done_ms,main2paint_ms,cache,storehit,pyramid,tile,status" > "$CSV"
SCENE_SUMMARY="$RUN_DIR/summary.csv"
echo "scene,metric,n,median,min,max" > "$SCENE_SUMMARY"

declare -A SAMPLE_DIMS=(
  ["jpg_010_4608x3072_unsplash_50_Tyler_Wanlass.jpg"]="4608×3072"
  ["jpg_022_5616x3744_Caba_a_subterr_nea_en_la_regi_n_de_B.jpg"]="5616×3744"
  ["png_019_8192x4096_Saturn_Equirectangular_Texture_-_819.png"]="8192×4096"
  ["eso1242a.tif"]="40000×30131"
)
sample_dims() { echo "${SAMPLE_DIMS[$(basename "$1")]:-未知}"; }

# --- 单场景 N 次 -------------------------------------------------------------
# run_scene <场景> <目标流程 first|last> <需等几条首帧> <是否统计外部计时 0|1> <样本> [额外参数…]
run_scene() {
  local scene=$1 target=$2 want=$3 do_ext=$4 sample=$5
  shift 5
  local extra=("$@")
  local i n_ok=0 status ext painted a
  local -a ext_list=() op_list=()

  note "── $scene ｜ $(basename "$sample") $(sample_dims "$sample") $(file_size_mb "$sample") MiB ──"

  for (( i=1; i<=RUNS; i++ )); do
    local ini="$INI_DIR/$scene-$i.ini"
    local perflog="$RUN_DIR/$scene-$i.perf.log"
    status="ok"; painted=""; ext=""
    fresh_ini "$ini"

    local -a args=("$(winpath "$sample")")
    for a in "${extra[@]}"; do args+=("${a//\{SAMPLE\}/$(winpath "$sample")}"); done

    start_app "$ini" "$perflog" "$TILES" "${args[@]}"
    if wait_first_paint "$perflog" "$want" "$TIMEOUT_DEFAULT"; then
      painted=$PAINT_T
    else
      status="timeout"
    fi
    if [[ $do_ext == 1 && -n $painted ]]; then
      ext=$(awk -v a="$APP_T0" -v b="$painted" 'BEGIN{printf "%.1f", (b-a)/1000}')
    fi
    kill_app

    read_metrics "$perflog" "$target"
    [[ $status == "ok" && -z $M_OPEN2PAINT ]] && status="no-firstpaint"

    if [[ $status == "ok" ]]; then
      n_ok=$((n_ok+1))
      [[ -n $ext ]] && ext_list+=("$ext")
      op_list+=("$M_OPEN2PAINT")
    fi

    echo "$scene,$i,$ext,$M_OPEN2PAINT,$M_OPEN2DECODE,$M_OPEN2DONE,$M_MAIN2PAINT,$M_CACHE,$M_STOREHIT,$M_PYRAMID,$M_TILE,$status" >> "$CSV"
    printf '  #%d %-13s 外部=%-9s open→首帧=%-9s 解码=%-9s 缓存=%-4s 瓦片库=%s\n' \
      "$i" "$status" "${ext:--}" "${M_OPEN2PAINT:--}" "${M_OPEN2DECODE:--}" "$M_CACHE" "$M_STOREHIT"
  done

  _summarize "$scene" "ext_ms" "外部启动→首帧(ms)" "${ext_list[@]}"
  _summarize "$scene" "open2paint_ms" "open→首帧(ms)" "${op_list[@]}"
  note ""
}

_summarize() {
  local scene=$1 key=$2 label=$3
  shift 3
  local -a arr=("$@")
  (( ${#arr[@]} == 0 )) && return 0
  local med mn mx
  med=$(printf '%s\n' "${arr[@]}" | median)
  mn=$(printf '%s\n' "${arr[@]}" | val_min)
  mx=$(printf '%s\n' "${arr[@]}" | val_max)
  echo "$scene,$key,${#arr[@]},$med,$mn,$mx" >> "$SCENE_SUMMARY"
  note "  → $label 中位数 ${med}  (min ${mn} / max ${mx}, n=${#arr[@]})"
}

# 预热瓦片库（不计入统计）
warm_tile_store() {
  local sample=$1 ini="$INI_DIR/warm.ini" perflog="$RUN_DIR/warm.perf.log" t0
  note "── 预热瓦片库（不计入统计）｜ $(basename "$sample") $(sample_dims "$sample") $(file_size_mb "$sample") MiB ──"
  fresh_ini "$ini"
  t0=${EPOCHREALTIME/./}
  start_app "$ini" "$perflog" "$TILES" "$sample"
  if wait_first_paint "$perflog" 1 "$PREP_TIMEOUT"; then
    note "  首帧 $(awk -v a="$t0" -v b="$PAINT_T" 'BEGIN{printf "%.1f", (b-a)/1000}')ms，继续等后台建层静止…"
  else
    note "  预热阶段没等到首帧（超时 ${PREP_TIMEOUT}s）"
  fi
  if wait_settle "$perflog" "$PREP_IDLE" "$PREP_TIMEOUT"; then
    note "  建层静止：日志 $SETTLE_LINES 行，累计 $(awk -v a="$t0" -v b="${EPOCHREALTIME/./}" 'BEGIN{printf "%.1f", (b-a)/1000}')ms"
  else
    note "  建层等待超时，按当前瓦片库继续（重开数据可能偏冷）"
  fi
  kill_app
  note "  瓦片库体积 ≈ $(du -sm "$TILES" 2>/dev/null | awk '{print $1}') MiB"
  note ""
}

collect_machine() {
  powershell -NoProfile -Command '
    $cpu = Get-CimInstance Win32_Processor | Select-Object -First 1
    $cs  = Get-CimInstance Win32_ComputerSystem
    $os  = Get-CimInstance Win32_OperatingSystem
    "CPU|" + $cpu.Name.Trim() + "（" + $cpu.NumberOfCores + "C/" + $cpu.NumberOfLogicalProcessors + "T，最高 " + [math]::Round($cpu.MaxClockSpeed/1000,2) + " GHz）"
    "内存|" + [math]::Round($cs.TotalPhysicalMemory/1GB,1) + " GiB"
    "系统|" + $os.Caption + " build " + $os.BuildNumber
    (Get-CimInstance Win32_VideoController | Where-Object { $_.Name -notmatch "Basic|Remote|Mirror" } | Select-Object -First 2 |
      ForEach-Object { "显卡|" + $_.Name + " 驱动 " + $_.DriverVersion })
  ' 2>/dev/null | tr -d '\r'
}

# --- 主流程 -----------------------------------------------------------------
IFS=',' read -r -a SCENE_ARR <<< "$SCENES"
for sc in "${SCENE_ARR[@]}"; do
  case $sc in
    A)
      S=$(ls "$SAMPLE_DIR"/jpg/jpg_010_* 2>/dev/null | head -1)
      [[ -n $S ]] || die "缺 A 场景样本 jpg_010"
      run_scene "A-coldstart" first 1 1 "$S"
      ;;
    B)
      S1=$(ls "$SAMPLE_DIR"/jpg/jpg_010_* 2>/dev/null | head -1)
      S2=$(ls "$SAMPLE_DIR"/jpg/jpg_022_* 2>/dev/null | head -1)
      [[ -n $S1 && -n $S2 ]] || die "缺 B 场景样本 jpg_010 / jpg_022"
      # 首张建窗，第 2 张走 openpath:（与用户在窗口里再开一张是同一入口）
      run_scene "B-window" last 2 0 "$S1" "--smoke" "openpath:$(winpath "$S2")"
      ;;
    C8K)
      S=$(ls "$SAMPLE_DIR"/png/png_019_8192x4096_* 2>/dev/null | head -1)
      [[ -n $S ]] || die "缺 8K 样本 png_019"
      rm -rf "$TILES"; mkdir -p "$TILES"
      run_scene "C8K-cold" first 1 1 "$S"
      warm_tile_store "$S"
      run_scene "C8K-warm" first 1 1 "$S"
      ;;
    CHUGE)
      [[ -f $HUGE_TIF ]] || { note "跳过 CHUGE：找不到 $HUGE_TIF"; continue; }
      rm -rf "$TILES"; mkdir -p "$TILES"
      warm_tile_store "$HUGE_TIF"
      run_scene "CHUGE-warm" first 1 1 "$HUGE_TIF"
      ;;
    *) note "未知场景 $sc，跳过" ;;
  esac
done

rm -rf "$INI_DIR" 2>/dev/null

# --- 报告 -------------------------------------------------------------------
scene_sample_table() {
  local sc S S2
  for sc in "${SCENE_ARR[@]}"; do
    case $sc in
      A) S=$(ls "$SAMPLE_DIR"/jpg/jpg_010_* | head -1)
         echo "| A 冷启动→首图可见 | ${S##*/} | $(sample_dims "$S") | $(file_size_mb "$S") MiB | 每轮新进程 + 空 ini |" ;;
      B) S2=$(ls "$SAMPLE_DIR"/jpg/jpg_022_* | head -1)
         echo "| B 已有窗口收普通照片 | ${S2##*/} | $(sample_dims "$S2") | $(file_size_mb "$S2") MiB | 首张建窗后经 openpath: 再开 |" ;;
      C8K) S=$(ls "$SAMPLE_DIR"/png/png_019_8192x4096_* | head -1)
         echo "| C-8K 冷开（瓦片库空） | ${S##*/} | $(sample_dims "$S") | $(file_size_mb "$S") MiB | 首次建层 |"
         echo "| C-8K 重开（已缓存） | ${S##*/} | $(sample_dims "$S") | $(file_size_mb "$S") MiB | 瓦片库命中 |" ;;
      CHUGE) [[ -f $HUGE_TIF ]] || continue
         echo "| C-巨图 重开（已缓存） | ${HUGE_TIF##*/} | $(sample_dims "$HUGE_TIF") | $(file_size_mb "$HUGE_TIF") MiB | 预热后重开 |" ;;
    esac
  done
}

per_run_table() {
  { echo "| 场景 | 轮次 | 外部启动→首帧 | open→首帧 | open→解码 | open→show-done | 缓存 | 瓦片库命中 | 状态 |"
    echo "|---|---|---|---|---|---|---|---|---|"
    awk -F',' 'NR>1 { printf "| %s | %s | %s | %s | %s | %s | %s | %s | %s |\n",
      $1,$2,($3==""?"-":$3),($4==""?"-":$4),($5==""?"-":$5),($6==""?"-":$6),$8,$9,$12 }' "$CSV"
  }
}

summary_table() {
  { echo "| 场景 | 指标 | n | 中位数 (ms) | 最小 | 最大 |"
    echo "|---|---|---|---|---|---|"
    awk -F',' 'NR>1 { printf "| %s | %s | %s | %s | %s | %s |\n", $1,$2,$3,$4,$5,$6 }' "$SCENE_SUMMARY"
  }
}

emit_report() {
  echo "# SoleView 开图性能基线 · $STAMP"
  echo ""
  echo "- 可执行文件：\`$WIN_EXE\`"
  echo "- 基线提交：\`$GIT_HEAD\`（$GIT_BRANCH）"
  echo "- 采集时间：$(date '+%Y-%m-%d %H:%M:%S %z')"
  echo "- 每类次数：$RUNS（取中位数，附 min/max）"
  echo "- 原始数据：\`${RUN_DIR#$REPO_ROOT/}/results.csv\`、\`summary.csv\`、每轮 \`*.perf.log\`"
  echo ""
  echo "## 测试机"
  echo ""
  echo "| 项 | 值 |"
  echo "|---|---|"
  while IFS='|' read -r k v; do [[ -n ${k:-} ]] && echo "| $k | $v |"; done < <(collect_machine)
  echo ""
  echo "## 场景与样本"
  echo ""
  echo "| 场景 | 样本 | 像素 | 体积 | 说明 |"
  echo "|---|---|---|---|---|"
  scene_sample_table
  echo ""
  echo "## 每轮原始数据"
  echo ""
  per_run_table
  echo ""
  echo "## 中位数汇总"
  echo ""
  summary_table
}

emit_report
if [[ -n $REPORT ]]; then
  emit_report > "$REPORT"
  note "报告已写入: $REPORT"
fi
note "原始数据保留在: $RUN_DIR"