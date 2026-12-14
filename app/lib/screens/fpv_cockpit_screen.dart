import 'dart:math' as math;
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../models/telemetry.dart';
import '../services/mjpeg_stream_service.dart';
import '../services/udp_control_service.dart';
import '../theme/hud_theme.dart';
import '../widgets/mech_hud_bar.dart';
import '../widgets/radar_standby_view.dart';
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

  final TacticalSliderController _throttleCtrl = TacticalSliderController();
  final TacticalSliderController _steeringCtrl = TacticalSliderController();

  bool _lightOn = false;
  DriveMode _driveMode = DriveMode.eco;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _ownsServices =
        widget._injectedUdpService == null || widget._injectedStreamService == null;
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
      _forceStop();
    } else if (state == AppLifecycleState.resumed) {
      SystemChrome.setEnabledSystemUIMode(SystemUiMode.immersiveSticky);
    }
  }

  void _forceStop() {
    _throttleCtrl.snapToZero();
    _steeringCtrl.snapToZero();
    _udp.emergencyStop();
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _udp.telemetry.removeListener(_syncLocalIpToStream);
    _throttleCtrl.dispose();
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
    final bottomPad = math.max(24.0, safe.bottom + 8.0);

    return Scaffold(
      backgroundColor: HudTheme.bg,
      body: ValueListenableBuilder<CarTelemetry>(
        valueListenable: _udp.telemetry,
        builder: (context, telemetry, _) {
          return Stack(
            fit: StackFit.expand,
            children: <Widget>[
              // 底层全屏 MJPEG 图传 / 雷达待机背景
              RadarStandbyView(
                frameNotifier: _stream.currentFrame,
                connectionState: telemetry.connectionState,
              ),

              // 前景机甲 HUD 悬浮层
              Padding(
                padding: EdgeInsets.fromLTRB(leftPad, topPad, rightPad, bottomPad),
                child: Column(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: <Widget>[
                    MechHudBar(
                      telemetry: telemetry,
                      lightOn: _lightOn,
                      driveMode: _driveMode,
                      onToggleLight: () {
                        setState(() => _lightOn = !_lightOn);
                        _udp.setLight(_lightOn);
                      },
                      onToggleDriveMode: () {
                        setState(() {
                          _driveMode = _driveMode == DriveMode.eco
                              ? DriveMode.turbo
                              : DriveMode.eco;
                        });
                        _udp.setDriveMode(_driveMode);
                      },
                      onEmergencyStop: _forceStop,
                    ),

                    Row(
                      crossAxisAlignment: CrossAxisAlignment.end,
                      mainAxisAlignment: MainAxisAlignment.spaceBetween,
                      children: <Widget>[
                        TacticalSlider(
                          axis: Axis.vertical,
                          label: 'THROTTLE',
                          shortPrefix: 'THR',
                          controller: _throttleCtrl,
                          isTurbo: _driveMode == DriveMode.turbo,
                          onChanged: (v) => _udp.setControls(throttle: v),
                        ),
                        TacticalSlider(
                          axis: Axis.horizontal,
                          label: 'STEERING',
                          shortPrefix: 'STR',
                          controller: _steeringCtrl,
                          isTurbo: _driveMode == DriveMode.turbo,
                          hapticOnCenter: true,
                          onChanged: (v) => _udp.setControls(steering: v),
                        ),
                      ],
                    ),
                  ],
                ),
              ),
            ],
          );
        },
      ),
    );
  }
}
