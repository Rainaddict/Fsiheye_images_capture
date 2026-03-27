#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$SCRIPT_DIR"
BIN="$PROJECT_ROOT/build/dual_cam_cap"
CONFIG="$PROJECT_ROOT/cfg/config.json"

if [[ $# -ge 1 ]]; then
    CONFIG="$1"
fi

if [[ ! -f "$CONFIG" ]]; then
    echo "[ERROR] 配置文件不存在: $CONFIG"
    echo "[INFO] 用法: $0 [配置文件路径]"
    exit 1
fi

if [[ ! -x "$BIN" ]]; then
    echo "[ERROR] 可执行程序不存在或不可执行: $BIN"
    echo "[INFO] 请先在项目根目录完成编译:"
    echo "       cmake -S . -B build -DCMAKE_BUILD_TYPE=Release"
    echo "       cmake --build build -j\$(nproc)"
    exit 1
fi

if ! command -v python3 >/dev/null 2>&1; then
    echo "[ERROR] 未找到 python3，无法解析 JSON 配置文件。"
    exit 1
fi

readarray -t MODE_INFO < <(python3 - "$CONFIG" <<'PY'
import json, sys
config_path = sys.argv[1]
with open(config_path, 'r', encoding='utf-8') as f:
    cfg = json.load(f)
mode = int(cfg.get('runtime', {}).get('mode', 2))
mode_name = {
    0: '预览模式（只显示，不保存）',
    1: '连续采图模式（自动连续保存 JPG）',
    2: '手动采图模式（按 Enter 保存一组 PNG）',
}.get(mode, '未知模式')
print(mode)
print(mode_name)
PY
)

CURRENT_MODE="${MODE_INFO[0]:-unknown}"
CURRENT_MODE_DESC="${MODE_INFO[1]:-未知模式}"

cat <<INFO
========================================
双目采图启动脚本
项目根目录: $PROJECT_ROOT
可执行程序: $BIN
配置文件  : $CONFIG
----------------------------------------
可用采图模式:
  0 -> 预览模式（只显示，不保存）
  1 -> 连续采图模式（自动连续保存 JPG）
  2 -> 手动采图模式（按 Enter 保存一组 PNG）
----------------------------------------
当前采图模式:
  mode = $CURRENT_MODE
  含义   = $CURRENT_MODE_DESC
----------------------------------------
如需修改采图模式:
  请编辑配置文件: $CONFIG
  修改字段路径 : runtime.mode

补充说明:
  mode = 1 时，图像保存为 JPG，质量参数在:
    capture.continuous_jpeg_quality
  mode = 2 时，图像保存为 PNG，压缩参数在:
    capture.manual_png_compression
========================================
INFO

exec "$BIN" "$CONFIG"
