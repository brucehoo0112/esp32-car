#include "motor.h"
#include "config.h"

static bool powerOn = false;
static bool moving = false;

static void setMotor(int pwmPin, int in1, int in2, int speed) {
  speed = constrain(speed, -MAX_PWM, MAX_PWM);
  analogWrite(pwmPin, 0);  // 换向前先归零
  if (speed > 0) {
    digitalWrite(in1, HIGH);
    digitalWrite(in2, LOW);
  } else if (speed < 0) {
    digitalWrite(in1, LOW);
    digitalWrite(in2, HIGH);
  } else {
    digitalWrite(in1, LOW);
    digitalWrite(in2, LOW);
  }
  analogWrite(pwmPin, abs(speed));
}

void motorStop() {
  analogWrite(PIN_PWMA, 0);
  analogWrite(PIN_PWMB, 0);
  digitalWrite(PIN_AIN1, LOW);
  digitalWrite(PIN_AIN2, LOW);
  digitalWrite(PIN_BIN1, LOW);
  digitalWrite(PIN_BIN2, LOW);
  digitalWrite(PIN_STBY, LOW);
  moving = false;
}

void motorInit() {
  const int pins[] = {PIN_PWMA, PIN_AIN1, PIN_AIN2, PIN_PWMB, PIN_BIN1, PIN_BIN2, PIN_STBY};
  for (int p : pins) {
    pinMode(p, OUTPUT);
    digitalWrite(p, LOW);
  }
  motorStop();
}

void motorSetPower(bool on) {
  powerOn = on;
  if (!on) motorStop();
}

bool motorIsPowerOn() { return powerOn; }
bool motorIsMoving() { return moving; }

void motorDrive(int throttle, int turn) {
  int left = throttle + turn;
  int right = throttle - turn;
  int m = max(abs(left), abs(right));
  if (m > MAX_PWM) {  // 等比缩放
    left = left * MAX_PWM / m;
    right = right * MAX_PWM / m;
  }
  if (LEFT_MOTOR_INVERT) left = -left;
  if (RIGHT_MOTOR_INVERT) right = -right;
  digitalWrite(PIN_STBY, HIGH);
  setMotor(PIN_PWMA, PIN_AIN1, PIN_AIN2, left);
  setMotor(PIN_PWMB, PIN_BIN1, PIN_BIN2, right);
  moving = (left != 0 || right != 0);
}
