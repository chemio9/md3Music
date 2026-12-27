# Linux 桌面版

MD3Music 的 Linux 桌面版以 Wayland 为首要目标，同时可在 GTK 支持的 X11 会话下运行。当前分发形式是可移植 tar.gz，包内带有桌面入口和图标。

## 支持的功能

- 在线音乐、本地音乐库（通过 file_selector 选择目录，默认扫描用户音乐目录和下载目录，优先读取 `XDG_MUSIC_DIR`、`XDG_DOWNLOAD_DIR`）、播放与进度控制
- media_kit / mpv 音频与视频播放，通过 PipeWire 或 PulseAudio 输出
- MPRIS 媒体控制，支持播放、暂停、上一曲、下一曲、跳转、循环和随机
- StatusNotifierItem 系统托盘，支持显示窗口和退出
- 单实例运行，并通过 GtkApplication 转发文件打开请求
- 窗口最小化、最大化、全屏、关闭到托盘，以及完整退出流程
- 桌面歌词悬浮窗（Pango/Cairo 绘制，逐字进度与渐变）
- 使用 libsecret 保存账号凭据；图片通过保存对话框写入，分享卡片直接写入下载目录

## 运行环境

- x86_64 Linux
- Wayland 会话优先，X11 会话可运行但不是主要测试目标
- GTK 3、libsecret、libmpv 2、libepoxy，以及运行页面所需的 X11/Xi 库
- PipeWire 或 PulseAudio
- 可选：gtk-layer-shell 运行库。构建时找到 gtk-layer-shell 开发包会自动启用 layer-shell；运行 CI 产物时需要安装对应运行库
- 托盘需要支持 StatusNotifierItem 的面板。KDE Plasma 和多数面板默认支持；GNOME 需要启用 AppIndicator 扩展

Ubuntu 24.04 运行库示例：

```bash
sudo apt-get install libgtk-3-0t64 libsecret-1-0 libmpv2 mpv libepoxy0 \
  libx11-6 libxi6 libgtk-layer-shell0
```

其他发行版请安装对应包名的 GTK 3、libsecret、libmpv、libepoxy、X11/Xi 和 gtk-layer-shell 运行库。

## 构建与打包

需要 Flutter stable（仓库当前环境 3.50.1）、Rust stable（cargo ≥ 1.85），以及以下构建依赖。Ubuntu 24.04 示例：

```bash
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
  build-essential clang cmake ninja-build pkg-config \
  libgtk-3-dev liblzma-dev \
  libsecret-1-dev libmpv-dev mpv libepoxy-dev \
  libmimalloc-dev libx11-dev libxi-dev \
  libgtk-layer-shell-dev
```

不安装 `libgtk-layer-shell-dev` 也能构建，桌面歌词会自动使用普通置顶窗口降级方案。

在仓库根目录运行：

```bash
flutter pub get
./scripts/tasks/linux.sh
```

脚本会依次构建 `libkugou_server.so`、执行 `flutter build linux --release`、检查 bundle 中的必要文件和动态库依赖，最后生成：

- `build/linux/md3music-linux-<版本>.tar.gz`
- `build/linux/md3music-linux-<版本>.tar.gz.sha256`

可用选项：

- `--package-version=<版本>` 修改 tar 文件名中的版本号，默认读取 `pubspec.yaml`
- `--app-version=<版本>` 修改 `--dart-define=APP_VERSION`
- `--out-dir=<目录>` 修改输出目录
- `--package-only` 跳过构建，仅打包已有的 release bundle

## 运行与桌面集成

解压后进入目录运行：

```bash
tar -xzf md3music-linux-<版本>.tar.gz
cd md3music-linux-<版本>
./md3music
```

`lib/`、`data/` 和 `share/` 必须与 `md3music` 保持同一目录结构，不能只复制可执行文件。

要加入应用菜单并关联音频文件，可执行：

```bash
install -d ~/.local/opt/md3music ~/.local/bin
cp -a md3music-<版本>/. ~/.local/opt/md3music/
ln -sf ~/.local/opt/md3music/md3music ~/.local/bin/md3music
install -d ~/.local/share/applications ~/.local/share/icons/hicolor/512x512/apps
install -m644 ~/.local/opt/md3music/share/applications/com.md3music.md3music.desktop \
  ~/.local/share/applications/
install -m644 ~/.local/opt/md3music/share/icons/hicolor/512x512/apps/com.md3music.md3music.png \
  ~/.local/share/icons/hicolor/512x512/apps/
```

桌面入口使用 `Exec=md3music %U`，因此需要保证 `~/.local/bin` 在会话的 `PATH` 中。`%U` 和 `MimeType` 让文件管理器把常见音频文件交给 MD3Music 打开，单实例机制会把新文件转发给已运行的窗口。

## CI

`.github/workflows/build-linux.yml` 提供手动触发的 Linux 打包流程，运行在 `ubuntu-24.04`。流程会安装构建依赖、构建 Rust 与 Flutter、运行 `scripts/tasks/linux.sh`，并上传 `md3music-linux` artifact，包含 tar.gz 和 `.sha256`。该流程不创建 GitHub Release。

## Wayland 行为与限制

- Wayland 不允许客户端设置全局屏幕坐标，窗口位置由合成器管理。本版本不保存绝对坐标。
- 桌面歌词优先使用 `gtk-layer-shell` 锚定屏幕底部，窗口不接收输入，也不获取焦点。GNOME Wayland 不支持 `zwlr_layer_shell_v1`，此时降级为普通置顶工具窗口，置顶效果取决于合成器。
- GNOME 默认不显示 StatusNotifierItem 托盘图标，需要安装 AppIndicator 扩展。如果托盘不可用，请把设置中的“窗口关闭行为”改为“直接退出”，避免关闭窗口后应用隐藏且没有入口。
- MPRIS 会话以 `org.mpris.MediaPlayer2.com.md3music.md3music.instance<pid>` 注册。启动并播放后可以用 `playerctl -l` 检查是否被系统识别。
- 应用内更新只打开 GitHub Releases 页面，不执行自更新。需要新版本时请重新下载 tar.gz 或自行构建。
- 当前 tar.gz 依赖系统提供 GTK、libmpv、libsecret 等运行库，不是自带完整运行时的 AppImage 或 Flatpak。

## 暂不支持的功能

以下能力依赖 Android 或 Windows 原生实现，Linux 第一版不提供，设置页也会隐藏相关入口：系统音频回环采集与音乐频谱、听歌识曲、系统音效链与均衡器、蝰蛇母带、音量均衡、USB 独占输出、按设备选择输出、画中画、播放时保持屏幕常亮、Android 小组件、锁屏歌词、CarWith、震动反馈、桌面快捷方式、应用图标切换、歌词实况照片导出、3D 景深封面。
