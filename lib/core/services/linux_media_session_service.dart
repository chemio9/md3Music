import 'package:flutter/foundation.dart';
import 'package:flutter_media_session/flutter_media_session.dart';

import '../platform_capabilities.dart';

/// Linux MPRIS 媒体会话适配（flutter_media_session）。
///
/// 桌面媒体键、系统媒体控制中心与蓝牙耳机按键都通过 MPRIS 进入：
/// - 出站：把 [MediaNotificationService.updateNotification] 的元数据与播放态
///   同步成 MPRIS Metadata / PlaybackStatus；
/// - 入站：把 Play/Pause/Next/Previous/Seek/LoopStatus/Shuffle 映射回
///   [MediaNotificationService] 已有的回调，与 Android/Windows 共用一套播放控制。
///
/// Windows 继续走 runner 的原生 SMTC，Android 走前台通知服务，本服务只在 Linux
/// 桌面激活。
class LinuxMediaSessionService {
  LinuxMediaSessionService._();

  static const String appId = 'com.md3music.md3music';
  static const String appName = 'MD3Music';

  static bool _activated = false;
  static PlaybackState? _lastPlaybackState;

  static Future<void> ensureInitialized({
    VoidCallback? onPlay,
    VoidCallback? onPause,
    VoidCallback? onNext,
    VoidCallback? onPrevious,
    VoidCallback? onStop,
    void Function(int milliseconds)? onSeekTo,
    VoidCallback? onToggleShuffle,
    VoidCallback? onToggleRepeat,
  }) async {
    if (!isLinuxDesktop) return;
    final session = FlutterMediaSession();
    if (!_activated) {
      _activated = true;
      try {
        await session.setAppId(appId, displayName: appName);
        await session.activate();
        await FlutterMediaSessionPlatform.instance.updateAvailableActions({
          MediaAction.play,
          MediaAction.pause,
          MediaAction.skipToNext,
          MediaAction.skipToPrevious,
          MediaAction.seekTo,
          MediaAction.shuffle,
          MediaAction.repeat,
        });
      } catch (error, stack) {
        _activated = false;
        debugPrint('[LinuxMediaSession] 初始化 MPRIS 失败: $error\n$stack');
        return;
      }
    }
    // MPRIS 的循环属性只有 None / Playlist / Track 三态，与 AppLoopMode 的
    // off / all / one 顺序一致；原生只回传「用户改了循环」，由这里切换一档。
    session.setActionHandler(
      onPlay: onPlay,
      onPause: onPause,
      onSkipToNext: onNext,
      onSkipToPrevious: onPrevious,
      onStop: onStop ?? onPause,
      onSeekTo: (position) => onSeekTo?.call(position.inMilliseconds),
      onShuffle: onToggleShuffle,
      onRepeat: onToggleRepeat,
    );
  }

  static Future<void> updateNotification({
    required String title,
    required String artist,
    String? artUrl,
    String? fallbackFilePath,
    required bool isPlaying,
    Duration position = Duration.zero,
    Duration duration = Duration.zero,
    String loopMode = 'off',
    bool shuffleEnabled = false,
    String album = '',
    double playbackRate = 1.0,
  }) async {
    if (!isLinuxDesktop || !_activated) return;
    final platform = FlutterMediaSessionPlatform.instance;
    try {
      await platform.updateMetadata(
        MediaMetadata(
          title: title.isEmpty ? null : title,
          artist: artist.isEmpty ? null : artist,
          album: album.isEmpty ? null : album,
          artworkUri: _mprisArtworkUri(artUrl, fallbackFilePath),
          duration: duration > Duration.zero ? duration : null,
        ),
      );
      final state = PlaybackState(
        status: isPlaying ? PlaybackStatus.playing : PlaybackStatus.paused,
        position: position,
        speed: playbackRate > 0 ? playbackRate : 1.0,
        repeatMode: _repeatMode(loopMode),
        shuffleModeEnabled: shuffleEnabled,
      );
      _lastPlaybackState = state;
      await platform.updatePlaybackState(state);
    } catch (error, stack) {
      debugPrint('[LinuxMediaSession] 更新 MPRIS 失败: $error\n$stack');
    }
  }

  /// 轻量位置推送；Linux 目前每 30s 走一次全量更新，保持与 Android 同节流。
  static Future<void> updatePosition({
    required Duration position,
    required bool isPlaying,
  }) async {
    if (!isLinuxDesktop || !_activated) return;
    final previous = _lastPlaybackState;
    if (previous == null) return;
    final state = PlaybackState(
      status: isPlaying ? PlaybackStatus.playing : PlaybackStatus.paused,
      position: position,
      speed: previous.speed,
      bufferedPosition: previous.bufferedPosition,
      repeatMode: previous.repeatMode,
      shuffleModeEnabled: previous.shuffleModeEnabled,
    );
    _lastPlaybackState = state;
    try {
      await FlutterMediaSessionPlatform.instance.updatePlaybackState(state);
    } catch (error, stack) {
      debugPrint('[LinuxMediaSession] 更新 MPRIS 位置失败: $error\n$stack');
    }
  }

  /// 停止播放后清空元数据并把 MPRIS 状态置为 Stopped，媒体键仍保持订阅。
  static Future<void> clear() async {
    if (!isLinuxDesktop || !_activated) return;
    _lastPlaybackState = null;
    final platform = FlutterMediaSessionPlatform.instance;
    try {
      await platform.updateMetadata(const MediaMetadata());
      await platform.updatePlaybackState(
        const PlaybackState(status: PlaybackStatus.idle),
      );
    } catch (error, stack) {
      debugPrint('[LinuxMediaSession] 清空 MPRIS 失败: $error\n$stack');
    }
  }

  static Future<void> deactivate() async {
    if (!isLinuxDesktop) return;
    final wasActivated = _activated;
    _activated = false;
    _lastPlaybackState = null;
    if (!wasActivated) return;
    try {
      await FlutterMediaSession().deactivate();
    } catch (error, stack) {
      debugPrint('[LinuxMediaSession] 停用 MPRIS 失败: $error\n$stack');
    }
  }

  static MediaRepeatMode _repeatMode(String loopMode) {
    return switch (loopMode) {
      'one' => MediaRepeatMode.one,
      'all' => MediaRepeatMode.all,
      _ => MediaRepeatMode.none,
    };
  }

  /// MPRIS `mpris:artUrl` 需要可解析的 URI；本地歌曲的 `local://` 指向音频文件
  /// 本身而不是封面，不能当作图片地址下发。
  static String? _mprisArtworkUri(String? artUrl, String? fallbackFilePath) {
    final value = artUrl?.trim();
    if (value != null && value.isNotEmpty) {
      final lower = value.toLowerCase();
      if (lower.startsWith('http://') ||
          lower.startsWith('https://') ||
          lower.startsWith('file://')) {
        return value;
      }
      if (value.startsWith('/')) {
        return Uri.file(value).toString();
      }
    }
    final fallback = fallbackFilePath?.trim();
    if (fallback != null && fallback.startsWith('/')) {
      // 音频文件不能直接作为封面；仅当它本身是图片时才保留。
      final lower = fallback.toLowerCase();
      if (lower.endsWith('.png') ||
          lower.endsWith('.jpg') ||
          lower.endsWith('.jpeg') ||
          lower.endsWith('.webp')) {
        return Uri.file(fallback).toString();
      }
    }
    return null;
  }
}
