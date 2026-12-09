#include <Arduino.h>
#include <Wire.h>
#include <common.h>
// #include <LiquidCrystal_I2C.h>




float readNTC()
{

  const float BETA = 3950; // should match the Beta Coefficient of the thermistor
  int analogValue = analogRead(ntcPIN);
  float celsius = 1 / (log(1 / (4095. / analogValue - 1)) / BETA + 1.0 / 298.15) - 273.15;
  
  return celsius; 
}

 int readfv(){return analogRead(fvPIN);} //falta conversão pra W
 
 int readdemand(){return analogRead(demandPIN);} //falta conversão pra W