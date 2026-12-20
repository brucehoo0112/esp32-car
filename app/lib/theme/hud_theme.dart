import 'package:material_ui/material_ui.dart';

class HudTheme {
  static const Color bg = Color(0xFF070B12);
  static const Color badgeBg = Color(0xCC0F2223);
  static const Color glassBg = Color(0xD60A121C);
  static const Color cyan = Color(0xFF00F0FF);
  static const Color crimson = Color(0xFFFF3B30);
  static const Color amber = Color(0xFFFF9500);

  static const TextStyle monoBase = TextStyle(
    fontFamily: 'Menlo',
    fontFeatures: <FontFeature>[FontFeature.tabularFigures()],
    color: cyan,
  );

  static List<BoxShadow> glow(Color color, {double blur = 16, double alpha = 0.35}) {
    return <BoxShadow>[
      BoxShadow(
        color: color.withValues(alpha: alpha),
        blurRadius: blur,
        spreadRadius: 0,
      ),
    ];
  }
}
