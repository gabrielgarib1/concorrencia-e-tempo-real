// Learn about the ESP32 WiFi simulation in
// https://docs.wokwi.com/guides/esp32-wifi

#include <common.h>
#include <LiquidCrystal_I2C.h>

LiquidCrystal_I2C LCD = LiquidCrystal_I2C(0x27, 16, 2);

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
  
if (xTaskCreatePinnedToCore(task_log, "T_log", 4096, nullptr, 1, nullptr, 1) != pdPASS) {
    Serial.println("Falha ao criar T_log");
}
}  
void loop() {
  // int looptime = 0;
  // looptime=millis();
  

  delay(250);
}
