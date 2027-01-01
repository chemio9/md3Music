#!/usr/bin/env bash
#
# 构建 Linux 桌面版 kugou_server（libkugou_server.so）。
#
# 产物（默认）：target/release/libkugou_server.so
# Flutter Linux 构建（linux/CMakeLists.txt）会自动把它打进 bundle/lib/。
#
# 前置要求：Rust 工具链（cargo / rustc，建议通过 https://rustup.rs 安装）。
#
# 用法：
#   ./build_linux.sh                # release 构建
#   ./build_linux.sh --debug        # debug 构建（target/debug/...）
#   ./build_linux.sh --out=<目录>   # 额外复制到指定目录
#
set -euo pipefail

cd "$(dirname "$0")"

BUILD_TYPE="release"
OUT_DIR=""

for arg in "$@"; do
  case "$arg" in
    --debug) BUILD_TYPE="debug" ;;
    --out=*) OUT_DIR="${arg#--out=}" ;;
    -h|--help)
      echo "用法：./build_linux.sh [--debug] [--out=<目录>]"
      exit 0 ;;
    *)
      echo "未知参数：$arg" >&2
      echo "用法：./build_linux.sh [--debug] [--out=<目录>]" >&2
      exit 1 ;;
  esac
done

if ! command -v cargo >/dev/null 2>&1; then
  echo "错误：未找到 cargo，请先安装 Rust 工具链（https://rustup.rs）。" >&2
  exit 1
fi

echo "==> 构建 Linux 桌面版 kugou_server（$BUILD_TYPE）"
if [ "$BUILD_TYPE" = "release" ]; then
  cargo build --release
else
  cargo build
fi

LIB="target/$BUILD_TYPE/libkugou_server.so"
if [ ! -f "$LIB" ]; then
  echo "错误：构建完成但未找到 $LIB" >&2
  exit 1
fi

echo "Built: $(pwd)/$LIB ($(stat -c%s "$LIB") bytes)"

if [ -n "$OUT_DIR" ]; then
  mkdir -p "$OUT_DIR"
  cp "$LIB" "$OUT_DIR/libkugou_server.so"
  echo "Copied to: $OUT_DIR/libkugou_server.so"
fi
