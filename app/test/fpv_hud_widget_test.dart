import 'package:material_ui/material_ui.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:esp32_fpv_hud/models/telemetry.dart';
import 'package:esp32_fpv_hud/screens/fpv_cockpit_screen.dart';
import 'package:esp32_fpv_hud/services/mjpeg_stream_service.dart';
import 'package:esp32_fpv_hud/services/udp_control_service.dart';

class _FakeUdpService extends UdpControlService {
  int stopCount = 0;
  int resetCount = 0;

  @override
  Future<void> start() async {}

  @override
  Future<void> emergencyStop() async {
    stopCount++;
  }

  @override
  Future<void> sendFaultReset() async {
    resetCount++;
  }
}

class _FakeStreamService extends MjpegStreamService {
  @override
  void start() {}
}

void main() {
  testWidgets('FPV HUD renders 2D omni joystick, orbit buttons, BENCH badge, and fault/estop reset',
      (WidgetTester tester) async {
    tester.view.physicalSize = const Size(844, 390);
    tester.view.devicePixelRatio = 1.0;
    addTearDown(tester.view.resetPhysicalSize);
    addTearDown(tester.view.resetDevicePixelRatio);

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

    expect(find.byType(BackdropFilter), findsNothing);
    expect(find.text('等待图传信号'), findsOneWidget);
    expect(find.text('THR 0%  STF 0%'), findsOneWidget);
    expect(find.text('STR 0%'), findsOneWidget);
    expect(find.text('↺ 左环绕'), findsOneWidget);
    expect(find.text('右环绕 ↻'), findsOneWidget);
    expect(find.text('BENCH'), findsNothing);

    udp.telemetry.value = udp.telemetry.value.copyWith(
      connectionState: CarConnectionState.online,
      batteryVoltage: 11.8,
      fault: MotorFaultCode.stallFL,
      isBenchMode: true,
    );
    await tester.pump();

    expect(find.text('BENCH'), findsOneWidget);
    expect(find.text('左前轮故障锁止 · 点击复位'), findsOneWidget);
    await tester.tap(find.text('左前轮故障锁止 · 点击复位'));
    await tester.pump();
    expect(udp.resetCount, 1);

    udp.telemetry.value = udp.telemetry.value.copyWith(
      fault: MotorFaultCode.estopLocked,
    );
    await tester.pump();
    expect(find.text('急停已锁定 · 点击解除'), findsOneWidget);
    await tester.tap(find.text('急停已锁定 · 点击解除'));
    await tester.pump();
    expect(udp.resetCount, 2);

    await tester.tap(find.text('急停 STOP'));
    await tester.pump(const Duration(milliseconds: 350));
    expect(udp.stopCount, 1);
  });
}
