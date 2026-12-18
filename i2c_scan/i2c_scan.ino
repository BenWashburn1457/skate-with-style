// I2C scanner - lists every device the ESP32 can see on SDA/SCL.
// A LIS3DH should show up at 0x18 (or 0x19 if SDO is tied to 3V3).
#include <Wire.h>

#define SDA_PIN 21
#define SCL_PIN 22

void setup() {
  Serial.begin(115200);
  delay(500);
  Wire.begin(SDA_PIN, SCL_PIN);
  Serial.println("\nI2C scanner");
}

void loop() {
  int found = 0;
  for (uint8_t addr = 1; addr < 127; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() == 0) {
      Serial.printf("Found device at 0x%02X\n", addr);
      found++;
    }
  }
  if (!found) Serial.println("No I2C devices found");
  Serial.println("---");
  delay(2000);
}
