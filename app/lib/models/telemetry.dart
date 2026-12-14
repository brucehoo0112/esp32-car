import 'package:flutter/foundation.dart';

enum CarConnectionState {
  noWifiSubnet,
  connecting,
  online,
}

enum DriveMode {
  eco,
  turbo,
}

@immutable
class CarTelemetry {
  const CarTelemetry({
    this.batteryVoltage = 0.0,
    this.rssi = 0,
    this.latencyMs = 0,
    this.connectionState = CarConnectionState.noWifiSubnet,
    this.localWifiIp,
  });

  final double batteryVoltage;
  final int rssi;
  final int latencyMs;
  final CarConnectionState connectionState;
  final String? localWifiIp;

  bool get isOnline => connectionState == CarConnectionState.online;
  bool get hasBatterySensor => batteryVoltage > 0.05;

  String get formattedVoltage =>
      hasBatterySensor ? '${batteryVoltage.toStringAsFixed(2)}V' : '--.-V';

  CarTelemetry copyWith({
    double? batteryVoltage,
    int? rssi,
    int? latencyMs,
    CarConnectionState? connectionState,
    String? localWifiIp,
    bool clearLocalWifiIp = false,
  }) {
    return CarTelemetry(
      batteryVoltage: batteryVoltage ?? this.batteryVoltage,
      rssi: rssi ?? this.rssi,
      latencyMs: latencyMs ?? this.latencyMs,
      connectionState: connectionState ?? this.connectionState,
      localWifiIp: clearLocalWifiIp ? null : (localWifiIp ?? this.localWifiIp),
    );
  }
}

@immutable
class ParsedTelemetryPacket {
  const ParsedTelemetryPacket({
    required this.batteryVoltage,
    required this.rssi,
  });

  final double batteryVoltage;
  final int rssi;
}

class ProtocolCodec {
  static const String targetIp = '192.168.4.1';
  static const int udpPort = 8888;
  static const int streamPort = 81;

  static String encodeCommand({
    required int throttle,
    required int steering,
    required bool lightOn,
    required DriveMode driveMode,
  }) {
    final t = throttle.clamp(-100, 100);
    final s = steering.clamp(-100, 100);
    final l = lightOn ? 1 : 0;
    final m = driveMode == DriveMode.turbo ? 1 : 0;
    return 'C:$t,$s,$l,$m\n';
  }

  static ParsedTelemetryPacket? parseTelemetry(String raw) {
    final trimmed = raw.trim();
    if (!trimmed.startsWith('T:')) return null;
    final parts = trimmed.substring(2).split(',');
    if (parts.length < 2) return null;
    final voltage = double.tryParse(parts[0].trim());
    final rssi = int.tryParse(parts[1].trim());
    if (voltage == null || rssi == null) return null;
    return ParsedTelemetryPacket(batteryVoltage: voltage, rssi: rssi);
  }
}
