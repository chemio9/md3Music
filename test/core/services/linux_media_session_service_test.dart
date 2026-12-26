import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter_media_session/flutter_media_session.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:md3music/core/services/linux_media_session_service.dart';

class _FakeMediaSessionPlatform extends FlutterMediaSessionPlatform {
  final StreamController<MediaAction> actions =
      StreamController<MediaAction>.broadcast();
  bool activated = false;
  String? appId;
  Set<MediaAction>? availableActions;
  final List<MediaMetadata> metadata = <MediaMetadata>[];
  final List<PlaybackState> playbackStates = <PlaybackState>[];

  @override
  Future<void> activate() async {
    activated = true;
  }

  @override
  Future<void> deactivate() async {
    activated = false;
  }

  @override
  Future<void> setAppId(
    String id, {
    String? displayName,
    String? iconPath,
  }) async {
    appId = id;
  }

  @override
  Future<void> updateAvailableActions(Set<MediaAction>? actions) async {
    availableActions = actions;
  }

  @override
  Future<void> updateMetadata(MediaMetadata metadata) async {
    this.metadata.add(metadata);
  }

  @override
  Future<void> updatePlaybackState(PlaybackState state) async {
    playbackStates.add(state);
  }

  @override
  Stream<MediaAction> get onMediaAction => actions.stream;
}

void main() {
  TestWidgetsFlutterBinding.ensureInitialized();

  late _FakeMediaSessionPlatform platform;
  late FlutterMediaSessionPlatform previousPlatform;

  setUp(() {
    previousPlatform = FlutterMediaSessionPlatform.instance;
    platform = _FakeMediaSessionPlatform();
    FlutterMediaSessionPlatform.instance = platform;
    debugDefaultTargetPlatformOverride = TargetPlatform.linux;
  });

  tearDown(() async {
    await LinuxMediaSessionService.deactivate();
    FlutterMediaSessionPlatform.instance = previousPlatform;
    debugDefaultTargetPlatformOverride = null;
    await platform.actions.close();
  });

  test('初始化后激活 MPRIS 并注册媒体动作回调', () async {
    final calls = <String>[];
    await LinuxMediaSessionService.ensureInitialized(
      onPlay: () => calls.add('play'),
      onPause: () => calls.add('pause'),
      onNext: () => calls.add('next'),
      onPrevious: () => calls.add('previous'),
      onSeekTo: (ms) => calls.add('seek:$ms'),
      onToggleShuffle: () => calls.add('shuffle'),
      onToggleRepeat: () => calls.add('repeat'),
    );

    expect(platform.activated, isTrue);
    expect(platform.appId, LinuxMediaSessionService.appId);
    expect(
      platform.availableActions,
      containsAll(<MediaAction>[
        MediaAction.play,
        MediaAction.pause,
        MediaAction.skipToNext,
        MediaAction.skipToPrevious,
        MediaAction.seekTo,
        MediaAction.shuffle,
        MediaAction.repeat,
      ]),
    );

    platform.actions
      ..add(MediaAction.play)
      ..add(MediaAction.pause)
      ..add(MediaAction.skipToNext)
      ..add(MediaAction.skipToPrevious)
      ..add(const MediaAction('seekTo', seekPosition: Duration(seconds: 42)))
      ..add(MediaAction.shuffle)
      ..add(MediaAction.repeat);
    await pumpEventQueue();

    expect(calls, <String>[
      'play',
      'pause',
      'next',
      'previous',
      'seek:42000',
      'shuffle',
      'repeat',
    ]);
  });

  test('元数据与播放态映射到 MPRIS 字段', () async {
    await LinuxMediaSessionService.ensureInitialized();
    await LinuxMediaSessionService.updateNotification(
      title: '晴天',
      artist: '周杰伦',
      album: '叶惠美',
      artUrl: 'https://example.com/cover.jpg',
      isPlaying: true,
      position: const Duration(seconds: 12),
      duration: const Duration(minutes: 4),
      loopMode: 'one',
      shuffleEnabled: true,
      playbackRate: 1.25,
    );

    final metadata = platform.metadata.single;
    expect(metadata.title, '晴天');
    expect(metadata.artist, '周杰伦');
    expect(metadata.album, '叶惠美');
    expect(metadata.artworkUri, 'https://example.com/cover.jpg');
    expect(metadata.duration, const Duration(minutes: 4));

    final state = platform.playbackStates.single;
    expect(state.status, PlaybackStatus.playing);
    expect(state.position, const Duration(seconds: 12));
    expect(state.speed, 1.25);
    expect(state.repeatMode, MediaRepeatMode.one);
    expect(state.shuffleModeEnabled, isTrue);
  });

  test('local:// 音频地址不作为 MPRIS 封面下发', () async {
    await LinuxMediaSessionService.ensureInitialized();
    await LinuxMediaSessionService.updateNotification(
      title: '本地歌曲',
      artist: '歌手',
      artUrl: 'local:///music/song.mp3',
      fallbackFilePath: '/music/song.mp3',
      isPlaying: false,
    );

    expect(platform.metadata.single.artworkUri, isNull);
    expect(platform.playbackStates.single.status, PlaybackStatus.paused);
  });

  test('停止播放后清空元数据并置为 idle', () async {
    await LinuxMediaSessionService.ensureInitialized();
    await LinuxMediaSessionService.clear();

    expect(platform.metadata.single.title, isNull);
    expect(platform.playbackStates.single.status, PlaybackStatus.idle);
  });
}
