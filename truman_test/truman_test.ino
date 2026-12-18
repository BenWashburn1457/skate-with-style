// Truman skateboard lights - hardware test sketch
// Board: ESP32 Dev Module (Arduino IDE)
// Libraries: FastLED, Adafruit LIS3DH, Adafruit Unified Sensor (Adafruit BusIO comes with it)
//
// What it does:
//   - Runs a color chase on the strip to check wiring and the data pin
//   - Reads the LIS3DH and prints x/y/z (in g) to the Serial Monitor at 115200 baud
//   - Shifts the chase color with the board's tilt, so you can see the sensor working

#include <FastLED.h>
#include <Wire.h>
#include <Adafruit_LIS3DH.h>
#include <Adafruit_Sensor.h>

// ---------- Settings you may want to change ----------
#define LED_PIN        18     // GPIO connected to the strip's DIN (through the 330 ohm resistor)
#define NUM_LEDS       60     // Test with 60. The full 5 m strip is 300 LEDs.
#define BRIGHTNESS     150     // 0-255. Keep low for testing.
#define MAX_MILLIAMPS  2800   // Power cap. FastLED dims the strip to stay under this.
#define SDA_PIN        21
#define SCL_PIN        22
// -----------------------------------------------------

CRGB leds[NUM_LEDS];
Adafruit_LIS3DH lis = Adafruit_LIS3DH();
bool sensorOk = false;

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\nTruman lights test starting");

  // LED strip
  FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
  FastLED.setBrightness(BRIGHTNESS);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, MAX_MILLIAMPS);
  FastLED.clear(true);

  // Accelerometer (default address 0x18, or 0x19 if SDO is tied high)
  Wire.begin(SDA_PIN, SCL_PIN);
  if (lis.begin(0x18) || lis.begin(0x19)) {
    lis.setRange(LIS3DH_RANGE_8_G);
    lis.setDataRate(LIS3DH_DATARATE_100_HZ);
    sensorOk = true;
    Serial.println("LIS3DH found");
  } else {
    Serial.println("LIS3DH NOT found - check SDA/SCL/3V3/GND wiring");
  }
}

void loop() {
  static uint8_t pos = 0;
  static uint8_t baseHue = 0;
  static uint32_t lastPrint = 0;

  // Tilt (x axis) shifts the hue so you can see the sensor working
  if (sensorOk) {
    sensors_event_t e;
    lis.getEvent(&e);
    float xg = e.acceleration.x / 9.80665f;
    float yg = e.acceleration.y / 9.80665f;
    float zg = e.acceleration.z / 9.80665f;
    baseHue = (uint8_t)constrain(128 + xg * 100, 0, 255);

    if (millis() - lastPrint > 250) {
      lastPrint = millis();
      Serial.printf("x=%.2f  y=%.2f  z=%.2f  g\n", xg, yg, zg);
    }
  } else {
    baseHue++;
  }

  // Color chase: a bright dot with a fading tail
  fadeToBlackBy(leds, NUM_LEDS, 40);
  leds[pos] = CHSV(baseHue, 255, 255);
  pos = (pos + 1) % NUM_LEDS;

  FastLED.show();
  delay(20);
}
