import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:esp32_fpv_hud/models/telemetry.dart';
import 'package:esp32_fpv_hud/screens/fpv_cockpit_screen.dart';
import 'package:esp32_fpv_hud/services/mjpeg_stream_service.dart';
import 'package:esp32_fpv_hud/services/udp_control_service.dart';

class _FakeUdpService extends UdpControlService {
  int stopCount = 0;

  @override
  Future<void> start() async {}

  @override
  Future<void> emergencyStop() async {
    stopCount++;
  }
}

class _FakeStreamService extends MjpegStreamService {
  @override
  void start() {}
}

void main() {
  testWidgets('FPV HUD renders radar standby, telemetry bar, and sliders',
      (WidgetTester tester) async {
    tester.view.physicalSize = const Size(844, 390);
    tester.view.devicePixelRatio = 1.0;
    addTearDown(tester.view.resetPhysicalSize);

    final udp = _FakeUdpService();
    final stream = _FakeStreamService();
    addTearDown(() {
      udp.dispose();
      stream.dispose();
    });

    await tester.pumpWidget(
      MaterialApp(
        home: FpvCockpitScreen(
          udpService: udp,
          streamService: stream,
        ),
      ),
    );
    await tester.pump();

    expect(find.text('等待图传信号'), findsOneWidget);
    expect(find.text('--.-V'), findsOneWidget);
    expect(find.text('车灯 OFF'), findsOneWidget);
    expect(find.text('50% 经济'), findsOneWidget);
    expect(find.text('100% 狂暴'), findsOneWidget);
    expect(find.text('急停 STOP'), findsOneWidget);
    expect(find.text('THR 0%'), findsOneWidget);
    expect(find.text('STR 0%'), findsOneWidget);

    await tester.tap(find.text('车灯 OFF'));
    await tester.pump();
    expect(find.text('车灯 ON'), findsOneWidget);
    expect(udp.lightOn, isTrue);

    await tester.tap(find.text('100% 狂暴'));
    await tester.pump();
    expect(udp.driveMode, DriveMode.turbo);

    await tester.tap(find.text('急停 STOP'));
    await tester.pump(const Duration(milliseconds: 350));
    expect(udp.stopCount, 1);
  });
}
