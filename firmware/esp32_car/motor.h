#pragma once
#include <Arduino.h>

void motorInit();
void motorStop();
void motorDrivePercent(int throttle, int steering, bool turboMode);
bool motorIsMoving();
int motorGetLastLeftPwm();
int motorGetLastRightPwm();
