import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'package:flutter/foundation.dart';
import '../models/telemetry.dart';
import 'control_math.dart';

class UdpControlService {
  static const Duration sendInterval = Duration(milliseconds: 30);
  static const Duration offlineTimeout = Duration(milliseconds: 500);
  static const Duration interfacePollInterval = Duration(seconds: 2);

  final ValueNotifier<CarTelemetry> telemetry =
      ValueNotifier<CarTelemetry>(const CarTelemetry());

  int _throttle = 0;
  int _steering = 0;
  bool _lightOn = false;
  DriveMode _driveMode = DriveMode.eco;

  RawDatagramSocket? _socket;
  InternetAddress? _boundLocalIp;
  Timer? _sendTimer;
  Timer? _ifaceTimer;
  bool _disposed = false;

  // 单在途帧 RTT 计时，严守 C:/T: 无序号协议格式
  int? _inFlightSentUs;
  int _lastSentUs = 0;
  int _lastRxMs = 0;
  double _smoothedLatencyMs = 0.0;

  int get throttle => _throttle;
  int get steering => _steering;
  bool get lightOn => _lightOn;
  DriveMode get driveMode => _driveMode;
  InternetAddress? get boundLocalIp => _boundLocalIp;

  Future<void> start() async {
    if (_disposed) return;
    await _refreshNetworkInterface();
    _ifaceTimer?.cancel();
    _ifaceTimer = Timer.periodic(interfacePollInterval, (_) {
      _refreshNetworkInterface();
    });
    _sendTimer?.cancel();
    _sendTimer = Timer.periodic(sendInterval, (_) {
      _tick();
    });
  }

  void setControls({int? throttle, int? steering}) {
    if (throttle != null) {
      _throttle = applyDeadzone(throttle);
    }
    if (steering != null) {
      _steering = applyDeadzone(steering);
    }
  }

  void setLight(bool on) {
    _lightOn = on;
  }

  void setDriveMode(DriveMode mode) {
    _driveMode = mode;
  }

  Future<void> emergencyStop() async {
    _throttle = 0;
    _steering = 0;
    // 突发 3 帧零油门，避免单包丢失导致 300ms 看门狗等待
    for (int i = 0; i < 3; i++) {
      _sendNow();
      if (i < 2) {
        await Future<void>.delayed(const Duration(milliseconds: 10));
      }
    }
  }

  Future<void> _refreshNetworkInterface() async {
    if (_disposed) return;
    InternetAddress? foundIp;
    try {
      final interfaces = await NetworkInterface.list(
        type: InternetAddressType.IPv4,
        includeLoopback: false,
      );
      for (final iface in interfaces) {
        for (final addr in iface.addresses) {
          if (addr.address.startsWith('192.168.4.')) {
            foundIp = addr;
            break;
          }
        }
        if (foundIp != null) break;
      }
    } catch (_) {
      // 忽略网络枚举瞬时异常
    }

    if (_disposed) return;

    if (foundIp == null) {
      if (_boundLocalIp != null ||
          telemetry.value.connectionState != CarConnectionState.noWifiSubnet) {
        _boundLocalIp = null;
        _closeSocket();
        telemetry.value = telemetry.value.copyWith(
          connectionState: CarConnectionState.noWifiSubnet,
          latencyMs: 0,
          rssi: 0,
          clearLocalWifiIp: true,
        );
      }
      return;
    }

    if (_socket == null || _boundLocalIp?.address != foundIp.address) {
      _boundLocalIp = foundIp;
      await _rebindSocket(foundIp);
      if (!_disposed) {
        telemetry.value = telemetry.value.copyWith(
          localWifiIp: foundIp.address,
          connectionState: CarConnectionState.connecting,
        );
      }
    }
  }

  Future<void> _rebindSocket(InternetAddress localIp) async {
    _closeSocket();
    try {
      final sock = await RawDatagramSocket.bind(localIp, 0);
      if (_disposed) {
        sock.close();
        return;
      }
      _socket = sock;
      sock.listen(
        (event) {
          if (event == RawSocketEvent.read) {
            _drainPackets(sock);
          }
        },
        onError: (_) {},
        cancelOnError: false,
      );
    } catch (_) {
      // iOS 本地网络权限未授权前可能抛异常，下一周期自动重试
    }
  }

  void _drainPackets(RawDatagramSocket sock) {
    Datagram? dg;
    while ((dg = sock.receive()) != null) {
      final text = utf8.decode(dg!.data, allowMalformed: true);
      final parsed = ProtocolCodec.parseTelemetry(text);
      if (parsed == null) continue;

      final nowMs = DateTime.now().millisecondsSinceEpoch;
      final nowUs = DateTime.now().microsecondsSinceEpoch;
      _lastRxMs = nowMs;

      final refUs = _inFlightSentUs ?? _lastSentUs;
      if (refUs > 0 && nowUs >= refUs) {
        final sampleMs = ((nowUs - refUs) / 1000.0).clamp(0.5, 999.0);
        _smoothedLatencyMs = _smoothedLatencyMs <= 0.1
            ? sampleMs
            : (_smoothedLatencyMs * 0.7 + sampleMs * 0.3);
      }
      _inFlightSentUs = null;

      telemetry.value = telemetry.value.copyWith(
        batteryVoltage: parsed.batteryVoltage,
        rssi: parsed.rssi,
        latencyMs: _smoothedLatencyMs.round(),
        connectionState: CarConnectionState.online,
      );
    }
  }

  void _tick() {
    if (_disposed) return;
    _sendNow();

    if (_boundLocalIp == null) return;
    final nowMs = DateTime.now().millisecondsSinceEpoch;
    if (_lastRxMs > 0 &&
        nowMs - _lastRxMs > offlineTimeout.inMilliseconds &&
        telemetry.value.connectionState == CarConnectionState.online) {
      telemetry.value = telemetry.value.copyWith(
        connectionState: CarConnectionState.connecting,
        latencyMs: 0,
      );
    }
  }

  void _sendNow() {
    final sock = _socket;
    if (sock == null) return;

    final payload = ProtocolCodec.encodeCommand(
      throttle: _throttle,
      steering: _steering,
      lightOn: _lightOn,
      driveMode: _driveMode,
    );
    final bytes = utf8.encode(payload);
    final nowUs = DateTime.now().microsecondsSinceEpoch;
    _lastSentUs = nowUs;
    _inFlightSentUs ??= nowUs;

    try {
      sock.send(
        bytes,
        InternetAddress(ProtocolCodec.targetIp),
        ProtocolCodec.udpPort,
      );
    } catch (_) {
      // iOS 弹出本地网络权限框前会抛 EHOSTUNREACH/EPERM，静默隔离等待授权
    }
  }

  void _closeSocket() {
    try {
      _socket?.close();
    } catch (_) {}
    _socket = null;
  }

  void dispose() {
    _disposed = true;
    _sendTimer?.cancel();
    _ifaceTimer?.cancel();
    _closeSocket();
    telemetry.dispose();
  }
}
