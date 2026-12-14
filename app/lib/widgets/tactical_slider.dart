import 'dart:ui';
import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import '../services/control_math.dart';
import '../theme/hud_theme.dart';
import 'chamfer_panel.dart';

class TacticalSliderController extends ChangeNotifier {
  int _value = 0;
  int get value => _value;

  int _resetEpoch = 0;
  int get resetEpoch => _resetEpoch;

  void setDirect(int v) {
    final clamped = v.clamp(-100, 100);
    if (_value != clamped) {
      _value = clamped;
      notifyListeners();
    }
  }

  void snapToZero() {
    _value = 0;
    _resetEpoch++;
    notifyListeners();
  }
}

class TacticalSlider extends StatefulWidget {
  const TacticalSlider({
    super.key,
    required this.axis,
    required this.label,
    required this.shortPrefix,
    required this.controller,
    required this.onChanged,
    this.isTurbo = false,
    this.hapticOnCenter = false,
  });

  final Axis axis;
  final String label;
  final String shortPrefix;
  final TacticalSliderController controller;
  final ValueChanged<int> onChanged;
  final bool isTurbo;
  final bool hapticOnCenter;

  @override
  State<TacticalSlider> createState() => _TacticalSliderState();
}

class _TacticalSliderState extends State<TacticalSlider>
    with SingleTickerProviderStateMixin {
  late final AnimationController _returnCtrl;
  Animation<double>? _returnAnim;
  final CenterHapticDetector _hapticDetector = CenterHapticDetector();

  int? _activePointer;
  double _norm = 0.0; // -1.0 .. 1.0
  int _lastResetEpoch = 0;

  @override
  void initState() {
    super.initState();
    _lastResetEpoch = widget.controller.resetEpoch;
    widget.controller.addListener(_onExternalControllerChanged);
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
  void didUpdateWidget(covariant TacticalSlider oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (oldWidget.controller != widget.controller) {
      oldWidget.controller.removeListener(_onExternalControllerChanged);
      widget.controller.addListener(_onExternalControllerChanged);
      _lastResetEpoch = widget.controller.resetEpoch;
    }
  }

  void _onExternalControllerChanged() {
    if (widget.controller.resetEpoch != _lastResetEpoch) {
      _lastResetEpoch = widget.controller.resetEpoch;
      _returnCtrl.stop();
      _activePointer = null;
      _hapticDetector.reset();
      if (mounted) {
        setState(() => _norm = 0.0);
      }
      widget.onChanged(0);
    }
  }

  @override
  void dispose() {
    widget.controller.removeListener(_onExternalControllerChanged);
    _returnCtrl.dispose();
    super.dispose();
  }

  void _applyNorm(double nextNorm, {required bool triggerHaptic}) {
    final clamped = nextNorm.clamp(-1.0, 1.0);
    final pct = (clamped * 100).round();
    if (triggerHaptic && widget.hapticOnCenter && _hapticDetector.update(pct)) {
      HapticFeedback.lightImpact();
    }
    if (mounted) {
      setState(() => _norm = clamped);
    }
    widget.controller.setDirect(pct);
    widget.onChanged(pct);
  }

  void _updateFromLocalOffset(Offset localPos, Size boxSize) {
    const edgePad = 14.0;
    if (widget.axis == Axis.vertical) {
      final usable = (boxSize.height - edgePad * 2).clamp(1.0, double.infinity);
      final ratio = ((localPos.dy - edgePad) / usable).clamp(0.0, 1.0);
      // 顶部为 +1.0，底部为 -1.0
      _applyNorm(1.0 - ratio * 2.0, triggerHaptic: true);
    } else {
      final usable = (boxSize.width - edgePad * 2).clamp(1.0, double.infinity);
      final ratio = ((localPos.dx - edgePad) / usable).clamp(0.0, 1.0);
      // 左侧为 -1.0，右侧为 +1.0
      _applyNorm(ratio * 2.0 - 1.0, triggerHaptic: true);
    }
  }

  void _startSpringReturn() {
    _activePointer = null;
    _hapticDetector.reset();
    _returnAnim = Tween<double>(begin: _norm, end: 0.0).animate(
      CurvedAnimation(parent: _returnCtrl, curve: Curves.easeOutCubic),
    );
    _returnCtrl.forward(from: 0.0);
  }

  @override
  Widget build(BuildContext context) {
    final accent = widget.isTurbo ? HudTheme.amber : HudTheme.cyan;
    final pct = (_norm * 100).round();
    final signStr = pct > 0 ? '+' : '';
    final readout = '${widget.shortPrefix} $signStr$pct%';

    final readoutBadge = ChamferGlassPanel(
      padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 6),
      cut: 8,
      borderColor: accent.withValues(alpha: 0.34),
      glowColor: accent,
      child: widget.axis == Axis.vertical
          ? Column(
              mainAxisSize: MainAxisSize.min,
              crossAxisAlignment: CrossAxisAlignment.start,
              children: <Widget>[
                Text(
                  widget.label,
                  style: TextStyle(
                    fontSize: 9,
                    fontWeight: FontWeight.w700,
                    letterSpacing: 1.5,
                    color: accent.withValues(alpha: 0.65),
                  ),
                ),
                Text(
                  readout,
                  style: HudTheme.monoBase.copyWith(
                    fontSize: 12,
                    fontWeight: FontWeight.w700,
                    color: accent,
                  ),
                ),
              ],
            )
          : Row(
              mainAxisSize: MainAxisSize.min,
              children: <Widget>[
                Text(
                  widget.label,
                  style: TextStyle(
                    fontSize: 9,
                    fontWeight: FontWeight.w700,
                    letterSpacing: 1.5,
                    color: accent.withValues(alpha: 0.65),
                  ),
                ),
                const SizedBox(width: 8),
                Text(
                  readout,
                  style: HudTheme.monoBase.copyWith(
                    fontSize: 12,
                    fontWeight: FontWeight.w700,
                    color: accent,
                  ),
                ),
              ],
            ),
    );

    if (widget.axis == Axis.vertical) {
      return Row(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.center,
        children: <Widget>[
          _buildTrack(const Size(64, 206), accent),
          const SizedBox(width: 10),
          readoutBadge,
        ],
      );
    }

    return Column(
      mainAxisSize: MainAxisSize.min,
      crossAxisAlignment: CrossAxisAlignment.end,
      children: <Widget>[
        readoutBadge,
        const SizedBox(height: 8),
        _buildTrack(const Size(224, 58), accent),
      ],
    );
  }

  Widget _buildTrack(Size size, Color accent) {
    return Listener(
      behavior: HitTestBehavior.opaque,
      onPointerDown: (e) {
        if (_activePointer != null) return;
        _returnCtrl.stop();
        _activePointer = e.pointer;
        _updateFromLocalOffset(e.localPosition, size);
      },
      onPointerMove: (e) {
        if (_activePointer == e.pointer) {
          _updateFromLocalOffset(e.localPosition, size);
        }
      },
      onPointerUp: (e) {
        if (_activePointer == e.pointer) {
          _startSpringReturn();
        }
      },
      onPointerCancel: (e) {
        if (_activePointer == e.pointer) {
          _startSpringReturn();
        }
      },
      child: ClipRRect(
        borderRadius: BorderRadius.circular(12),
        child: BackdropFilter(
          filter: ImageFilter.blur(sigmaX: 12, sigmaY: 12),
          child: Container(
            width: size.width,
            height: size.height,
            decoration: BoxDecoration(
              color: HudTheme.glassBg,
              borderRadius: BorderRadius.circular(12),
              border: Border.all(color: accent.withValues(alpha: 0.30)),
              boxShadow: HudTheme.glow(accent, blur: 18, alpha: 0.1),
            ),
            child: Stack(
              alignment: Alignment.center,
              children: <Widget>[
                _buildTicks(accent),
                _buildThumb(size, accent),
              ],
            ),
          ),
        ),
      ),
    );
  }

  Widget _buildTicks(Color accent) {
    if (widget.axis == Axis.vertical) {
      return Padding(
        padding: const EdgeInsets.symmetric(vertical: 12, horizontal: 6),
        child: Column(
          mainAxisAlignment: MainAxisAlignment.spaceBetween,
          children: <Widget>[
            _vTick('+100', accent.withValues(alpha: 0.72), 6),
            _vTick('+50', accent.withValues(alpha: 0.42), 5),
            Row(
              children: <Widget>[
                Text(
                  '0',
                  style: HudTheme.monoBase.copyWith(
                    fontSize: 10,
                    fontWeight: FontWeight.w700,
                    color: accent,
                  ),
                ),
                const SizedBox(width: 4),
                Expanded(
                  child: Container(
                    height: 1.2,
                    color: accent.withValues(alpha: 0.65),
                  ),
                ),
              ],
            ),
            _vTick('-50', accent.withValues(alpha: 0.42), 5),
            _vTick('-100', accent.withValues(alpha: 0.72), 6),
          ],
        ),
      );
    }

    return Padding(
      padding: const EdgeInsets.symmetric(horizontal: 10, vertical: 7),
      child: Row(
        mainAxisAlignment: MainAxisAlignment.spaceBetween,
        children: <Widget>[
          _hTick('-100 L', accent.withValues(alpha: 0.72), 8),
          _hTick('-50', accent.withValues(alpha: 0.42), 6),
          Column(
            children: <Widget>[
              Expanded(
                child: Container(
                  width: 1.2,
                  color: accent.withValues(alpha: 0.65),
                ),
              ),
              const SizedBox(height: 2),
              Text(
                '0',
                style: HudTheme.monoBase.copyWith(
                  fontSize: 10,
                  fontWeight: FontWeight.w700,
                  color: accent,
                ),
              ),
            ],
          ),
          _hTick('+50', accent.withValues(alpha: 0.42), 6),
          _hTick('+100 R', accent.withValues(alpha: 0.72), 8),
        ],
      ),
    );
  }

  Widget _vTick(String text, Color color, double barW) {
    return Row(
      mainAxisAlignment: MainAxisAlignment.spaceBetween,
      children: <Widget>[
        Text(text, style: HudTheme.monoBase.copyWith(fontSize: 9, color: color)),
        Container(width: barW, height: 1, color: color),
      ],
    );
  }

  Widget _hTick(String text, Color color, double barH) {
    return Column(
      mainAxisAlignment: MainAxisAlignment.spaceBetween,
      children: <Widget>[
        Container(width: 1, height: barH, color: color),
        Text(text, style: HudTheme.monoBase.copyWith(fontSize: 9, color: color)),
      ],
    );
  }

  Widget _buildThumb(Size trackSize, Color accent) {
    const thumbW = 44.0;
    const thumbH = 28.0;

    if (widget.axis == Axis.vertical) {
      final travel = (trackSize.height - 28.0) / 2.0;
      final offsetY = -_norm * travel;
      return Transform.translate(
        offset: Offset(0, offsetY),
        child: Container(
          width: thumbW,
          height: thumbH,
          decoration: BoxDecoration(
            color: accent.withValues(alpha: 0.92),
            borderRadius: BorderRadius.circular(8),
            border: Border.all(color: Colors.white, width: 1.2),
            boxShadow: HudTheme.glow(accent, blur: 16, alpha: 0.78),
          ),
          alignment: Alignment.center,
          child: Container(
            width: 20,
            height: 2.5,
            decoration: BoxDecoration(
              color: HudTheme.bg,
              borderRadius: BorderRadius.circular(2),
            ),
          ),
        ),
      );
    }

    final travel = (trackSize.width - 28.0) / 2.0;
    final offsetX = _norm * travel;
    return Transform.translate(
      offset: Offset(offsetX, 0),
      child: Container(
        width: thumbH,
        height: thumbW,
        decoration: BoxDecoration(
          color: accent.withValues(alpha: 0.92),
          borderRadius: BorderRadius.circular(8),
          border: Border.all(color: Colors.white, width: 1.2),
          boxShadow: HudTheme.glow(accent, blur: 16, alpha: 0.78),
        ),
        alignment: Alignment.center,
        child: Container(
          width: 2.5,
          height: 20,
          decoration: BoxDecoration(
            color: HudTheme.bg,
            borderRadius: BorderRadius.circular(2),
          ),
        ),
      ),
    );
  }
}
