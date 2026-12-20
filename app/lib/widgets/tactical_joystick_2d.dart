import 'dart:math' as math;
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../services/control_math.dart';
import '../theme/hud_theme.dart';
import 'chamfer_panel.dart';

class TacticalJoystick2DController extends ChangeNotifier {
  int _throttle = 0;
  int _strafe = 0;
  int _resetEpoch = 0;

  int get throttle => _throttle;
  int get strafe => _strafe;
  int get resetEpoch => _resetEpoch;

  void setDirect(int throttle, int strafe) {
    final t = throttle.clamp(-100, 100);
    final s = strafe.clamp(-100, 100);
    if (_throttle != t || _strafe != s) {
      _throttle = t;
      _strafe = s;
      notifyListeners();
    }
  }

  void snapToZero() {
    _throttle = 0;
    _strafe = 0;
    _resetEpoch++;
    notifyListeners();
  }
}

class TacticalJoystick2D extends StatefulWidget {
  const TacticalJoystick2D({
    super.key,
    required this.controller,
    required this.onChanged,
    this.isTurbo = false,
    this.size = 166.0,
  });

  final TacticalJoystick2DController controller;
  final void Function(int throttle, int strafe) onChanged;
  final bool isTurbo;
  final double size;

  @override
  State<TacticalJoystick2D> createState() => _TacticalJoystick2DState();
}

class _TacticalJoystick2DState extends State<TacticalJoystick2D>
    with SingleTickerProviderStateMixin {
  late final AnimationController _returnCtrl;
  Animation<Offset>? _returnAnim;
  final CenterHapticDetector _xHaptic = CenterHapticDetector();
  final CenterHapticDetector _yHaptic = CenterHapticDetector();

  int? _activePointer;
  Offset _norm = Offset.zero; // dx: -1(左)..+1(右), dy: -1(后)..+1(前)
  int _lastResetEpoch = 0;

  @override
  void initState() {
    super.initState();
    _lastResetEpoch = widget.controller.resetEpoch;
    widget.controller.addListener(_onExternalReset);
    _returnCtrl = AnimationController(
      vsync: this,
      duration: const Duration(milliseconds: 120),
    )..addListener(() {
        final anim = _returnAnim;
        if (anim != null) {
          _applyNorm(anim.value, triggerHaptic: false);
        }
      });
  }

  @override
  void didUpdateWidget(covariant TacticalJoystick2D oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.controller != widget.controller) {
      oldWidget.controller.removeListener(_onExternalReset);
      widget.controller.addListener(_onExternalReset);
      _lastResetEpoch = widget.controller.resetEpoch;
    }
  }

  void _onExternalReset() {
    if (widget.controller.resetEpoch != _lastResetEpoch) {
      _lastResetEpoch = widget.controller.resetEpoch;
      _returnCtrl.stop();
      _activePointer = null;
      _xHaptic.reset();
      _yHaptic.reset();
      if (mounted) {
        setState(() => _norm = Offset.zero);
      }
      widget.onChanged(0, 0);
    }
  }

  @override
  void dispose() {
    widget.controller.removeListener(_onExternalReset);
    _returnCtrl.dispose();
    super.dispose();
  }

  void _applyNorm(Offset next, {required bool triggerHaptic}) {
    final strafePct = (next.dx * 100).round().clamp(-100, 100);
    final throttlePct = (next.dy * 100).round().clamp(-100, 100);

    if (triggerHaptic &&
        (_xHaptic.update(strafePct) || _yHaptic.update(throttlePct))) {
      HapticFeedback.lightImpact();
    }

    if (mounted) {
      setState(() => _norm = next);
    }
    widget.controller.setDirect(throttlePct, strafePct);
    widget.onChanged(throttlePct, strafePct);
  }

  void _updateFromLocalOffset(Offset localPos) {
    final center = Offset(widget.size / 2, widget.size / 2);
    final maxR = (widget.size / 2) - 26.0;
    final raw = localPos - center;
    final dist = raw.distance;
    final clamped =
        dist > maxR ? Offset(raw.dx / dist * maxR, raw.dy / dist * maxR) : raw;
    // 屏幕向上(dy<0)映射为正向油门(+1.0)
    _applyNorm(
      Offset(clamped.dx / maxR, -clamped.dy / maxR),
      triggerHaptic: true,
    );
  }

  void _startSpringReturn() {
    _activePointer = null;
    _xHaptic.reset();
    _yHaptic.reset();
    _returnAnim = Tween<Offset>(begin: _norm, end: Offset.zero).animate(
      CurvedAnimation(parent: _returnCtrl, curve: Curves.easeOutCubic),
    );
    _returnCtrl.forward(from: 0.0);
  }

  @override
  Widget build(BuildContext context) {
    final accent = widget.isTurbo ? HudTheme.amber : HudTheme.cyan;
    final thr = applyDeadzone((_norm.dy * 100).round());
    final stf = applyDeadzone((_norm.dx * 100).round());
    final thrText = 'THR ${thr > 0 ? '+' : ''}$thr%';
    final stfText = 'STF ${stf > 0 ? '+' : ''}$stf%';
    final maxR = (widget.size / 2) - 26.0;

    return RepaintBoundary(
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.start,
        children: <Widget>[
          ChamferGlassPanel(
            padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 5),
            cut: 7,
            borderColor: accent.withValues(alpha: 0.34),
            glowColor: accent,
            child: Row(
              mainAxisSize: MainAxisSize.min,
              children: <Widget>[
                Text(
                  'OMNI',
                  style: TextStyle(
                    fontSize: 9,
                    fontWeight: FontWeight.w700,
                    letterSpacing: 1.4,
                    color: accent.withValues(alpha: 0.65),
                  ),
                ),
                const SizedBox(width: 8),
                Text(
                  '$thrText  $stfText',
                  style: HudTheme.monoBase.copyWith(
                    fontSize: 11.5,
                    fontWeight: FontWeight.w700,
                    color: accent,
                  ),
                ),
              ],
            ),
          ),
          const SizedBox(height: 8),
          Listener(
            behavior: HitTestBehavior.opaque,
            onPointerDown: (e) {
              if (_activePointer != null) return;
              _returnCtrl.stop();
              _activePointer = e.pointer;
              _updateFromLocalOffset(e.localPosition);
            },
            onPointerMove: (e) {
              if (_activePointer == e.pointer) {
                _updateFromLocalOffset(e.localPosition);
              }
            },
            onPointerUp: (e) {
              if (_activePointer == e.pointer) _startSpringReturn();
            },
            onPointerCancel: (e) {
              if (_activePointer == e.pointer) _startSpringReturn();
            },
            child: SizedBox(
              width: widget.size,
              height: widget.size,
              child: Stack(
                alignment: Alignment.center,
                children: <Widget>[
                  CustomPaint(
                    size: Size.square(widget.size),
                    painter: _OmniPadPainter(accent: accent, norm: _norm),
                  ),
                  Transform.translate(
                    offset: Offset(_norm.dx * maxR, -_norm.dy * maxR),
                    child: Container(
                      width: 44,
                      height: 44,
                      decoration: BoxDecoration(
                        shape: BoxShape.circle,
                        color: accent.withValues(alpha: 0.90),
                        border: Border.all(color: Colors.white, width: 1.4),
                        boxShadow:
                            HudTheme.glow(accent, blur: 12, alpha: 0.65),
                      ),
                      alignment: Alignment.center,
                      child: Container(
                        width: 14,
                        height: 14,
                        decoration: BoxDecoration(
                          shape: BoxShape.circle,
                          border: Border.all(color: HudTheme.bg, width: 2.0),
                        ),
                      ),
                    ),
                  ),
                ],
              ),
            ),
          ),
        ],
      ),
    );
  }
}

class _OmniPadPainter extends CustomPainter {
  const _OmniPadPainter({required this.accent, required this.norm});

  final Color accent;
  final Offset norm;

  @override
  void paint(Canvas canvas, Size size) {
    final panelPath = buildChamferPath(size, 18);
    canvas.drawPath(panelPath, Paint()..color = HudTheme.glassBg);
    canvas.drawPath(
      panelPath,
      Paint()
        ..color = accent.withValues(alpha: 0.35)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.2,
    );

    final center = size.center(Offset.zero);
    final outerR = (size.width / 2) - 14;

    canvas.drawCircle(
      center,
      outerR,
      Paint()
        ..color = accent.withValues(alpha: 0.24)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.0,
    );
    canvas.drawCircle(
      center,
      outerR * 0.5,
      Paint()
        ..color = accent.withValues(alpha: 0.14)
        ..style = PaintingStyle.stroke
        ..strokeWidth = 1.0,
    );

    final axisPaint = Paint()
      ..color = accent.withValues(alpha: 0.22)
      ..strokeWidth = 1.0;
    canvas.drawLine(
      Offset(14, center.dy),
      Offset(size.width - 14, center.dy),
      axisPaint,
    );
    canvas.drawLine(
      Offset(center.dx, 14),
      Offset(center.dx, size.height - 14),
      axisPaint,
    );

    final diagPaint = Paint()
      ..color = accent.withValues(alpha: 0.10)
      ..strokeWidth = 1.0;
    final d = outerR * math.sqrt1_2;
    canvas.drawLine(center - Offset(d, d), center + Offset(d, d), diagPaint);
    canvas.drawLine(
      center + Offset(-d, d),
      center + Offset(d, -d),
      diagPaint,
    );

    if (norm.distance > 0.05) {
      final maxR = (size.width / 2) - 26.0;
      final tip = center + Offset(norm.dx * maxR, -norm.dy * maxR);
      canvas.drawLine(
        center,
        tip,
        Paint()
          ..color = accent.withValues(alpha: 0.65)
          ..strokeWidth = 2.0,
      );
    }
  }

  @override
  bool shouldRepaint(covariant _OmniPadPainter oldDelegate) {
    return oldDelegate.accent != accent || oldDelegate.norm != norm;
  }
}
