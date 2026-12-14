import 'dart:typed_data';
import 'package:flutter_test/flutter_test.dart';
import 'package:esp32_fpv_hud/models/telemetry.dart';
import 'package:esp32_fpv_hud/services/control_math.dart';
import 'package:esp32_fpv_hud/services/mjpeg_stream_service.dart';

void main() {
  group('ProtocolCodec', () {
    test('encodes control packet with clamping and mode flags', () {
      expect(
        ProtocolCodec.encodeCommand(
          throttle: 120,
          steering: -150,
          lightOn: true,
          driveMode: DriveMode.turbo,
        ),
        'C:100,-100,1,1\n',
      );
      expect(
        ProtocolCodec.encodeCommand(
          throttle: 0,
          steering: 25,
          lightOn: false,
          driveMode: DriveMode.eco,
        ),
        'C:0,25,0,0\n',
      );
    });

    test('parses telemetry packet and rejects malformed input', () {
      final ok = ProtocolCodec.parseTelemetry('T:7.84,-46\n');
      expect(ok, isNotNull);
      expect(ok!.batteryVoltage, closeTo(7.84, 0.001));
      expect(ok.rssi, -46);

      expect(ProtocolCodec.parseTelemetry('X:1,2'), isNull);
      expect(ProtocolCodec.parseTelemetry('T:abc,-40'), isNull);
    });
  });

  group('ControlMath & CenterHapticDetector', () {
    test('applyDeadzone zeroes within +-8 and preserves outside', () {
      expect(applyDeadzone(0), 0);
      expect(applyDeadzone(8), 0);
      expect(applyDeadzone(-8), 0);
      expect(applyDeadzone(9), 9);
      expect(applyDeadzone(-100), -100);
    });

    test('haptic detector uses hysteresis and prevents jitter multi-fire', () {
      final det = CenterHapticDetector();
      expect(det.update(0), isFalse);
      expect(det.update(5), isFalse); // 未离开 rearmThreshold(9)
      expect(det.update(0), isFalse);

      expect(det.update(15), isFalse); // 已武装
      expect(det.update(2), isTrue);   // 进入死区触发一次
      expect(det.update(-1), isFalse); // 死区内继续微动不再触发
      expect(det.update(-5), isFalse); // 未到 -9 不重武装

      expect(det.update(-12), isFalse); // 重新武装
      expect(det.update(12), isTrue);   // 快速跨过 0 点从负到正必触发一次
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
  });
}
