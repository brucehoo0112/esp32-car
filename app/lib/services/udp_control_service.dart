import 'dart:async';
import 'dart:convert';
import 'dart:io';
import 'package:flutter/foundation.dart';
import '../models/telemetry.dart';

class UdpControlService {
  static const Duration sendInterval = Duration(milliseconds: 30);
  static const Duration offlineTimeout = Duration(milliseconds: 500);
  static const Duration interfacePollInterval = Duration(seconds: 2);
  static const Duration uiNotifyInterval = Duration(milliseconds: 200);
  static final InternetAddress _targetAddress =
      InternetAddress(ProtocolCodec.targetIp);

  final ValueNotifier<CarTelemetry> telemetry =
      ValueNotifier<CarTelemetry>(const CarTelemetry());

  int _throttle = 0;
  int _strafe = 0;
  int _steering = 0;
  bool _lightOn = false;
  DriveMode _driveMode = DriveMode.eco;
  OrbitMacro _orbitMacro = OrbitMacro.none;

  RawDatagramSocket? _socket;
  InternetAddress? _boundLocalIp;
  Timer? _sendTimer;
  Timer? _ifaceTimer;
  bool _paused = false;
  bool _disposed = false;

  int? _inFlightSentUs;
  int _lastSentUs = 0;
  int _lastRxMs = 0;
  int _lastUiNotifyMs = 0;
  double _smoothedLatencyMs = 0.0;

  int get throttle => _throttle;
  int get strafe => _strafe;
  int get steering => _steering;
  bool get lightOn => _lightOn;
  DriveMode get driveMode => _driveMode;
  OrbitMacro get orbitMacro => _orbitMacro;
  InternetAddress? get boundLocalIp => _boundLocalIp;

  Future<void> start() async {
    if (_disposed) return;
    _paused = false;
    await _refreshNetworkInterface();
    if (_disposed || _paused) return;
    _ifaceTimer?.cancel();
    _ifaceTimer = Timer.periodic(interfacePollInterval, (_) {
      _refreshNetworkInterface();
    });
    _sendTimer?.cancel();
    _sendTimer = Timer.periodic(sendInterval, (_) {
      _tick();
    });
  }

  void pause() {
    if (_disposed || _paused) return;
    _paused = true;
    _sendTimer?.cancel();
    _sendTimer = null;
    _ifaceTimer?.cancel();
    _ifaceTimer = null;
  }

  Future<void> resume() async {
    if (_disposed || !_paused) return;
    await start();
  }

  /// 透传原始摇杆百分比 (-100..100)，避免与固件侧死区重映射叠加导致死区翻倍。
  void setControls({int? throttle, int? strafe, int? steering}) {
    if (throttle != null) {
      _throttle = throttle.clamp(-100, 100);
    }
    if (strafe != null) {
      _strafe = strafe.clamp(-100, 100);
    }
    if (steering != null) {
      _steering = steering.clamp(-100, 100);
    }
  }

  void setOrbitMacro(OrbitMacro macro) {
    _orbitMacro = macro;
  }

  void setLight(bool on) {
    _lightOn = on;
  }

  void setDriveMode(DriveMode mode) {
    _driveMode = mode;
  }

  Future<void> emergencyStop() async {
    _throttle = 0;
    _strafe = 0;
    _steering = 0;
    _orbitMacro = OrbitMacro.none;
    final payload = utf8.encode(ProtocolCodec.encodeEmergencyStop());
    for (int i = 0; i < 3; i++) {
      _sendRaw(payload);
      if (i < 2) {
        await Future<void>.delayed(const Duration(milliseconds: 10));
      }
    }
  }

  Future<void> sendFaultReset() async {
    _throttle = 0;
    _strafe = 0;
    _steering = 0;
    _orbitMacro = OrbitMacro.none;
    final payload = utf8.encode(ProtocolCodec.encodeReset());
    for (int i = 0; i < 3; i++) {
      _sendRaw(payload);
      if (i < 2) {
        await Future<void>.delayed(const Duration(milliseconds: 12));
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
    } catch (_) {}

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
          fault: MotorFaultCode.ok,
          isBenchMode: false,
          isArmed: false,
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
    } catch (_) {}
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

      final current = telemetry.value;
      final next = current.copyWith(
        batteryVoltage: parsed.batteryVoltage,
        rssi: parsed.rssi,
        latencyMs: _smoothedLatencyMs.round(),
        connectionState: CarConnectionState.online,
        fault: parsed.fault,
        isBenchMode: parsed.isBenchMode,
        isArmed: parsed.isArmed,
      );

      final criticalChanged = current.connectionState != next.connectionState ||
          current.fault != next.fault ||
          current.isBenchMode != next.isBenchMode ||
          current.isArmed != next.isArmed ||
          current.localWifiIp != next.localWifiIp;
      if (criticalChanged ||
          (nowMs - _lastUiNotifyMs >= uiNotifyInterval.inMilliseconds &&
              next != current)) {
        _lastUiNotifyMs = nowMs;
        telemetry.value = next;
      }
    }
  }

  void _tick() {
    if (_disposed || _paused) return;
    if (_socket == null || _boundLocalIp == null) return;
    _sendNow();

    final nowMs = DateTime.now().millisecondsSinceEpoch;
    if (_lastRxMs > 0 &&
        nowMs - _lastRxMs > offlineTimeout.inMilliseconds &&
        telemetry.value.connectionState == CarConnectionState.online) {
      _lastUiNotifyMs = nowMs;
      telemetry.value = telemetry.value.copyWith(
        connectionState: CarConnectionState.connecting,
        latencyMs: 0,
      );
    }
  }

  void _sendNow() {
    final payload = ProtocolCodec.encodeCommand(
      throttle: _throttle,
      steering: _steering,
      lightOn: _lightOn,
      driveMode: _driveMode,
      strafe: _strafe,
      orbitMacro: _orbitMacro,
    );
    final nowUs = DateTime.now().microsecondsSinceEpoch;
    _lastSentUs = nowUs;
    _inFlightSentUs ??= nowUs;
    _sendRaw(utf8.encode(payload));
  }

  void _sendRaw(List<int> bytes) {
    final sock = _socket;
    if (sock == null) return;
    try {
      sock.send(
        bytes,
        _targetAddress,
        ProtocolCodec.udpPort,
      );
    } catch (_) {}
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
