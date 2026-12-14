int applyDeadzone(int value, {int deadzone = 8}) {
  final clamped = value.clamp(-100, 100);
  return clamped.abs() <= deadzone ? 0 : clamped;
}

/// 施密特迟滞防抖器：用于转向推杆穿越 0 点死区时触发单次轻震动。
/// 防止手指在死区边缘微抖导致连续乱震，同时保证快速从正扫到负（或反之）必定触发。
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
    final sign = v > enterThreshold
        ? 1
        : (v < -enterThreshold ? -1 : 0);

    // 若已武装且直接跨过正负区间（快速划过 0 点），立即触发一次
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
