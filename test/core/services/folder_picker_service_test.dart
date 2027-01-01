import 'package:flutter/foundation.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:md3music/core/services/folder_picker_service.dart';

void main() {
  test('桌面端选择器不可用时返回 null 且不标记 SAF 不可用', () async {
    debugDefaultTargetPlatformOverride = TargetPlatform.linux;
    addTearDown(() => debugDefaultTargetPlatformOverride = null);

    final result = await FolderPickerService.pickFolder();
    expect(result, isNull);
    expect(FolderPickerService.safUnavailable, isFalse);
  });
}
