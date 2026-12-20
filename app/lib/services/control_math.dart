/// 平滑线性重映射死区（仅用于 UI 读数显示滤波；实际控制死区由固件唯一执行，避免双重死区叠加）：
/// [-deadzone, +deadzone] 内归零，超出后从 ±1..±100 连续线性展开。
int applyDeadzone(int value, {int deadzone = 4}) {
  final clamped = value.clamp(-100, 100);
  final absV = clamped.abs();
  if (absV <= deadzone) return 0;
  final span = 100 - deadzone;
  final mapped = ((absV - deadzone) * 100 + (span ~/ 2)) ~/ span;
  final safe = mapped.clamp(1, 100);
  return clamped > 0 ? safe : -safe;
}

/// 施密特迟滞防抖器：用于摇杆/推杆穿越 0 点死区时触发单次轻震动。
class CenterHapticDetector {
  CenterHapticDetector({
    this.enterThreshold = 3,
    this.rearmThreshold = 9,
  });

  final int enterThreshold;
  final int rearmThreshold;

  bool _armed = false;
  int _lastSign = 0;

  void reset() {
    _armed = false;
    _lastSign = 0;
  }

  /// 返回 true 表示本次应当触发一次震动反馈
  bool update(int value) {
    final v = value.clamp(-100, 100);
    final absV = v.abs();
    final sign = v > enterThreshold ? 1 : (v < -enterThreshold ? -1 : 0);

    if (_armed && _lastSign != 0 && sign != 0 && sign != _lastSign) {
      _armed = false;
      _lastSign = sign;
      return true;
    }

    if (absV <= enterThreshold) {
      if (_armed) {
        _armed = false;
        _lastSign = 0;
        return true;
      }
      _lastSign = 0;
      return false;
    }

    if (absV >= rearmThreshold) {
      _armed = true;
    }
    if (sign != 0) {
      _lastSign = sign;
    }
    return false;
  }
}
