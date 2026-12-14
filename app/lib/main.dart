import 'package:material_ui/material_ui.dart';
import 'package:flutter/services.dart';
import 'screens/fpv_cockpit_screen.dart';
import 'theme/hud_theme.dart';

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  await SystemChrome.setPreferredOrientations(<DeviceOrientation>[
    DeviceOrientation.landscapeLeft,
    DeviceOrientation.landscapeRight,
  ]);
  await SystemChrome.setEnabledSystemUIMode(SystemUiMode.immersiveSticky);
  runApp(const FpvCockpitApp());
}

class FpvCockpitApp extends StatelessWidget {
  const FpvCockpitApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'ESP32 FPV',
      debugShowCheckedModeBanner: false,
      theme: ThemeData.dark().copyWith(
        scaffoldBackgroundColor: HudTheme.bg,
      ),
      home: const FpvCockpitScreen(),
    );
  }
}
