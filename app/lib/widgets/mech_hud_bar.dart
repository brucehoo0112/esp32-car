import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../models/telemetry.dart';
import '../theme/hud_theme.dart';
import 'chamfer_panel.dart';

class MechHudBar extends StatefulWidget {
  const MechHudBar({
    super.key,
    required this.telemetry,
    required this.lightOn,
    required this.driveMode,
    required this.onToggleLight,
    required this.onToggleDriveMode,
    required this.onEmergencyStop,
  });

  final CarTelemetry telemetry;
  final bool lightOn;
  final DriveMode driveMode;
  final VoidCallback onToggleLight;
  final VoidCallback onToggleDriveMode;
  final VoidCallback onEmergencyStop;

  @override
  State<MechHudBar> createState() => _MechHudBarState();
}

class _MechHudBarState extends State<MechHudBar> {
  bool _estopFlash = false;

  void _handleEstopTap() {
    HapticFeedback.heavyImpact();
    setState(() => _estopFlash = true);
    widget.onEmergencyStop();
    Future<void>.delayed(const Duration(milliseconds: 280), () {
      if (mounted) {
        setState(() => _estopFlash = false);
      }
    });
  }

  @override
  Widget build(BuildContext context) {
    final t = widget.telemetry;
    final isTurbo = widget.driveMode == DriveMode.turbo;

    final Color connColor;
    final String rssiText;
    switch (t.connectionState) {
      case CarConnectionState.online:
        connColor = HudTheme.cyan;
        rssiText = t.rssi != 0 ? '${t.rssi} dBm' : '已连接';
      case CarConnectionState.connecting:
        connColor = HudTheme.amber;
        rssiText = '握手中';
      case CarConnectionState.noWifiSubnet:
        connColor = HudTheme.crimson;
        rssiText = '未连热点';
    }

    final latencyText = t.isOnline ? '${t.latencyMs} ms' : '-- ms';

    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceBetween,
      children: <Widget>[
        // 左侧遥测切角玻璃条
        Flexible(
          child: FittedBox(
            fit: BoxFit.scaleDown,
            alignment: Alignment.centerLeft,
            child: ChamferGlassPanel(
              padding: const EdgeInsets.symmetric(horizontal: 11, vertical: 7),
              child: Row(
                mainAxisSize: MainAxisSize.min,
                children: <Widget>[
                  Container(
                    width: 8,
                    height: 8,
                    decoration: BoxDecoration(
                      color: connColor,
                      shape: BoxShape.circle,
                      boxShadow: HudTheme.glow(connColor, blur: 8, alpha: 0.9),
                    ),
                  ),
                  const SizedBox(width: 7),
                  Icon(Icons.wifi, size: 16, color: connColor),
                  const SizedBox(width: 5),
                  Text(
                    rssiText,
                    style: HudTheme.monoBase.copyWith(
                      fontSize: 11.5,
                      fontWeight: FontWeight.w600,
                      color: connColor,
                    ),
                  ),
                  _divider(),
                  Icon(
                    Icons.speed,
                    size: 15,
                    color: HudTheme.cyan.withValues(alpha: 0.8),
                  ),
                  const SizedBox(width: 4),
                  Text(
                    latencyText,
                    style: HudTheme.monoBase.copyWith(
                      fontSize: 11.5,
                      fontWeight: FontWeight.w600,
                      color: Colors.white,
                    ),
                  ),
                  _divider(),
                  const Icon(
                    Icons.battery_charging_full,
                    size: 15,
                    color: HudTheme.amber,
                  ),
                  const SizedBox(width: 3),
                  Text(
                    t.formattedVoltage,
                    style: HudTheme.monoBase.copyWith(
                      fontSize: 11.5,
                      fontWeight: FontWeight.w600,
                      color: HudTheme.amber,
                    ),
                  ),
                ],
              ),
            ),
          ),
        ),
        const SizedBox(width: 8),

        // 右侧动作与模式控制簇
        Flexible(
          child: FittedBox(
            fit: BoxFit.scaleDown,
            alignment: Alignment.centerRight,
            child: Row(
              mainAxisSize: MainAxisSize.min,
              children: <Widget>[
                // 车灯开关
                GestureDetector(
                  onTap: () {
                    HapticFeedback.selectionClick();
                    widget.onToggleLight();
                  },
                  child: ChamferGlassPanel(
                    padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 7),
                    backgroundColor: widget.lightOn
                        ? HudTheme.cyan.withValues(alpha: 0.22)
                        : HudTheme.glassBg,
                    borderColor: widget.lightOn
                        ? HudTheme.cyan
                        : HudTheme.cyan.withValues(alpha: 0.28),
                    glowAlpha: widget.lightOn ? 0.35 : 0.08,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Icon(
                          widget.lightOn
                              ? Icons.flashlight_on
                              : Icons.flashlight_off,
                          size: 15,
                          color: widget.lightOn
                              ? HudTheme.cyan
                              : HudTheme.cyan.withValues(alpha: 0.78),
                        ),
                        const SizedBox(width: 5),
                        Text(
                          widget.lightOn ? '车灯 ON' : '车灯 OFF',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w700,
                            letterSpacing: 0.6,
                            color: widget.lightOn
                                ? Colors.white
                                : HudTheme.cyan.withValues(alpha: 0.82),
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
                const SizedBox(width: 8),

                // 动力模式双态切换：50% 经济 / 100% 狂暴
                GestureDetector(
                  onTap: () {
                    HapticFeedback.mediumImpact();
                    widget.onToggleDriveMode();
                  },
                  child: ChamferGlassPanel(
                    padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 7),
                    backgroundColor: isTurbo
                        ? HudTheme.amber.withValues(alpha: 0.16)
                        : HudTheme.glassBg,
                    borderColor: isTurbo
                        ? HudTheme.amber.withValues(alpha: 0.85)
                        : HudTheme.cyan.withValues(alpha: 0.35),
                    glowColor: isTurbo ? HudTheme.amber : HudTheme.cyan,
                    glowAlpha: isTurbo ? 0.28 : 0.10,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Container(
                          width: 6,
                          height: 6,
                          decoration: BoxDecoration(
                            color: isTurbo ? HudTheme.amber : HudTheme.cyan,
                            shape: BoxShape.circle,
                          ),
                        ),
                        const SizedBox(width: 6),
                        Text(
                          '50% 经济',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w700,
                            letterSpacing: 0.4,
                            color: isTurbo
                                ? Colors.white.withValues(alpha: 0.42)
                                : HudTheme.cyan,
                          ),
                        ),
                        Padding(
                          padding: const EdgeInsets.symmetric(horizontal: 4),
                          child: Text(
                            '/',
                            style: TextStyle(
                              fontSize: 11.5,
                              color: HudTheme.cyan.withValues(alpha: 0.4),
                            ),
                          ),
                        ),
                        Text(
                          '100% 狂暴',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w700,
                            letterSpacing: 0.4,
                            color: isTurbo
                                ? HudTheme.amber
                                : Colors.white.withValues(alpha: 0.42),
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
                const SizedBox(width: 8),

                // 急停 STOP
                GestureDetector(
                  onTapDown: (_) => _handleEstopTap(),
                  child: ChamferGlassPanel(
                    padding: const EdgeInsets.symmetric(horizontal: 11, vertical: 7),
                    backgroundColor: _estopFlash
                        ? HudTheme.crimson
                        : HudTheme.crimson.withValues(alpha: 0.16),
                    borderColor: HudTheme.crimson.withValues(alpha: 0.9),
                    glowColor: HudTheme.crimson,
                    glowAlpha: _estopFlash ? 0.72 : 0.28,
                    child: Row(
                      mainAxisSize: MainAxisSize.min,
                      children: <Widget>[
                        Icon(
                          Icons.gpp_maybe,
                          size: 15,
                          color: _estopFlash ? HudTheme.bg : HudTheme.crimson,
                        ),
                        const SizedBox(width: 5),
                        Text(
                          '急停 STOP',
                          style: TextStyle(
                            fontSize: 11.5,
                            fontWeight: FontWeight.w800,
                            letterSpacing: 1.0,
                            color: _estopFlash ? HudTheme.bg : HudTheme.crimson,
                          ),
                        ),
                      ],
                    ),
                  ),
                ),
              ],
            ),
          ),
        ),
      ],
    );
  }

  Widget _divider() {
    return Container(
      width: 1,
      height: 15,
      margin: const EdgeInsets.symmetric(horizontal: 8),
      color: HudTheme.cyan.withValues(alpha: 0.25),
    );
  }
}
