import 'dart:typed_data';
import 'package:flutter_test/flutter_test.dart';
import 'package:esp32_fpv_hud/models/telemetry.dart';
import 'package:esp32_fpv_hud/services/control_math.dart';
import 'package:esp32_fpv_hud/services/mjpeg_stream_service.dart';
import 'package:esp32_fpv_hud/services/udp_control_service.dart';

void main() {
  group('ProtocolCodec', () {
    test('uses separate control IP and standalone camera stream IP', () {
      final stream = MjpegStreamService();
      addTearDown(stream.dispose);
      expect(ProtocolCodec.targetIp, '192.168.4.1');
      expect(ProtocolCodec.streamIp, '192.168.4.20');
      expect(ProtocolCodec.streamPort, 81);
      expect(stream.streamHost, ProtocolCodec.streamIp);
    });

    test('encodes 6-field mecanum command, emergency stop, and reset packet', () {
      expect(
        ProtocolCodec.encodeCommand(
          throttle: 120,
          steering: -150,
          lightOn: true,
          driveMode: DriveMode.turbo,
          strafe: -80,
          orbitMacro: OrbitMacro.left,
        ),
        'C:100,-100,1,1,-80,1\n',
      );
      expect(
        ProtocolCodec.encodeCommand(
          throttle: 0,
          steering: 25,
          lightOn: false,
          driveMode: DriveMode.eco,
        ),
        'C:0,25,0,0,0,0\n',
      );
      expect(ProtocolCodec.encodeEmergencyStop(), 'E\n');
      expect(ProtocolCodec.encodeReset(), 'R\n');
    });

    test('parses 2/3/4-field telemetry including fault 6, fault 7, and flags', () {
      final legacy = ProtocolCodec.parseTelemetry('T:11.84,-46\n');
      expect(legacy, isNotNull);
      expect(legacy!.batteryVoltage, closeTo(11.84, 0.001));
      expect(legacy.rssi, -46);
      expect(legacy.fault, MotorFaultCode.ok);
      expect(legacy.isBenchMode, isFalse);
      expect(legacy.isArmed, isFalse);

      final sensorOpen = ProtocolCodec.parseTelemetry('T:0.00,-48,6\n');
      expect(sensorOpen, isNotNull);
      expect(sensorOpen!.fault, MotorFaultCode.vbatSensorOrNoPower);

      final estopBench = ProtocolCodec.parseTelemetry('T:11.50,-52,7,3\n');
      expect(estopBench, isNotNull);
      expect(estopBench!.fault, MotorFaultCode.estopLocked);
      expect(estopBench.isBenchMode, isTrue);
      expect(estopBench.isArmed, isTrue);

      expect(ProtocolCodec.parseTelemetry('X:1,2'), isNull);
      expect(ProtocolCodec.parseTelemetry('T:abc,-40'), isNull);
    });
  });

  group('UdpControlService single-deadzone passthrough', () {
    test('passes raw control values without double deadzone clipping', () {
      final udp = UdpControlService();
      addTearDown(udp.dispose);
      udp.setControls(throttle: 15, strafe: -12, steering: 5);
      expect(udp.throttle, 15);
      expect(udp.strafe, -12);
      expect(udp.steering, 5);
    });
  });

  group('ControlMath & CenterHapticDetector', () {
    test('applyDeadzone zeroes within +-4 and smoothly remaps 5..100 to 1..100', () {
      expect(applyDeadzone(0), 0);
      expect(applyDeadzone(4), 0);
      expect(applyDeadzone(-4), 0);
      expect(applyDeadzone(5), 1);
      expect(applyDeadzone(-5), -1);
      expect(applyDeadzone(52), 50);
      expect(applyDeadzone(100), 100);
      expect(applyDeadzone(-100), -100);
    });

    test('haptic detector uses hysteresis and prevents jitter multi-fire', () {
      final det = CenterHapticDetector();
      expect(det.update(0), isFalse);
      expect(det.update(5), isFalse);
      expect(det.update(0), isFalse);
      expect(det.update(15), isFalse);
      expect(det.update(2), isTrue);
      expect(det.update(-1), isFalse);
      expect(det.update(-5), isFalse);
      expect(det.update(-12), isFalse);
      expect(det.update(12), isTrue);
    });
  });

  group('MjpegFrameParser', () {
    test('extracts complete JPEG frames across chunk boundaries', () {
      final parser = MjpegFrameParser();
      final frame1 = <int>[0xFF, 0xD8, 0x01, 0x02, 0xFF, 0xD9];
      final frame2 = <int>[0xFF, 0xD8, 0xAA, 0xBB, 0xCC, 0xFF, 0xD9];

      expect(parser.addBytes(<int>[0x00, 0x11, ...frame1.sublist(0, 3)]), isEmpty);
      final out1 = parser.addBytes(<int>[...frame1.sublist(3), ...frame2]);
      expect(out1.length, 2);
      expect(out1[0], Uint8List.fromList(frame1));
      expect(out1[1], Uint8List.fromList(frame2));
    });

    test('computes exponential retry backoff capped at 30s', () {
      expect(MjpegStreamService.computeRetryDelay(1), const Duration(seconds: 5));
      expect(MjpegStreamService.computeRetryDelay(2), const Duration(seconds: 10));
      expect(MjpegStreamService.computeRetryDelay(3), const Duration(seconds: 20));
      expect(MjpegStreamService.computeRetryDelay(4), const Duration(seconds: 30));
      expect(MjpegStreamService.computeRetryDelay(10), const Duration(seconds: 30));
    });
  });

  group('CarTelemetry value equality', () {
    test('compares all fields by value and matches hashCode', () {
      const a = CarTelemetry(
        batteryVoltage: 11.8,
        rssi: -45,
        latencyMs: 12,
        connectionState: CarConnectionState.online,
        localWifiIp: '192.168.4.2',
        fault: MotorFaultCode.ok,
        isBenchMode: false,
        isArmed: true,
      );
      final b = a.copyWith();
      final c = a.copyWith(latencyMs: 15);

      expect(a, equals(b));
      expect(a.hashCode, equals(b.hashCode));
      expect(a, isNot(equals(c)));
    });
  });
}
