import 'dart:math' as math;
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../models/telemetry.dart';
import '../services/mjpeg_stream_service.dart';
import '../services/udp_control_service.dart';
import '../theme/hud_theme.dart';
import '../widgets/chamfer_panel.dart';
import '../widgets/mech_hud_bar.dart';
import '../widgets/radar_standby_view.dart';
import '../widgets/tactical_joystick_2d.dart';
import '../widgets/tactical_slider.dart';

class FpvCockpitScreen extends StatefulWidget {
  const FpvCockpitScreen({
    super.key,
    UdpControlService? udpService,
    MjpegStreamService? streamService,
  })  : _injectedUdpService = udpService,
        _injectedStreamService = streamService;

  final UdpControlService? _injectedUdpService;
  final MjpegStreamService? _injectedStreamService;

  @override
  State<FpvCockpitScreen> createState() => _FpvCockpitScreenState();
}

class _FpvCockpitScreenState extends State<FpvCockpitScreen>
    with WidgetsBindingObserver {
  late final UdpControlService _udp;
  late final MjpegStreamService _stream;
  late final bool _ownsServices;

  final TacticalJoystick2DController _omniCtrl = TacticalJoystick2DController();
  final TacticalSliderController _steeringCtrl = TacticalSliderController();

  bool _lightOn = false;
  DriveMode _driveMode = DriveMode.eco;
  OrbitMacro _activeOrbit = OrbitMacro.none;
  bool _isAppResumed = true;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _ownsServices = widget._injectedUdpService == null ||
        widget._injectedStreamService == null;
    _udp = widget._injectedUdpService ?? UdpControlService();
    _stream = widget._injectedStreamService ?? MjpegStreamService();

    _udp.telemetry.addListener(_syncLocalIpToStream);
    _udp.start();
    _stream.start();
  }

  void _syncLocalIpToStream() {
    _stream.updateLocalIp(_udp.telemetry.value.localWifiIp);
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.inactive ||
        state == AppLifecycleState.paused ||
        state == AppLifecycleState.detached) {
      if (_isAppResumed) {
        setState(() => _isAppResumed = false);
      }
      _stream.pause();
      _forceStop().then((_) {
        if (mounted && !_isAppResumed) {
          _udp.pause();
        }
      });
    } else if (state == AppLifecycleState.resumed) {
      if (!_isAppResumed) {
        setState(() => _isAppResumed = true);
      }
      SystemChrome.setEnabledSystemUIMode(SystemUiMode.immersiveSticky);
      _udp.resume();
      _stream.resume();
    }
  }

  Future<void> _forceStop() async {
    _omniCtrl.snapToZero();
    _steeringCtrl.snapToZero();
    if (_activeOrbit != OrbitMacro.none && mounted) {
      setState(() => _activeOrbit = OrbitMacro.none);
    }
    await _udp.emergencyStop();
  }

  void _handleFaultReset() {
    _omniCtrl.snapToZero();
    _steeringCtrl.snapToZero();
    if (_activeOrbit != OrbitMacro.none) {
      setState(() => _activeOrbit = OrbitMacro.none);
    }
    _udp.sendFaultReset();
  }

  void _setOrbit(OrbitMacro macro) {
    if (_activeOrbit == macro) return;
    if (macro != OrbitMacro.none) {
      HapticFeedback.selectionClick();
    }
    setState(() => _activeOrbit = macro);
    _udp.setOrbitMacro(macro);
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _udp.telemetry.removeListener(_syncLocalIpToStream);
    _omniCtrl.dispose();
    _steeringCtrl.dispose();
    if (_ownsServices) {
      _udp.dispose();
      _stream.dispose();
    }
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    final safe = MediaQuery.paddingOf(context);
    final leftPad = math.max(20.0, safe.left + 8.0);
    final rightPad = math.max(20.0, safe.right + 8.0);
    final topPad = math.max(14.0, safe.top + 6.0);
    final bottomPad = math.max(20.0, safe.bottom + 8.0);
    final isTurbo = _driveMode == DriveMode.turbo;
    final accent = isTurbo ? HudTheme.amber : HudTheme.cyan;

    return Scaffold(
      backgroundColor: HudTheme.bg,
      body: Stack(
        fit: StackFit.expand,
        children: <Widget>[
          RadarStandbyView(
            frameNotifier: _stream.currentFrame,
            telemetryNotifier: _udp.telemetry,
            active: _isAppResumed,
          ),
          Padding(
            padding: EdgeInsets.fromLTRB(leftPad, topPad, rightPad, bottomPad),
            child: Column(
              mainAxisAlignment: MainAxisAlignment.spaceBetween,
              children: <Widget>[
                RepaintBoundary(
                  child: ValueListenableBuilder<CarTelemetry>(
                    valueListenable: _udp.telemetry,
                    builder: (context, telemetry, _) {
                      return MechHudBar(
                        telemetry: telemetry,
                        lightOn: _lightOn,
                        driveMode: _driveMode,
                        onToggleLight: () {
                          setState(() => _lightOn = !_lightOn);
                          _udp.setLight(_lightOn);
                        },
                        onToggleDriveMode: () {
                          setState(() {
                            _driveMode =
                                isTurbo ? DriveMode.eco : DriveMode.turbo;
                          });
                          _udp.setDriveMode(_driveMode);
                        },
                        onEmergencyStop: _forceStop,
                        onFaultReset: _handleFaultReset,
                      );
                    },
                  ),
                ),
                Row(
                  crossAxisAlignment: CrossAxisAlignment.end,
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: <Widget>[
                    TacticalJoystick2D(
                      controller: _omniCtrl,
                      isTurbo: isTurbo,
                      onChanged: (thr, stf) =>
                          _udp.setControls(throttle: thr, strafe: stf),
                    ),
                    Column(
                      mainAxisSize: MainAxisSize.min,
                      crossAxisAlignment: CrossAxisAlignment.end,
                      children: <Widget>[
                        Row(
                          mainAxisSize: MainAxisSize.min,
                          children: <Widget>[
                            _OrbitHoldButton(
                              label: '↺ 左环绕',
                              active: _activeOrbit == OrbitMacro.left,
                              accent: accent,
                              onPressStart: () => _setOrbit(OrbitMacro.left),
                              onPressEnd: () {
                                if (_activeOrbit == OrbitMacro.left) {
                                  _setOrbit(OrbitMacro.none);
                                }
                              },
                            ),
                            const SizedBox(width: 10),
                            _OrbitHoldButton(
                              label: '右环绕 ↻',
                              active: _activeOrbit == OrbitMacro.right,
                              accent: accent,
                              onPressStart: () => _setOrbit(OrbitMacro.right),
                              onPressEnd: () {
                                if (_activeOrbit == OrbitMacro.right) {
                                  _setOrbit(OrbitMacro.none);
                                }
                              },
                            ),
                          ],
                        ),
                        const SizedBox(height: 10),
                        TacticalSlider(
                          axis: Axis.horizontal,
                          label: 'STEERING',
                          shortPrefix: 'STR',
                          controller: _steeringCtrl,
                          isTurbo: isTurbo,
                          hapticOnCenter: true,
                          onChanged: (v) => _udp.setControls(steering: v),
                        ),
                      ],
                    ),
                  ],
                ),
              ],
            ),
          ),
        ],
      ),
    );
  }
}

class _OrbitHoldButton extends StatefulWidget {
  const _OrbitHoldButton({
    required this.label,
    required this.active,
    required this.accent,
    required this.onPressStart,
    required this.onPressEnd,
  });

  final String label;
  final bool active;
  final Color accent;
  final VoidCallback onPressStart;
  final VoidCallback onPressEnd;

  @override
  State<_OrbitHoldButton> createState() => _OrbitHoldButtonState();
}

class _OrbitHoldButtonState extends State<_OrbitHoldButton> {
  int? _activePointer;

  @override
  Widget build(BuildContext context) {
    return Listener(
      behavior: HitTestBehavior.opaque,
      onPointerDown: (e) {
        if (_activePointer != null) return;
        _activePointer = e.pointer;
        widget.onPressStart();
      },
      onPointerUp: (e) {
        if (_activePointer == e.pointer) {
          _activePointer = null;
          widget.onPressEnd();
        }
      },
      onPointerCancel: (e) {
        if (_activePointer == e.pointer) {
          _activePointer = null;
          widget.onPressEnd();
        }
      },
      child: ChamferGlassPanel(
        padding: const EdgeInsets.symmetric(horizontal: 13, vertical: 8),
        cut: 8,
        backgroundColor: widget.active
            ? widget.accent.withValues(alpha: 0.28)
            : HudTheme.glassBg,
        borderColor: widget.active
            ? widget.accent
            : widget.accent.withValues(alpha: 0.34),
        glowColor: widget.accent,
        glowAlpha: widget.active ? 0.42 : 0.08,
        child: Text(
          widget.label,
          style: TextStyle(
            fontSize: 11.5,
            fontWeight: FontWeight.w800,
            letterSpacing: 0.8,
            color: widget.active ? Colors.white : widget.accent,
          ),
        ),
      ),
    );
  }
}
