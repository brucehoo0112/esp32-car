import 'dart:math' as math;
import 'dart:typed_data';
import 'package:material_ui/material_ui.dart';
import '../models/telemetry.dart';
import '../theme/hud_theme.dart';

class RadarStandbyView extends StatefulWidget {
  const RadarStandbyView({
    super.key,
    required this.frameNotifier,
    required this.connectionState,
  });

  final ValueNotifier<Uint8List?> frameNotifier;
  final CarConnectionState connectionState;

  @override
  State<RadarStandbyView> createState() => _RadarStandbyViewState();
}

class _RadarStandbyViewState extends State<RadarStandbyView>
    with TickerProviderStateMixin {
  late final AnimationController _sweepController;
  late final AnimationController _pulseController;

  @override
  void initState() {
    super.initState();
    _sweepController = AnimationController(
      vsync: this,
      duration: const Duration(milliseconds: 3600),
    )..repeat();
    _pulseController = AnimationController(
      vsync: this,
      duration: const Duration(milliseconds: 2400),
    )..repeat(reverse: true);
  }

  @override
  void dispose() {
    _sweepController.dispose();
    _pulseController.dispose();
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
              ColoredBox(
                color: HudTheme.bg,
                child: Image.memory(
                  frame,
                  fit: BoxFit.cover,
                  gaplessPlayback: true,
                ),
              ),
              const _CornerCrosshairs(),
            ],
          );
        }

        final subtitle = widget.connectionState == CarConnectionState.noWifiSubnet
            ? '请连接 WiFi · ESP32_S3_CAR'
            : 'NO VIDEO SIGNAL · 192.168.4.1:81';

        return Stack(
          fit: StackFit.expand,
          children: <Widget>[
            const CustomPaint(painter: _TacticalGridPainter()),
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
                        AnimatedBuilder(
                          animation: Listenable.merge(
                            <Listenable>[_sweepController, _pulseController],
                          ),
                          builder: (context, _) {
                            return CustomPaint(
                              size: Size.square(size),
                              painter: _RadarReticlePainter(
                                sweepAngle: _sweepController.value * 2 * math.pi,
                                pulseValue: _pulseController.value,
                              ),
                            );
                          },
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
                              blur: 14,
                              alpha: 0.14,
                            ),
                          ),
                          child: Column(
                            mainAxisSize: MainAxisSize.min,
                            children: <Widget>[
                              Row(
                                mainAxisSize: MainAxisSize.min,
                                children: <Widget>[
                                  FadeTransition(
                                    opacity: Tween<double>(begin: 0.35, end: 1.0)
                                        .animate(_pulseController),
                                    child: Container(
                                      width: 8,
                                      height: 8,
                                      decoration: BoxDecoration(
                                        color: HudTheme.cyan,
                                        shape: BoxShape.circle,
                                        boxShadow: HudTheme.glow(
                                          HudTheme.cyan,
                                          blur: 8,
                                          alpha: 0.9,
                                        ),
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
                              Text(
                                subtitle,
                                style: HudTheme.monoBase.copyWith(
                                  fontSize: 10.5,
                                  letterSpacing: 0.8,
                                  color: HudTheme.cyan.withValues(alpha: 0.72),
                                ),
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
      ).createShader(Rect.fromCircle(center: center, radius: size.longestSide * 0.55));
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

class _RadarReticlePainter extends CustomPainter {
  const _RadarReticlePainter({
    required this.sweepAngle,
    required this.pulseValue,
  });

  final double sweepAngle;
  final double pulseValue;

  @override
  void paint(Canvas canvas, Size size) {
    final center = size.center(Offset.zero);
    final radius = size.width / 2;

    // 旋转扫描扇区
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

    // 外圈呼吸环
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
  bool shouldRepaint(covariant _RadarReticlePainter oldDelegate) {
    return oldDelegate.sweepAngle != sweepAngle ||
        oldDelegate.pulseValue != pulseValue;
  }
}
