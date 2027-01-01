#!/usr/bin/env bash

set -euo pipefail

RepoRoot="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
BundleDir="$RepoRoot/build/linux/x64/release/bundle"
RustBuildScript="$RepoRoot/kugou_api_server/rust/build_linux.sh"
OutDir="$RepoRoot/build/linux"
PackageVersion=""
AppVersion=""
PackageOnly=0

usage() {
  cat <<'EOF'
用法：./scripts/tasks/linux.sh [选项]

构建 Linux x64 桌面版并打包为可移植 tar.gz。

选项：
  --package-only           跳过 Rust 与 Flutter 构建，仅打包已有 release bundle
  --package-version=<版本> 覆盖 tar 文件名中的版本号（默认读 pubspec.yaml）
  --app-version=<版本>     覆盖 --dart-define=APP_VERSION（默认同打包版本）
  --out-dir=<目录>         产物输出目录（默认 build/linux）
  -h, --help               显示此帮助
EOF
}

for arg in "$@"; do
  case "$arg" in
    --package-only) PackageOnly=1 ;;
    --package-version=*) PackageVersion="${arg#*=}" ;;
    --app-version=*) AppVersion="${arg#*=}" ;;
    --out-dir=*) OutDir="${arg#*=}" ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "错误：未知参数 $arg" >&2
      usage >&2
      exit 1
      ;;
  esac
done

if [[ -z "$PackageVersion" ]]; then
  PackageVersion="$(
    sed -n 's/^version:[[:space:]]*\([^+]*\).*/\1/p' "$RepoRoot/pubspec.yaml" |
      head -n 1
  )"
fi
if [[ ! "$PackageVersion" =~ ^[0-9][0-9A-Za-z.+-]*$ ]]; then
  echo "错误：无效打包版本号：$PackageVersion" >&2
  exit 1
fi
if [[ -z "$AppVersion" ]]; then
  AppVersion="$PackageVersion"
fi
if [[ "$OutDir" != /* ]]; then
  OutDir="$RepoRoot/$OutDir"
fi

if [[ "$PackageOnly" -eq 0 ]]; then
  if ! command -v flutter >/dev/null 2>&1; then
    echo "错误：未找到 flutter" >&2
    exit 1
  fi
  if [[ ! -x "$RustBuildScript" ]]; then
    echo "错误：Rust 构建脚本不可执行：$RustBuildScript" >&2
    exit 1
  fi

  echo "==> 构建 libkugou_server.so"
  (cd "$RepoRoot/kugou_api_server/rust" && ./build_linux.sh)

  echo "==> 构建 Flutter Linux release"
  (cd "$RepoRoot" &&
    flutter build linux --release --dart-define=APP_VERSION="$AppVersion")
fi

if [[ ! -d "$BundleDir" ]]; then
  echo "错误：未找到 Linux release bundle：$BundleDir" >&2
  exit 1
fi

required_files=(
  md3music
  lib/libflutter_linux_gtk.so
  lib/libkugou_server.so
  lib/libmedia_kit_libs_linux_plugin.so
  lib/libmedia_kit_video_plugin.so
  lib/libflutter_media_session_plugin.so
  lib/libflutter_secure_storage_linux_plugin.so
  data/flutter_assets
  share/applications/com.md3music.md3music.desktop
  share/icons/hicolor/512x512/apps/com.md3music.md3music.png
)
missing_files=()
for relative_path in "${required_files[@]}"; do
  if [[ ! -e "$BundleDir/$relative_path" ]]; then
    missing_files+=("$relative_path")
  fi
done
if (( ${#missing_files[@]} > 0 )); then
  echo "错误：Linux bundle 缺少必要文件：" >&2
  printf '  - %s\n' "${missing_files[@]}" >&2
  exit 1
fi
if [[ ! -x "$BundleDir/md3music" ]]; then
  echo "错误：bundle 中的 md3music 不可执行" >&2
  exit 1
fi

if command -v ldd >/dev/null 2>&1; then
  for binary in "$BundleDir/md3music" "$BundleDir"/lib/*.so; do
    unresolved="$(ldd "$binary" 2>/dev/null | sed -n '/not found/p')"
    if [[ -n "$unresolved" ]]; then
      echo "错误：$binary 存在未解析的共享库依赖：" >&2
      echo "$unresolved" >&2
      exit 1
    fi
  done
fi

mkdir -p "$OutDir"
PackageName="md3music-linux-$PackageVersion"
Archive="$OutDir/$PackageName.tar.gz"
StageRoot="$(mktemp -d "${TMPDIR:-/tmp}/md3music-linux-package.XXXXXX")"
trap 'rm -rf "$StageRoot"' EXIT

StageDir="$StageRoot/$PackageName"
mkdir -p "$StageDir"
cp -a "$BundleDir/." "$StageDir/"

rm -f "$Archive" "$Archive.sha256"
tar -czf "$Archive" -C "$StageRoot" "$PackageName"
(cd "$OutDir" && sha256sum "$(basename "$Archive")" >"$(basename "$Archive").sha256")

echo "==> 打包完成"
echo "压缩包：$Archive"
echo "校验和：$Archive.sha256"
