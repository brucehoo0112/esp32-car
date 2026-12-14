#include "motor.h"
#include "config.h"

static bool moving = false;
static int currentLeftPct = 0;
static int currentRightPct = 0;
static int lastLeftPwm = 0;
static int lastRightPwm = 0;

static int applyDeadzone(int val) {
  val = constrain(val, -100, 100);
  return (abs(val) <= CONTROL_DEADZONE) ? 0 : val;
}

static int applyAccelRamp(int currentPct, int targetPct) {
  // 减速、归零或反打方向时立即响应，确保刹车与转向干脆
  if (targetPct == 0) return 0;
  if ((currentPct > 0 && targetPct < 0) || (currentPct < 0 && targetPct > 0)) {
    return 0;  // 先经零点换向
  }
  int curAbs = abs(currentPct);
  int tgtAbs = abs(targetPct);
  if (tgtAbs <= curAbs) {
    return targetPct;
  }
  int nextAbs = min(tgtAbs, curAbs + MOTOR_ACCEL_STEP_PCT);
  return (targetPct > 0) ? nextAbs : -nextAbs;
}

static int percentToPwm(int pct, int modeMaxPwm) {
  if (pct == 0) return 0;
  int absPct = constrain(abs(pct), 1, 100);
  int span = max(0, modeMaxPwm - MIN_START_PWM);
  int pwm = MIN_START_PWM + (absPct * span + 50) / 100;
  pwm = constrain(pwm, MIN_START_PWM, modeMaxPwm);
  return (pct > 0) ? pwm : -pwm;
}

static void setMotorPwm(uint8_t pwmPin, uint8_t in1, uint8_t in2, int prevPwm, int newPwm) {
  // 仅在正反转切换时先归零 PWM，避免同向调速产生 33Hz 顿挫
  if ((prevPwm > 0 && newPwm < 0) || (prevPwm < 0 && newPwm > 0)) {
    ledcWrite(pwmPin, 0);
  }
  if (newPwm > 0) {
    digitalWrite(in1, HIGH);
    digitalWrite(in2, LOW);
  } else if (newPwm < 0) {
    digitalWrite(in1, LOW);
    digitalWrite(in2, HIGH);
  } else {
    digitalWrite(in1, LOW);
    digitalWrite(in2, LOW);
  }
  ledcWrite(pwmPin, (uint32_t)abs(newPwm));
}

void motorStop() {
  ledcWrite(PIN_PWMA, 0);
  ledcWrite(PIN_PWMB, 0);
  digitalWrite(PIN_AIN1, LOW);
  digitalWrite(PIN_AIN2, LOW);
  digitalWrite(PIN_BIN1, LOW);
  digitalWrite(PIN_BIN2, LOW);
  digitalWrite(PIN_STBY, LOW);
  currentLeftPct = 0;
  currentRightPct = 0;
  lastLeftPwm = 0;
  lastRightPwm = 0;
  moving = false;
}

void motorInit() {
  const int dirPins[] = {PIN_AIN1, PIN_AIN2, PIN_BIN1, PIN_BIN2, PIN_STBY};
  for (int p : dirPins) {
    pinMode(p, OUTPUT);
    digitalWrite(p, LOW);
  }
  ledcAttach(PIN_PWMA, MOTOR_PWM_FREQ_HZ, MOTOR_PWM_RES_BITS);
  ledcAttach(PIN_PWMB, MOTOR_PWM_FREQ_HZ, MOTOR_PWM_RES_BITS);
  motorStop();
}

void motorDrivePercent(int throttle, int steering, bool turboMode) {
  int thr = applyDeadzone(throttle);
  int str = applyDeadzone(steering);

  if (thr == 0 && str == 0) {
    motorStop();
    return;
  }

  // 实车直觉倒车差速混控：
  // 前进或原地转向时：left = thr + str, right = thr - str
  // 倒车（thr < 0）时：向左推（str < 0）车尾左摆，向右推（str > 0）车尾右摆
  int targetLeft = (thr >= 0) ? (thr + str) : (thr - str);
  int targetRight = (thr >= 0) ? (thr - str) : (thr + str);

  int maxMag = max(abs(targetLeft), abs(targetRight));
  if (maxMag > 100) {
    targetLeft = targetLeft * 100 / maxMag;
    targetRight = targetRight * 100 / maxMag;
  }

  currentLeftPct = applyAccelRamp(currentLeftPct, targetLeft);
  currentRightPct = applyAccelRamp(currentRightPct, targetRight);

  int modeMaxPwm = turboMode ? MAX_PWM : (int)(MAX_PWM * ECO_SPEED_SCALE);
  modeMaxPwm = constrain(modeMaxPwm, MIN_START_PWM, 255);

  int newLeftPwm = percentToPwm(currentLeftPct, modeMaxPwm);
  int newRightPwm = percentToPwm(currentRightPct, modeMaxPwm);

  if (LEFT_MOTOR_INVERT) newLeftPwm = -newLeftPwm;
  if (RIGHT_MOTOR_INVERT) newRightPwm = -newRightPwm;

  digitalWrite(PIN_STBY, HIGH);
  setMotorPwm(PIN_PWMA, PIN_AIN1, PIN_AIN2, lastLeftPwm, newLeftPwm);
  setMotorPwm(PIN_PWMB, PIN_BIN1, PIN_BIN2, lastRightPwm, newRightPwm);

  lastLeftPwm = newLeftPwm;
  lastRightPwm = newRightPwm;
  moving = (newLeftPwm != 0 || newRightPwm != 0);
  if (!moving) {
    digitalWrite(PIN_STBY, LOW);
  }
}

bool motorIsMoving() { return moving; }
int motorGetLastLeftPwm() { return lastLeftPwm; }
int motorGetLastRightPwm() { return lastRightPwm; }
