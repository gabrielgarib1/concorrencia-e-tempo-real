// Learn about the ESP32 WiFi simulation in
// https://docs.wokwi.com/guides/esp32-wifi

#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>

LiquidCrystal_I2C LCD = LiquidCrystal_I2C(0x27, 16, 2);

#define chargingPIN 27
#define dischargingPIN 14
#define alarmPIN 12

#define ntcPIN 34

#define fvPIN 19
#define demandPIN 18

float readNTC()
{

  const float BETA = 3950; // should match the Beta Coefficient of the thermistor
  int analogValue = analogRead(34);
  float celsius = 1 / (log(1 / (1023. / analogValue - 1)) / BETA + 1.0 / 298.15) - 273.15;
  
  return celsius; 
}




void setup() {
  Serial.begin(115200);

  LCD.init();
  LCD.backlight();

  LCD.clear();
  LCD.setCursor(0, 0);
  LCD.println("Online");
  LCD.setCursor(0, 1);
  LCD.println("Updating time...");

  pinMode(ntcPIN,INPUT);
  pinMode(chargingPIN, OUTPUT);
  pinMode(dischargingPIN, OUTPUT);
  pinMode(alarmPIN, OUTPUT);

}  
void loop() {
  looptime = 0;
  looptime=millis();
  
  printLocalTime();
  delay(250);
}
