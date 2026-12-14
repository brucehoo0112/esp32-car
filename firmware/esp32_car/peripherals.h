#pragma once
#include <Arduino.h>

void headlightInit();
void headlightSet(bool on);
bool headlightIsOn();

void batteryInit();
float batteryReadVoltage();

int wifiGetClientRssi();
