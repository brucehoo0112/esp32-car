import 'dart:ui';
import 'package:material_ui/material_ui.dart';
import '../theme/hud_theme.dart';

Path buildChamferPath(Size size, double cut) {
  final c = cut.clamp(0.0, (size.shortestSide / 2).toDouble());
  return Path()
    ..moveTo(c, 0)
    ..lineTo(size.width - c, 0)
    ..lineTo(size.width, c)
    ..lineTo(size.width, size.height - c)
    ..lineTo(size.width - c, size.height)
    ..lineTo(c, size.height)
    ..lineTo(0, size.height - c)
    ..lineTo(0, c)
    ..close();
}

class ChamferClipper extends CustomClipper<Path> {
  const ChamferClipper({this.cut = 10});

  final double cut;

  @override
  Path getClip(Size size) => buildChamferPath(size, cut);

  @override
  bool shouldReclip(covariant ChamferClipper oldClipper) => oldClipper.cut != cut;
}

class ChamferBorderPainter extends CustomPainter {
  const ChamferBorderPainter({
    required this.borderColor,
    this.cut = 10,
    this.strokeWidth = 1.0,
  });

  final Color borderColor;
  final double cut;
  final double strokeWidth;

  @override
  void paint(Canvas canvas, Size size) {
    final path = buildChamferPath(size, cut);
    final paint = Paint()
      ..color = borderColor
      ..style = PaintingStyle.stroke
      ..strokeWidth = strokeWidth;
    canvas.drawPath(path, paint);
  }

  @override
  bool shouldRepaint(covariant ChamferBorderPainter oldDelegate) {
    return oldDelegate.borderColor != borderColor ||
        oldDelegate.cut != cut ||
        oldDelegate.strokeWidth != strokeWidth;
  }
}

class ChamferGlassPanel extends StatelessWidget {
  const ChamferGlassPanel({
    super.key,
    required this.child,
    this.padding = const EdgeInsets.symmetric(horizontal: 14, vertical: 8),
    this.cut = 10,
    this.backgroundColor = HudTheme.glassBg,
    this.borderColor,
    this.glowColor = HudTheme.cyan,
    this.glowAlpha = 0.08,
  });

  final Widget child;
  final EdgeInsetsGeometry padding;
  final double cut;
  final Color backgroundColor;
  final Color? borderColor;
  final Color glowColor;
  final double glowAlpha;

  @override
  Widget build(BuildContext context) {
    final effectiveBorder = borderColor ?? HudTheme.cyan.withValues(alpha: 0.28);
    return Container(
      decoration: BoxDecoration(
        boxShadow: <BoxShadow>[
          BoxShadow(
            color: glowColor.withValues(alpha: glowAlpha),
            blurRadius: 20,
          ),
        ],
      ),
      child: ClipPath(
        clipper: ChamferClipper(cut: cut),
        child: BackdropFilter(
          filter: ImageFilter.blur(sigmaX: 12, sigmaY: 12),
          child: CustomPaint(
            foregroundPainter: ChamferBorderPainter(
              borderColor: effectiveBorder,
              cut: cut,
            ),
            child: Container(
              color: backgroundColor,
              padding: padding,
              child: child,
            ),
          ),
        ),
      ),
    );
  }
}
