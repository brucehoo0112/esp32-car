import 'dart:async';
import 'dart:math' as math;
import 'package:flutter/foundation.dart';
import 'package:material_ui/material_ui.dart';
import '../models/telemetry.dart';
import '../theme/hud_theme.dart';

class RadarStandbyView extends StatefulWidget {
  const RadarStandbyView({
    super.key,
    required this.frameNotifier,
    required this.telemetryNotifier,
    this.active = true,
  });

  final ValueListenable<Uint8List?> frameNotifier;
  final ValueListenable<CarTelemetry> telemetryNotifier;
  final bool active;

  @override
  State<RadarStandbyView> createState() => _RadarStandbyViewState();
}

class _RadarStandbyViewState extends State<RadarStandbyView> {
  static const Duration _frameInterval = Duration(milliseconds: 66); // ~15 fps
  static const int _sweepCycleTicks = 54; // ~3.6s / rev
  static const int _pulseCycleTicks = 36; // ~2.4s / half-cycle

  final ValueNotifier<int> _tick = ValueNotifier<int>(0);
  Timer? _timer;

  @override
  void initState() {
    super.initState();
    widget.frameNotifier.addListener(_syncTimerState);
    _syncTimerState();
  }

  @override
  void didUpdateWidget(covariant RadarStandbyView oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.frameNotifier != widget.frameNotifier) {
      oldWidget.frameNotifier.removeListener(_syncTimerState);
      widget.frameNotifier.addListener(_syncTimerState);
    }
    if (oldWidget.active != widget.active ||
        oldWidget.frameNotifier != widget.frameNotifier) {
      _syncTimerState();
    }
  }

  void _syncTimerState() {
    final shouldRun = widget.active && widget.frameNotifier.value == null;
    if (shouldRun && _timer == null) {
      _timer = Timer.periodic(_frameInterval, (_) {
        if (!mounted) return;
        _tick.value = _tick.value + 1;
      });
    } else if (!shouldRun && _timer != null) {
      _timer?.cancel();
      _timer = null;
    }
  }

  @override
  void dispose() {
    widget.frameNotifier.removeListener(_syncTimerState);
    _timer?.cancel();
    _timer = null;
    _tick.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return ValueListenableBuilder<Uint8List?>(
      valueListenable: widget.frameNotifier,
      builder: (context, frame, _) {
        if (frame != null) {
          return Stack(
            fit: StackFit.expand,
            children: <Widget>[
              RepaintBoundary(
                child: ColoredBox(
                  color: HudTheme.bg,
                  child: Image.memory(
                    frame,
                    fit: BoxFit.cover,
                    gaplessPlayback: true,
                  ),
                ),
              ),
              const _CornerCrosshairs(),
            ],
          );
        }

        return Stack(
          fit: StackFit.expand,
          children: <Widget>[
            const RepaintBoundary(
              child: CustomPaint(painter: _TacticalGridPainter()),
            ),
            const _CornerCrosshairs(),
            Center(
              child: LayoutBuilder(
                builder: (context, constraints) {
                  final size = math.min(264.0, constraints.maxHeight * 0.62);
                  return SizedBox(
                    width: size,
                    height: size,
                    child: Stack(
                      alignment: Alignment.center,
                      children: <Widget>[
                        RepaintBoundary(
                          child: CustomPaint(
                            size: Size.square(size),
                            painter: const _RadarStaticRingsPainter(),
                          ),
                        ),
                        RepaintBoundary(
                          child: ValueListenableBuilder<int>(
                            valueListenable: _tick,
                            builder: (context, tick, _) {
                              final sweepAngle =
                                  ((tick % _sweepCycleTicks) / _sweepCycleTicks) *
                                      2 *
                                      math.pi;
                              final phase =
                                  (tick % (_pulseCycleTicks * 2)) / _pulseCycleTicks;
                              final pulseValue =
                                  phase <= 1.0 ? phase : 2.0 - phase;
                              return CustomPaint(
                                size: Size.square(size),
                                painter: _RadarSweepPainter(
                                  sweepAngle: sweepAngle,
                                  pulseValue: pulseValue,
                                ),
                              );
                            },
                          ),
                        ),
                        Container(
                          padding: const EdgeInsets.symmetric(
                            horizontal: 16,
                            vertical: 9,
                          ),
                          decoration: BoxDecoration(
                            color: HudTheme.badgeBg,
                            borderRadius: BorderRadius.circular(8),
                            border: Border.all(
                              color: HudTheme.cyan.withValues(alpha: 0.35),
                            ),
                            boxShadow: HudTheme.glow(
                              HudTheme.cyan,
                              blur: 10,
                              alpha: 0.12,
                            ),
                          ),
                          child: Column(
                            mainAxisSize: MainAxisSize.min,
                            children: <Widget>[
                              Row(
                                mainAxisSize: MainAxisSize.min,
                                children: <Widget>[
                                  Container(
                                    width: 8,
                                    height: 8,
                                    decoration: BoxDecoration(
                                      color: HudTheme.cyan,
                                      shape: BoxShape.circle,
                                      boxShadow: HudTheme.glow(
                                        HudTheme.cyan,
                                        blur: 6,
                                        alpha: 0.85,
                                      ),
                                    ),
                                  ),
                                  const SizedBox(width: 7),
                                  const Text(
                                    '等待图传信号',
                                    style: TextStyle(
                                      color: HudTheme.cyan,
                                      fontSize: 15,
                                      fontWeight: FontWeight.w700,
                                      letterSpacing: 2.2,
                                    ),
                                  ),
                                ],
                              ),
                              const SizedBox(height: 3),
                              ValueListenableBuilder<CarTelemetry>(
                                valueListenable: widget.telemetryNotifier,
                                builder: (context, telemetry, _) {
                                  final subtitle = telemetry.connectionState ==
                                          CarConnectionState.noWifiSubnet
                                      ? '请连接 WiFi · ESP32_S3_CAR'
                                      : 'NO VIDEO SIGNAL · 192.168.4.1:81';
                                  return Text(
                                    subtitle,
                                    style: HudTheme.monoBase.copyWith(
                                      fontSize: 10.5,
                                      letterSpacing: 0.8,
                                      color:
                                          HudTheme.cyan.withValues(alpha: 0.72),
                                    ),
                                  );
                                },
                              ),
                            ],
                          ),
                        ),
                      ],
                    ),
                  );
                },
              ),
            ),
          ],
        );
      },
    );
  }
}

class _CornerCrosshairs extends StatelessWidget {
  const _CornerCrosshairs();

  @override
  Widget build(BuildContext context) {
    final borderSide = BorderSide(
      color: HudTheme.cyan.withValues(alpha: 0.4),
      width: 2,
    );
    return IgnorePointer(
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Stack(
          children: <Widget>[
            Align(
              alignment: Alignment.topLeft,
              child: Container(
                width: 26,
                height: 26,
                decoration: BoxDecoration(
                  border: Border(top: borderSide, left: borderSide),
                ),
              ),
            ),
            Align(
              alignment: Alignment.topRight,
              child: Container(
                width: 26,
                height: 26,
                decoration: BoxDecoration(
                  border: Border(top: borderSide, right: borderSide),
                ),
              ),
            ),
            Align(
              alignment: Alignment.bottomLeft,
              child: Container(
                width: 26,
                height: 26,
                decoration: BoxDecoration(
                  border: Border(bottom: borderSide, left: borderSide),
                ),
              ),
            ),
            Align(
              alignment: Alignment.bottomRight,
              child: Container(
                width: 26,
                height: 26,
                decoration: BoxDecoration(
                  border: Border(bottom: borderSide, right: borderSide),
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _TacticalGridPainter extends CustomPainter {
  const _TacticalGridPainter();

  @override
  void paint(Canvas canvas, Size size) {
    canvas.drawRect(
      Offset.zero & size,
      Paint()..color = HudTheme.bg,
    );

    final center = size.center(Offset.zero);
    final radialPaint = Paint()
      ..shader = RadialGradient(
        colors: <Color>[
          HudTheme.cyan.withValues(alpha: 0.08),
          Colors.transparent,
        ],
        radius: 0.65,
      ).createShader(
          Rect.fromCircle(center: center, radius: size.longestSide * 0.55));
    canvas.drawRect(Offset.zero & size, radialPaint);

    final gridPaint = Paint()
      ..color = HudTheme.cyan.withValues(alpha: 0.055)
      ..strokeWidth = 1;
    const step = 40.0;
    for (double x = 0; x < size.width; x += step) {
      canvas.drawLine(Offset(x, 0), Offset(x, size.height), gridPaint);
    }
    for (double y = 0; y < size.height; y += step) {
      canvas.drawLine(Offset(0, y), Offset(size.width, y), gridPaint);
    }
  }

  @override
  bool shouldRepaint(covariant _TacticalGridPainter oldDelegate) => false;
}

class _RadarStaticRingsPainter extends CustomPainter {
  const _RadarStaticRingsPainter();

  @override
  void paint(Canvas canvas, Size size) {
    final center = size.center(Offset.zero);
    final radius = size.width / 2;

    // 中圈虚线环
    final midRadius = radius * 0.77;
    final dashPaint = Paint()
      ..color = HudTheme.cyan.withValues(alpha: 0.28)
      ..style = PaintingStyle.stroke
      ..strokeWidth = 1.0;
    const segments = 36;
    const step = (math.pi * 2) / segments;
    for (int i = 0; i < segments; i += 2) {
      canvas.drawArc(
        Rect.fromCircle(center: center, radius: midRadius),
        i * step,
        step * 0.9,
        false,
        dashPaint,
      );
    }

    // 内圈实线环
    canvas.drawCircle(
      center,
      radius * 0.54,
      Paint()
        ..color = HudTheme.cyan.withValues(alpha: 0.36)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.0,
    );

    // 十字准星轴线
    final axisPaint = Paint()
      ..color = HudTheme.cyan.withValues(alpha: 0.22)
      ..strokeWidth = 1.0;
    canvas.drawLine(
      Offset(0, center.dy),
      Offset(size.width, center.dy),
      axisPaint,
    );
    canvas.drawLine(
      Offset(center.dx, 0),
      Offset(center.dx, size.height),
      axisPaint,
    );
  }

  @override
  bool shouldRepaint(covariant _RadarStaticRingsPainter oldDelegate) => false;
}

class _RadarSweepPainter extends CustomPainter {
  const _RadarSweepPainter({
    required this.sweepAngle,
    required this.pulseValue,
  });

  final double sweepAngle;
  final double pulseValue;

  @override
  void paint(Canvas canvas, Size size) {
    final center = size.center(Offset.zero);
    final radius = size.width / 2;

    final sweepRect = Rect.fromCircle(center: center, radius: radius);
    final sweepPaint = Paint()
      ..shader = SweepGradient(
        startAngle: 0,
        endAngle: math.pi * 2,
        colors: <Color>[
          HudTheme.cyan.withValues(alpha: 0.34),
          HudTheme.cyan.withValues(alpha: 0.0),
          Colors.transparent,
        ],
        stops: const <double>[0.0, 0.22, 1.0],
        transform: GradientRotation(sweepAngle),
      ).createShader(sweepRect);
    canvas.drawCircle(center, radius, sweepPaint);

    final outerScale = 1.0 + pulseValue * 0.02;
    final outerAlpha = 0.25 + pulseValue * 0.35;
    canvas.drawCircle(
      center,
      radius * outerScale,
      Paint()
        ..color = HudTheme.cyan.withValues(alpha: outerAlpha)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.1,
    );
  }

  @override
  bool shouldRepaint(covariant _RadarSweepPainter oldDelegate) {
    return oldDelegate.sweepAngle != sweepAngle ||
        oldDelegate.pulseValue != pulseValue;
  }
}
