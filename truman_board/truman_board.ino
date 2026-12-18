// Truman skateboard lights - main sketch
// Board: ESP32 Dev Module (Arduino IDE)
// Libraries: FastLED, Adafruit LIS3DH, Adafruit Unified Sensor (+ Adafruit BusIO)
//
// Modes (double-tap the deck to cycle):
//   0 RIDE   - chase that speeds up and brightens with vibration/motion
//   1 CARVE  - the side you lean toward glows brighter and shifts color
//   2 AIR    - sparkles while airborne, shockwave ring on landing
//   3 PARTY  - plain rainbow with sparkles (no sensor needed)
// Any mode except PARTY drops into a slow breathing rainbow when the board sits still.

#include <FastLED.h>
#include <Wire.h>
#include <Adafruit_LIS3DH.h>
#include <Adafruit_Sensor.h>
#include <math.h>

// ======================= SETTINGS =======================

// ---- Pins ----
#define LED_PIN        18     // strip DIN (through 330 ohm resistor)
#define INT_PIN        27     // LIS3DH INT
#define SDA_PIN        21
#define SCL_PIN        22

// ---- Strip ----
#define NUM_LEDS       84     // PLACEHOLDER - total LEDs around the loop
#define BRIGHTNESS     120    // 0-255 global brightness
#define MAX_MILLIAMPS  2000   // power cap for the LEDs (power bank is 3A, ESP32 needs ~0.25A)

// ---- Zones (inclusive index ranges around the loop) ----
// PLACEHOLDERS. Number the LEDs from one corner and edit after the strip is cut.
#define LEFT_START      0
#define LEFT_END       33
#define TAIL_START     34
#define TAIL_END       39
#define RIGHT_START    40
#define RIGHT_END      73
#define NOSE_START     74
#define NOSE_END       83
static_assert(NOSE_END < NUM_LEDS, "Zone ranges must fit inside NUM_LEDS");

// ---- Sensor orientation ----
// Lean is measured from gravity along one axis. That axis must point ACROSS the board
// (left-right). Set LEAN_USE_Y to 1 if the sensor's Y axis is the one across the board.
// Flip LEAN_SIGN if leaning left lights the right side.
#define LEAN_USE_Y     0
#define LEAN_SIGN      1

// ---- Tuning (adjust after a real ride) ----
#define LEAN_MAX_DEG     25.0f   // lean angle that counts as "full" lean
#define MOTION_FULL       0.50f  // smoothed motion (g) that counts as full effort
#define STILL_THRESH      0.04f  // below this the board counts as still
#define IDLE_MS         4000     // still this long -> idle breathing animation
#define AIR_G             0.45f  // total accel below this = unloaded
#define AIR_MIN_MS          60   // must stay unloaded this long to count as airborne
#define LAND_FX_MS         800   // length of the landing shockwave
#define CLICK_THRESHOLD     15   // tap sensitivity at +/-8g: lower = more sensitive
#define TAP_COOLDOWN_MS    600   // ignore taps this soon after one
#define MODE_FLASH_MS      600   // color flash that confirms a mode change

#define SENSOR_MS           10   // 100 Hz sensor reads
#define FRAME_MS            16   // about 60 fps

// ========================================================

enum Mode { MODE_RIDE, MODE_CARVE, MODE_AIR, MODE_PARTY, NUM_MODES };
const uint8_t MODE_HUES[NUM_MODES] = { 96, 160, 200, 40 };  // flash color per mode

CRGB leds[NUM_LEDS];
Adafruit_LIS3DH lis = Adafruit_LIS3DH();
bool sensorOk = false;

// Sensor-derived state
float ax = 0, ay = 0, az = 1;      // g
float motion = 0;                  // smoothed |total accel - 1g|
float leanDeg = 0;                 // smoothed lean angle, positive = right
bool  airborne = false;
uint32_t airStart = 0, takeoffTime = 0, landTime = 0, airtimeMs = 0;
uint32_t stillStart = 0;

// UI state
Mode mode = MODE_RIDE;
uint32_t modeFlashStart = 0;
uint32_t lastTap = 0;

// ---------- Helpers ----------

static inline int circDist(int a, int b) {
  int d = abs(a - b);
  return d < NUM_LEDS - d ? d : NUM_LEDS - d;
}

static void fillZone(int a, int b, const CRGB &c) {
  for (int i = a; i <= b; i++) leds[i] = c;
}

// ---------- Sensor ----------

void updateSensor(uint32_t now) {
  sensors_event_t e;
  lis.getEvent(&e);
  ax = e.acceleration.x / 9.80665f;
  ay = e.acceleration.y / 9.80665f;
  az = e.acceleration.z / 9.80665f;

  float m = sqrtf(ax * ax + ay * ay + az * az);

  // Motion: how far total acceleration is from plain 1g, smoothed
  float raw = fabsf(m - 1.0f);
  motion += 0.15f * (raw - motion);

  // Lean angle from gravity. fabsf(az) makes it work whether the sensor faces up or down.
  float lat = LEAN_USE_Y ? ay : ax;
  float angle = LEAN_SIGN * atan2f(lat, fabsf(az)) * 57.29578f;
  leanDeg += 0.15f * (angle - leanDeg);

  // Airborne: total accel near zero for a few samples
  if (m < AIR_G) {
    if (airStart == 0) airStart = now;
    if (!airborne && now - airStart >= AIR_MIN_MS) {
      airborne = true;
      takeoffTime = airStart;
    }
  } else {
    airStart = 0;
    if (airborne) {
      airborne = false;
      landTime = now;
      airtimeMs = now - takeoffTime;
      Serial.printf("Landed: airtime %lu ms\n", (unsigned long)airtimeMs);
    }
  }

  // Stillness timer for the idle animation
  if (motion < STILL_THRESH && !airborne) {
    if (stillStart == 0) stillStart = now;
  } else {
    stillStart = 0;
  }
}

void nextMode(uint32_t now) {
  mode = (Mode)((mode + 1) % NUM_MODES);
  modeFlashStart = now;
  Serial.printf("Mode -> %d\n", (int)mode);
}

void checkDoubleTap(uint32_t now) {
  if (digitalRead(INT_PIN) == HIGH) {
    uint8_t src = lis.getClick();             // reading clears the latched interrupt
    if ((src & 0x20) && now - lastTap > TAP_COOLDOWN_MS) {   // bit 5 = double click
      lastTap = now;
      nextMode(now);
    }
  }
}

// ---------- Modes ----------

void renderRide(uint32_t now, float dt) {
  static float pos = 0;
  static int lastInt = 0;

  float mn = constrain(motion / MOTION_FULL, 0.0f, 1.0f);
  float speed = 15.0f + 300.0f * mn;          // LEDs per second
  pos += speed * dt;

  fadeToBlackBy(leds, NUM_LEDS, 25 + (uint8_t)(40 * mn));

  uint8_t hue = (uint8_t)(now / 30);
  uint8_t val = 90 + (uint8_t)(165 * mn);
  int newInt = (int)pos;
  for (int p = lastInt + 1; p <= newInt; p++) {          // fill every step so fast chases have no gaps
    leds[p % NUM_LEDS] = CHSV(hue, 255, val);
    leds[(p + NUM_LEDS / 2) % NUM_LEDS] = CHSV(hue + 85, 255, val);
  }
  lastInt = newInt;

  if (pos >= NUM_LEDS * 10) {                            // keep the float small, phase unchanged
    pos -= NUM_LEDS * 10;
    lastInt -= NUM_LEDS * 10;
  }
}

static CRGB carveColor(float lvl) {
  uint8_t hue = 150 - (uint8_t)(150 * lvl);              // blue -> red as lean increases
  uint8_t val = 35 + (uint8_t)(220 * lvl);
  return CHSV(hue, 255, val);
}

void renderCarve() {
  float n = constrain(leanDeg / LEAN_MAX_DEG, -1.0f, 1.0f);
  float rightL = n > 0 ? n : 0;
  float leftL  = n < 0 ? -n : 0;

  fillZone(LEFT_START,  LEFT_END,  carveColor(leftL));
  fillZone(RIGHT_START, RIGHT_END, carveColor(rightL));
  CRGB ends = carveColor((leftL > rightL ? leftL : rightL) * 0.4f);
  fillZone(NOSE_START, NOSE_END, ends);
  fillZone(TAIL_START, TAIL_END, ends);
}

void fxLanding(uint32_t now) {
  uint32_t el = now - landTime;
  int noseC = (NOSE_START + NOSE_END) / 2;
  int tailC = (TAIL_START + TAIL_END) / 2;
  float p = (float)el * (NUM_LEDS / 4.0f) / LAND_FX_MS;   // ring radius in LEDs
  float fade = 1.0f - (float)el / LAND_FX_MS;
  uint8_t hue = (uint8_t)constrain((int)(airtimeMs / 4), 0, 200);  // longer air = different color

  for (int i = 0; i < NUM_LEDS; i++) {
    int d1 = circDist(i, noseC);
    int d2 = circDist(i, tailC);
    float d = d1 < d2 ? d1 : d2;
    float v = (255.0f - fabsf(d - p) * 50.0f) * fade;
    if (v < 0) v = 0;
    leds[i] = CHSV(hue, 200, (uint8_t)v);
  }
}

void renderAir(uint32_t now) {
  if (airborne) {
    for (int i = 0; i < NUM_LEDS; i++) leds[i] = CHSV(0, 0, 120 + random8(135));   // white shimmer
  } else if (landTime && now - landTime < LAND_FX_MS) {
    fxLanding(now);
  } else {
    uint8_t hue = 175 + beatsin8(8, 0, 30);              // calm blue-violet glow
    fill_solid(leds, NUM_LEDS, CHSV(hue, 255, 60));
  }
}

void renderParty(uint32_t now) {
  fill_rainbow(leds, NUM_LEDS, (uint8_t)(now / 8), 255 / NUM_LEDS);
  if (random8() < 40) leds[random16(NUM_LEDS)] = CRGB::White;
}

void renderIdle(uint32_t now) {
  fill_rainbow(leds, NUM_LEDS, (uint8_t)(now / 40), 255 / NUM_LEDS);
  uint8_t br = beatsin8(10, 25, 140);                    // slow breathing
  fadeToBlackBy(leds, NUM_LEDS, 255 - br);
}

void render(uint32_t now, float dt) {
  // Mode change confirmation: whole strip flashes the mode's color and fades
  uint32_t since = now - modeFlashStart;
  if (modeFlashStart && since < MODE_FLASH_MS) {
    uint8_t v = 255 - (uint8_t)(since * 255 / MODE_FLASH_MS);
    fill_solid(leds, NUM_LEDS, CHSV(MODE_HUES[mode], 255, v));
    return;
  }

  bool idle = stillStart && (now - stillStart > IDLE_MS) && mode != MODE_PARTY;
  if (idle) { renderIdle(now); return; }

  switch (mode) {
    case MODE_RIDE:  renderRide(now, dt); break;
    case MODE_CARVE: renderCarve();       break;
    case MODE_AIR:   renderAir(now);      break;
    case MODE_PARTY: renderParty(now);    break;
    default: break;
  }
}

// ---------- Arduino ----------

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println("\nTruman board starting");

  FastLED.addLeds<WS2812B, LED_PIN, GRB>(leds, NUM_LEDS);
  FastLED.setBrightness(BRIGHTNESS);
  FastLED.setMaxPowerInVoltsAndMilliamps(5, MAX_MILLIAMPS);
  FastLED.clear(true);

  pinMode(INT_PIN, INPUT);
  Wire.begin(SDA_PIN, SCL_PIN);
  if (lis.begin(0x18) || lis.begin(0x19)) {
    lis.setRange(LIS3DH_RANGE_8_G);
    lis.setDataRate(LIS3DH_DATARATE_100_HZ);
    // Double-tap on any axis. Time args are in sample periods at 100 Hz:
    // limit 100 ms, latency 100 ms, window 500 ms.
    lis.setClick(2, CLICK_THRESHOLD, 10, 10, 50);
    sensorOk = true;
    Serial.println("LIS3DH found");
  } else {
    Serial.println("LIS3DH NOT found - running PARTY mode only");
    mode = MODE_PARTY;
  }
}

void loop() {
  static uint32_t lastSensor = 0, lastFrame = 0;
  uint32_t now = millis();

  if (sensorOk && now - lastSensor >= SENSOR_MS) {
    lastSensor = now;
    updateSensor(now);
    checkDoubleTap(now);
  }

  if (now - lastFrame >= FRAME_MS) {
    float dt = (now - lastFrame) / 1000.0f;
    if (dt > 0.1f) dt = 0.1f;
    lastFrame = now;
    render(now, dt);
    FastLED.show();
  }
}
