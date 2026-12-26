import 'dart:io';

import 'package:just_audio_platform_interface/just_audio_platform_interface.dart';

import 'diagnostic_logger.dart';
import 'linux_media_session_service.dart';

/// Linux 桌面「真退出」收尾：停用 MPRIS、释放 media_kit 音频播放器后结束进程。
///
/// 调用前须已完成 `stopForAppExit`（停播/落盘）与 `KugouApiServer.stop()`。
Future<void> finishLinuxAppExit() async {
  try {
    await LinuxMediaSessionService.deactivate();
  } catch (error, stack) {
    DiagnosticLogger.instance.e('退出时停用 MPRIS 失败: $error\n$stack');
  }
  // just_audio_media_kit 是 Dart-only 插件，不会注册 Windows 那条
  // `com.ryanheise.just_audio.methods` 通道；直接走平台接口释放所有 mpv 播放器。
  try {
    await JustAudioPlatform.instance.disposeAllPlayers(
      DisposeAllPlayersRequest(),
    );
  } catch (error, stack) {
    DiagnosticLogger.instance.e('退出时释放 Linux 音频播放器失败: $error\n$stack');
  }
  exit(0);
}
