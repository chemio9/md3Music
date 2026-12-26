import 'dart:async';

import 'package:fluttertoast/fluttertoast.dart';

import '../platform_capabilities.dart';

/// 全局 Toast 提示工具（统一替代原 SnackBar 通知）。
///
/// 默认短时长（LENGTH_SHORT ≈ 2s），[long] 为 true 时使用长时长
/// （LENGTH_LONG ≈ 3.5s）。
///
/// **平台分流**：Android / iOS / Web 走 `fluttertoast` 原生 Toast（底部居中）；
/// Windows 无 fluttertoast 实现，改为 Flutter SnackBar——由
/// [DesktopSnackHost]（`core/widgets/desktop_snack_host.dart`）订阅
/// [desktopSnackMessages] 在页面顶部呈现，配色取主题 snackBarTheme。
void showToast(String msg, {bool long = false}) {
  if (_useDesktopSnack) {
    // 广播流写入是同步的；保持 showToast 的 void 签名与既有调用点一致。
    _desktopSnacks.add(DesktopSnackMessage(msg, long: long));
    return;
  }
  Fluttertoast.showToast(
    msg: msg,
    toastLength: long ? Toast.LENGTH_LONG : Toast.LENGTH_SHORT,
    gravity: ToastGravity.BOTTOM,
  );
}

/// Windows 端 SnackBar 消息（文案 + 时长档）。
class DesktopSnackMessage {
  const DesktopSnackMessage(this.text, {this.long = false});

  final String text;

  /// true 为长时长（≈3.5s），false 为短时长（≈2s）。
  final bool long;
}

/// Windows 端 SnackBar 消息流：仅 Windows 写入，[DesktopSnackHost] 消费。
///
/// 广播流不随宿主挂载/卸载而丢订阅；宿主未挂载时消息被静默丢弃
/// （与原生 Toast 在无窗口时的语义一致），挂载期间到达的消息全部可见。
final StreamController<DesktopSnackMessage> _desktopSnacks =
    StreamController<DesktopSnackMessage>.broadcast();

/// 订阅 Windows 端 SnackBar 消息（宿主与测试共用）。
Stream<DesktopSnackMessage> get desktopSnackMessages =>
    _desktopSnacks.stream;

/// 是否走桌面端 SnackBar（fluttertoast 无实现的平台）。
///
/// [isDesktopPlatform] 用 `defaultTargetPlatform` 口径：测试里默认 android、
/// 真机桌面才是 windows/linux，不会把宿主系统泄漏进测试。
bool get _useDesktopSnack => isDesktopPlatform;
