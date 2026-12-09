#include <Arduino.h>

#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <freertos/task.h>

void task_log(void *parametro);



#define chargingPIN 27
#define dischargingPIN 14
#define alarmPIN 12

#define ntcPIN 32

#define fvPIN 33
#define demandPIN 35

float readNTC();
int readfv();
int readdemand();

