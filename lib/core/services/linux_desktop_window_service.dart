import 'dart:async';
import 'dart:io';

import 'package:flutter/foundation.dart';
import 'package:tray_manager/tray_manager.dart';
import 'package:window_manager/window_manager.dart';

import '../../data/repositories/settings_repository.dart';
import 'wallpaper_video.dart';

class LinuxDesktopWindowService {
  LinuxDesktopWindowService._();

  static final LinuxDesktopWindowService instance =
      LinuxDesktopWindowService._();

  Future<void> Function()? _onQuit;
  Future<void>? _initialization;
  Window? _window;
  bool _windowListenerAttached = false;
  final List<Object> _trayKeepAlive = <Object>[];
  bool _closeToTray = true;
  bool _quitRequested = false;

  final ValueNotifier<bool> fullscreen = ValueNotifier<bool>(false);

  Future<void> initialize({required Future<void> Function() onQuit}) {
    _onQuit = onQuit;
    return _initialization ??= _initialize();
  }

  Future<void> _initialize() async {
    try {
      _closeToTray = await SettingsRepository().getWindowsCloseToTrayEnabled();
    } catch (error) {
      debugPrint('[LinuxWindow] 读取关闭行为设置失败: $error');
    }
    final window = _currentWindow;
    if (window != null) {
      fullscreen.value = window.isFullScreen;
    }
    try {
      _createTray();
    } catch (error, stack) {
      debugPrint('[LinuxWindow] 创建托盘失败: $error\n$stack');
    }
  }

  Window? get _currentWindow {
    final existing = _window;
    if (existing != null) return existing;
    final window = WindowManager.instance.getCurrent();
    if (window == null) return null;
    _window = window;
    if (!_windowListenerAttached) {
      _windowListenerAttached = true;
      window.addListener(_onWindowEvent);
    }
    return window;
  }

  void setCloseToTray(bool enabled) {
    _closeToTray = enabled;
  }

  void startDrag() {
    _currentWindow?.startDragging();
  }

  void minimize() {
    _currentWindow?.minimize();
  }

  Future<bool?> isMaximized() async {
    return _currentWindow?.isMaximized;
  }

  Future<bool?> toggleMaximize() async {
    final window = _currentWindow;
    if (window == null) return null;
    if (window.isFullScreen) {
      window.isFullScreen = false;
      fullscreen.value = false;
      return window.isMaximized;
    }
    final next = !window.isMaximized;
    if (next) {
      window.maximize();
    } else {
      window.unmaximize();
    }
    return next;
  }

  void closeWindow() {
    _currentWindow?.close();
  }

  Future<bool?> setFullscreen(bool value) async {
    final window = _currentWindow;
    if (window == null) return null;
    window.isFullScreen = value;
    fullscreen.value = value;
    return value;
  }

  Future<bool?> toggleFullscreen() async {
    final window = _currentWindow;
    if (window == null) return null;
    return setFullscreen(!window.isFullScreen);
  }

  Future<bool?> syncFullscreen() async {
    final window = _currentWindow;
    if (window == null) return null;
    final value = window.isFullScreen;
    fullscreen.value = value;
    return value;
  }

  void showWindow() {
    final window = _currentWindow;
    if (window == null) return;
    window.show();
    window.focus();
    WallpaperVideo.setWindowVisible(true);
  }

  void hideWindow() {
    final window = _currentWindow;
    if (window == null) return;
    window.hide();
    WallpaperVideo.setWindowVisible(false);
  }

  void _onWindowEvent(WindowEvent event) {
    if (event is WindowCloseRequestedEvent) {
      event.request.cancel();
      if (_closeToTray) {
        hideWindow();
      } else {
        unawaited(_requestQuit());
      }
      return;
    }
    if (event is WindowEnteredFullScreenEvent) {
      fullscreen.value = true;
      return;
    }
    if (event is WindowExitedFullScreenEvent) {
      fullscreen.value = false;
      return;
    }
    if (event is WindowMinimizedEvent) {
      WallpaperVideo.setWindowVisible(false);
      return;
    }
    if (event is WindowRestoredEvent || event is WindowFocusedEvent) {
      WallpaperVideo.setWindowVisible(true);
    }
  }

  Future<void> _requestQuit() async {
    if (_quitRequested) return;
    final onQuit = _onQuit;
    if (onQuit == null) return;
    _quitRequested = true;
    try {
      await onQuit();
    } catch (error, stack) {
      debugPrint('[LinuxWindow] 退出失败: $error\n$stack');
    } finally {
      _quitRequested = false;
    }
  }

  void _createTray() {
    if (!TrayManager.instance.isSupported()) return;
    final trayIcon = TrayIcon.create();
    if (trayIcon == null) return;

    final icon = _loadTrayIcon();
    if (icon != null) trayIcon.icon = icon;
    trayIcon.setTooltip('MD3Music');

    final menu = Menu.create();
    if (menu != null) {
      final showItem = MenuItem.createWithLabelAndType(
        '显示窗口',
        MenuItemType.normal,
      );
      if (showItem != null) {
        showItem.addListener((event) {
          if (event is MenuItemClickedEvent) showWindow();
        });
        menu.addItem(showItem);
      }
      menu.addSeparator();
      final exitItem = MenuItem.createWithLabelAndType(
        '退出',
        MenuItemType.normal,
      );
      if (exitItem != null) {
        exitItem.addListener((event) {
          if (event is MenuItemClickedEvent) unawaited(_requestQuit());
        });
        menu.addItem(exitItem);
      }
      trayIcon.setContextMenu(menu);
      trayIcon.setContextMenuTrigger(ContextMenuTrigger.rightClicked);
      _trayKeepAlive.add(menu);
      if (showItem != null) _trayKeepAlive.add(showItem);
      if (exitItem != null) _trayKeepAlive.add(exitItem);
    }

    if (icon != null) _trayKeepAlive.add(icon);
    _trayKeepAlive.add(trayIcon);
    trayIcon.setVisible(true);
  }

  Image? _loadTrayIcon() {
    final executableDir = File(Platform.resolvedExecutable).parent.path;
    for (final path in <String>[
      '$executableDir/share/icons/hicolor/512x512/apps/com.md3music.md3music.png',
      '$executableDir/../share/icons/hicolor/512x512/apps/com.md3music.md3music.png',
    ]) {
      if (!File(path).existsSync()) continue;
      final image = Image.fromFile(path);
      if (image != null) return image;
    }
    return ImageAsset.fromAsset('assets/images/app_icon.webp');
  }
}
