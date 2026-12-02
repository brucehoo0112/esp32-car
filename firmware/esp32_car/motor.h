#pragma once
#include <Arduino.h>

void motorInit();
void motorSetPower(bool on);
bool motorIsPowerOn();
bool motorIsMoving();
void motorStop();
// throttle: 前进为正; turn: 右转为正; 范围约 [-MAX_PWM, MAX_PWM]
void motorDrive(int throttle, int turn);
