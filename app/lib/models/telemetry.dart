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

enum OrbitMacro {
  none(0),
  left(1),
  right(2);

  const OrbitMacro(this.code);
  final int code;
}

enum MotorFaultCode {
  ok(0, 'OK'),
  stallFL(1, '左前轮故障锁止'),
  stallFR(2, '右前轮故障锁止'),
  stallRL(3, '左后轮故障锁止'),
  stallRR(4, '右后轮故障锁止'),
  lowVoltage(5, '3S 电池欠压锁死'),
  vbatSensorOrNoPower(6, '未接12V动力/采样断线'),
  estopLocked(7, '急停已锁定');

  const MotorFaultCode(this.code, this.label);
  final int code;
  final String label;

  static MotorFaultCode fromCode(int code) {
    for (final item in values) {
      if (item.code == code) return item;
    }
    return MotorFaultCode.ok;
  }
}

@immutable
class CarTelemetry {
  const CarTelemetry({
    this.batteryVoltage = 0.0,
    this.rssi = 0,
    this.latencyMs = 0,
    this.connectionState = CarConnectionState.noWifiSubnet,
    this.localWifiIp,
    this.fault = MotorFaultCode.ok,
    this.isBenchMode = false,
    this.isArmed = false,
  });

  final double batteryVoltage;
  final int rssi;
  final int latencyMs;
  final CarConnectionState connectionState;
  final String? localWifiIp;
  final MotorFaultCode fault;
  final bool isBenchMode;
  final bool isArmed;

  bool get isOnline => connectionState == CarConnectionState.online;
  bool get hasBatterySensor => batteryVoltage > 0.05;
  bool get hasFault => fault != MotorFaultCode.ok;
  bool get isEstopLocked => fault == MotorFaultCode.estopLocked;
  bool get isLowBatteryWarn =>
      batteryVoltage >= 6.5 && batteryVoltage < 10.8;

  String get formattedVoltage =>
      hasBatterySensor ? '${batteryVoltage.toStringAsFixed(2)}V' : '--.-V';

  CarTelemetry copyWith({
    double? batteryVoltage,
    int? rssi,
    int? latencyMs,
    CarConnectionState? connectionState,
    String? localWifiIp,
    bool clearLocalWifiIp = false,
    MotorFaultCode? fault,
    bool? isBenchMode,
    bool? isArmed,
  }) {
    return CarTelemetry(
      batteryVoltage: batteryVoltage ?? this.batteryVoltage,
      rssi: rssi ?? this.rssi,
      latencyMs: latencyMs ?? this.latencyMs,
      connectionState: connectionState ?? this.connectionState,
      localWifiIp: clearLocalWifiIp ? null : (localWifiIp ?? this.localWifiIp),
      fault: fault ?? this.fault,
      isBenchMode: isBenchMode ?? this.isBenchMode,
      isArmed: isArmed ?? this.isArmed,
    );
  }

  @override
  bool operator ==(Object other) {
    if (identical(this, other)) return true;
    return other is CarTelemetry &&
        other.batteryVoltage == batteryVoltage &&
        other.rssi == rssi &&
        other.latencyMs == latencyMs &&
        other.connectionState == connectionState &&
        other.localWifiIp == localWifiIp &&
        other.fault == fault &&
        other.isBenchMode == isBenchMode &&
        other.isArmed == isArmed;
  }

  @override
  int get hashCode => Object.hash(
        batteryVoltage,
        rssi,
        latencyMs,
        connectionState,
        localWifiIp,
        fault,
        isBenchMode,
        isArmed,
      );
}

@immutable
class ParsedTelemetryPacket {
  const ParsedTelemetryPacket({
    required this.batteryVoltage,
    required this.rssi,
    this.fault = MotorFaultCode.ok,
    this.isBenchMode = false,
    this.isArmed = false,
  });

  final double batteryVoltage;
  final int rssi;
  final MotorFaultCode fault;
  final bool isBenchMode;
  final bool isArmed;
}

class ProtocolCodec {
  static const String targetIp = '192.168.4.1';
  static const String streamIp = '192.168.4.20';
  static const int udpPort = 8888;
  static const int streamPort = 81;

  static String encodeCommand({
    required int throttle,
    required int steering,
    required bool lightOn,
    required DriveMode driveMode,
    int strafe = 0,
    OrbitMacro orbitMacro = OrbitMacro.none,
  }) {
    final t = throttle.clamp(-100, 100);
    final s = steering.clamp(-100, 100);
    final l = lightOn ? 1 : 0;
    final m = driveMode == DriveMode.turbo ? 1 : 0;
    final stf = strafe.clamp(-100, 100);
    final mac = orbitMacro.code;
    return 'C:$t,$s,$l,$m,$stf,$mac\n';
  }

  static String encodeEmergencyStop() => 'E\n';

  static String encodeReset() => 'R\n';

  static ParsedTelemetryPacket? parseTelemetry(String raw) {
    final trimmed = raw.trim();
    if (!trimmed.startsWith('T:')) return null;
    final parts = trimmed.substring(2).split(',');
    if (parts.length < 2) return null;
    final voltage = double.tryParse(parts[0].trim());
    final rssi = int.tryParse(parts[1].trim());
    if (voltage == null || rssi == null) return null;
    final faultCode =
        parts.length >= 3 ? (int.tryParse(parts[2].trim()) ?? 0) : 0;
    final flags =
        parts.length >= 4 ? (int.tryParse(parts[3].trim()) ?? 0) : 0;
    return ParsedTelemetryPacket(
      batteryVoltage: voltage,
      rssi: rssi,
      fault: MotorFaultCode.fromCode(faultCode),
      isBenchMode: (flags & 1) != 0,
      isArmed: (flags & 2) != 0,
    );
  }
}
