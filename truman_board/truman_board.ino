// Truman skateboard lights - main sketch
// Board: ESP32 Dev Module (Arduino IDE)
// Libraries: FastLED, Adafruit LIS3DH, Adafruit Unified Sensor (+ Adafruit BusIO)
//
// Modes (pick them on the phone page; optional double-tap to cycle):
//   RIDE     - chase that speeds up and brightens with vibration/motion
//   CARVE    - the side you lean toward glows brighter and shifts color
//   AIR      - sparkles while airborne, shockwave ring on landing
//   PARTY    - plain rainbow with sparkles (no sensor needed)
//   FIRE     - flames burning from the nose and tail, taller the harder you ride
//   THE FUZZ - alternating red and blue side strobes (no sensor needed)
//   ROAD     - white nose, red back 4 LEDs on each side (bright when you brake), amber sides
//   STARS    - twinkling stars, more of them the faster you go
//   OCEAN    - flowing blue-green waves, faster with motion
//   AURORA   - flowing green/teal/purple northern lights, faster with motion
//   METER    - level meter filling from tail to nose with peak hold
//   STORM    - dark clouds with lightning; landings and hard riding call bolts
//   COLOR    - one solid color picked from a spectrum on the phone (http://192.168.4.1/color)
// RIDE, CARVE, AIR, FIRE, METER and STORM drop into a slow breathing rainbow when the board sits still.

#include <FastLED.h>
#include <Wire.h>
#include <Adafruit_LIS3DH.h>
#include <Adafruit_Sensor.h>
#include <math.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoOTA.h>

// ======================= SETTINGS =======================

// ---- Pins ----
#define LED_PIN        18     // strip DIN (through 330 ohm resistor)
#define INT_PIN        27     // LIS3DH INT
#define SDA_PIN        21
#define SCL_PIN        22

// ---- Strip ----
#define NUM_LEDS       72     // 31 left + 9 front + 32 right
#define BRIGHTNESS     200    // 0-255 starting brightness (the phone slider goes to 255)
#define MAX_MILLIAMPS  3000   // power cap for the LEDs (bank is 3A; ESP32 + Wi-Fi need ~0.4A)

// ---- Zones (inclusive index ranges around the loop) ----
// Wiring order: left side (back to front), nose, right side (front to back).
// The loop closes from the last right LED back to LED 0, so the tail is the
// back 4 LEDs of each side (at the start and the end of the strip).
#define LEFT_START      0
#define LEFT_END       30     // 31 LEDs
#define NOSE_START     31
#define NOSE_END       39     // 9 LEDs
#define RIGHT_START    40
#define RIGHT_END      71     // 32 LEDs
#define TAIL_N          4     // LEDs per side that count as the tail
#define TAIL_L_START    0
#define TAIL_L_END     (TAIL_N - 1)
#define TAIL_R_START   (RIGHT_END - TAIL_N + 1)
#define TAIL_R_END      RIGHT_END
static_assert(RIGHT_END < NUM_LEDS, "Zone ranges must fit inside NUM_LEDS");
#define NOSE_C ((NOSE_START + NOSE_END) / 2)   // middle LED of the nose
#define TAIL_C 0                                // tail center (wraps between last and first LED)

// ---- Sensor orientation ----
// Lean is measured from gravity along one axis. That axis must point ACROSS the board
// (left-right). Set LEAN_USE_Y to 1 if the sensor's Y axis is the one across the board.
// Flip LEAN_SIGN if leaning left lights the right side.
#define LEAN_USE_Y     0
#define LEAN_SIGN      1
// The ROAD mode brake light uses the axis ALONG the board (the other horizontal axis).
// Flip LONG_SIGN if the tail lights up when you speed up instead of when you brake.
#define LONG_SIGN      1
#define BRAKE_G        0.12f   // deceleration (g) that turns on the brake light

// ---- Tuning (adjust after a real ride) ----
#define LEAN_MAX_DEG     25.0f   // lean angle that counts as "full" lean
#define MOTION_FULL       0.50f  // smoothed motion (g) that counts as full effort
#define STILL_THRESH      0.04f  // below this the board counts as still
#define IDLE_MS         4000     // still this long -> idle breathing animation
#define AIR_G             0.45f  // total accel below this = unloaded
#define AIR_MIN_MS          60   // must stay unloaded this long to count as airborne
#define LAND_FX_MS         800   // length of the landing shockwave
#define TAP_JERK_G        0.50f  // sudden change in accel (g) that counts as a tap: lower = more sensitive
#define TAP_DEBOUNCE_MS     70   // ignore ringing right after a tap
#define TAP_WINDOW_MS      450   // second tap must come within this time of the first
#define TAP_MAX_MOTION    0.15f  // only accept taps when the board is fairly calm (not riding)
#define TAP_COOLDOWN_MS    600   // ignore taps this soon after a mode change
#define MODE_FLASH_MS      600   // color flash that confirms a mode change

#define SENSOR_MS            5   // 200 Hz sensor reads (sensor runs at 400 Hz)
#define FRAME_MS            16   // about 60 fps

// ---- Phone control (Wi-Fi hotspot made by the board) ----
// Join this network on the phone, then open http://192.168.4.1
#define AP_SSID        "Truman-Board"
#define AP_PASSWORD    "ChangeMe1234"   // PLACEHOLDER - at least 8 characters. Change before gifting.
#define OTA_PASSWORD   "ChangeMeToo99"  // PLACEHOLDER - needed to upload new code over Wi-Fi. Change it.
#define ENABLE_TAP_MODE  0   // 1 = also allow double-tap to change modes (unreliable while riding)

// ========================================================

enum Mode {
  MODE_RIDE, MODE_CARVE, MODE_AIR, MODE_PARTY,
  MODE_FIRE, MODE_REDBLUE, MODE_ROAD, MODE_STARS,
  MODE_OCEAN, MODE_AURORA, MODE_METER, MODE_STORM,
  MODE_COLOR,
  NUM_MODES
};
const uint8_t MODE_HUES[NUM_MODES] = { 96, 160, 200, 40, 10, 0, 32, 150, 135, 115, 64, 185, 70 };  // flash color per mode
const char *const MODE_NAMES[NUM_MODES] = {
  "Ride", "Carve", "Air", "Party", "Fire", "The Fuzz", "Road", "Stars", "Ocean", "Aurora", "Meter", "Storm", "Color"
};

CRGB leds[NUM_LEDS];
Adafruit_LIS3DH lis = Adafruit_LIS3DH();
bool sensorOk = false;

// Sensor-derived state
float ax = 0, ay = 0, az = 1;      // g
float motion = 0;                  // smoothed |total accel - 1g|
float jerk = 0;                    // change in total accel since the last sample
float longG = 0;                   // acceleration along the board (negative = braking), tilt removed
bool  calm = true;                 // was the board calm just before this sample?
float leanDeg = 0;                 // smoothed lean angle, positive = right
bool  airborne = false;
uint32_t airStart = 0, takeoffTime = 0, landTime = 0, airtimeMs = 0;
uint32_t stillStart = 0;

// UI state
Mode mode = MODE_RIDE;
bool lightsOff = false;            // true = strip dark (board stays on and reachable by phone)
uint8_t customR = 0, customG = 200, customB = 255;   // color for MODE_COLOR (set from /color)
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

static void fillTail(const CRGB &c) {
  fillZone(TAIL_L_START, TAIL_L_END, c);
  fillZone(TAIL_R_START, TAIL_R_END, c);
}

// ---------- Sensor ----------

void updateSensor(uint32_t now) {
  sensors_event_t e;
  lis.getEvent(&e);
  ax = e.acceleration.x / 9.80665f;
  ay = e.acceleration.y / 9.80665f;
  az = e.acceleration.z / 9.80665f;

  float m = sqrtf(ax * ax + ay * ay + az * az);

  // Tap detection inputs, taken before this sample changes the smoothed motion
  static float lastM = 1.0f;
  jerk = fabsf(m - lastM);
  lastM = m;
  calm = motion < TAP_MAX_MOTION;

  // Motion: how far total acceleration is from plain 1g, smoothed
  float raw = fabsf(m - 1.0f);
  motion += 0.15f * (raw - motion);

  // Lean angle from gravity. fabsf(az) makes it work whether the sensor faces up or down.
  float lat = LEAN_USE_Y ? ay : ax;
  float angle = LEAN_SIGN * atan2f(lat, fabsf(az)) * 57.29578f;
  leanDeg += 0.15f * (angle - leanDeg);

  // Acceleration along the board. A slow average is subtracted so hills/pitch don't count.
  static float lngSlow = 0;
  float lng = LONG_SIGN * (LEAN_USE_Y ? ax : ay);
  lngSlow += 0.002f * (lng - lngSlow);
  longG += 0.1f * ((lng - lngSlow) - longG);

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

void setMode(Mode m, uint32_t now) {
  mode = m;
  modeFlashStart = now;
  Serial.printf("Mode -> %d\n", (int)mode);
}

void nextMode(uint32_t now) {
  setMode((Mode)((mode + 1) % NUM_MODES), now);
}

// Software double-tap: two sudden accel spikes within TAP_WINDOW_MS, while the board is calm.
void checkDoubleTap(uint32_t now) {
  static uint32_t firstTap = 0, lastSpike = 0;

  if (firstTap && now - firstTap > TAP_WINDOW_MS) firstTap = 0;    // first tap timed out
  if (airborne) return;

  if (jerk > TAP_JERK_G && now - lastSpike > TAP_DEBOUNCE_MS) {
    lastSpike = now;
    Serial.printf("Spike: jerk %.2f g  calm=%d\n", jerk, (int)calm);
    if (!calm) return;                                             // riding vibration, ignore

    if (firstTap && now - lastTap > TAP_COOLDOWN_MS) {
      firstTap = 0;
      lastTap = now;
      nextMode(now);
    } else if (!firstTap) {
      firstTap = now;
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
  fillTail(ends);
}

void fxLanding(uint32_t now) {
  uint32_t el = now - landTime;
  int noseC = (NOSE_START + NOSE_END) / 2;
  int tailC = TAIL_C;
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

// Distance (in LEDs) from this LED to the nearest end of the board (nose or tail)
static int endDist(int i) {
  int a = circDist(i, NOSE_C), b = circDist(i, TAIL_C);
  return a < b ? a : b;
}

// FIRE: Fire2012-style flames that start at the nose and tail and burn toward the sides.
void renderFire() {
  static uint8_t heat[NUM_LEDS / 2 + 2];
  static int H = 0;                                       // number of heat cells needed
  if (!H) {
    for (int i = 0; i < NUM_LEDS; i++) { int d = endDist(i) + 1; if (d > H) H = d; }
  }
  float mn = constrain(motion / MOTION_FULL, 0.0f, 1.0f);
  int cooling = 20 - (int)(8 * mn);                       // harder riding = taller flames
  uint8_t sparking = 90 + (uint8_t)(140 * mn);

  for (int k = 0; k < H; k++) heat[k] = qsub8(heat[k], random8(0, ((cooling * 10) / H) + 2));
  for (int k = H - 1; k >= 2; k--) heat[k] = (heat[k - 1] + heat[k - 2] + heat[k - 2]) / 3;
  if (random8() < sparking) {
    int y = random8(3);
    heat[y] = qadd8(heat[y], random8(160, 255));
  }
  for (int i = 0; i < NUM_LEDS; i++) leds[i] = HeatColor(heat[endDist(i)]);
}

// THE FUZZ: alternating side strobes
void renderRedBlue(uint32_t now) {
  uint32_t t = now % 600;
  bool flash = (t % 100) < 50;
  bool leftPhase = t < 300;
  CRGB c = leftPhase ? CRGB::Red : CRGB::Blue;
  fill_solid(leds, NUM_LEDS, CRGB::Black);
  if (flash) {
    fillZone(leftPhase ? LEFT_START : RIGHT_START, leftPhase ? LEFT_END : RIGHT_END, c);
    fillZone(NOSE_START, NOSE_END, c);
    fillTail(c);
  }
}

// ROAD: white headlight, amber sides, red tail that brightens (and strobes if hard) when braking
void renderRoad(uint32_t now) {
  fill_solid(leds, NUM_LEDS, CRGB(40, 18, 0));
  fillZone(NOSE_START, NOSE_END, CRGB(220, 220, 200));
  bool brake = longG < -BRAKE_G;
  bool hard  = longG < -2 * BRAKE_G;
  uint8_t v = 150;
  if (brake) v = 255;
  if (hard && ((now / 60) % 2)) v = 0;                    // strobe on hard braking
  fillTail(CRGB(v, 0, 0));
}

// STARS: random twinkles, more of them the faster you go
void renderStars() {
  float mn = constrain(motion / MOTION_FULL, 0.0f, 1.0f);
  fadeToBlackBy(leds, NUM_LEDS, 18);
  uint8_t chance = 25 + (uint8_t)(200 * mn);
  if (random8() < chance) leds[random16(NUM_LEDS)] = CHSV(random8(130, 200), random8(0, 150), 255);
  if (random8() < chance / 2) leds[random16(NUM_LEDS)] = CRGB::White;
}

// OCEAN / AURORA: noise flowing through a color palette, faster with motion
CRGBPalette16 oceanPal = OceanColors_p;
DEFINE_GRADIENT_PALETTE(aurora_gp) {
    0,   0,   0,   0,
   80,   0, 200,  90,
  160,   0, 150, 210,
  255, 130,   0, 220
};
CRGBPalette16 auroraPal(aurora_gp);

void renderNoise(float dt, const CRGBPalette16 &pal) {
  static float zf = 0;
  float mn = constrain(motion / MOTION_FULL, 0.0f, 1.0f);
  zf += dt * (150.0f + 1200.0f * mn);
  uint16_t z = (uint16_t)(uint32_t)zf;
  for (int i = 0; i < NUM_LEDS; i++) {
    uint8_t n = inoise8(i * 25, z);
    uint8_t idx = qsub8(n, 16);
    idx = qadd8(idx, scale8(idx, 39));
    leds[i] = ColorFromPalette(pal, idx, 255, LINEARBLEND);
  }
}

// METER: level bar from tail to nose (green -> red) with a falling peak marker
void renderMeter(float dt) {
  static float level = 0, peak = 0;
  float mn = constrain(motion / MOTION_FULL, 0.0f, 1.0f);
  level += 0.25f * (mn - level);
  if (level > peak) peak = level;
  else { peak -= 0.3f * dt; if (peak < 0) peak = 0; }

  int maxD = NUM_LEDS / 2;
  int lit = (int)(level * maxD);
  int pk  = (int)(peak * maxD);
  for (int i = 0; i < NUM_LEDS; i++) {
    int d = circDist(i, TAIL_C);
    if (d == pk && pk > 0) leds[i] = CRGB::White;
    else if (d <= lit && lit > 0) leds[i] = CHSV(96 - (uint8_t)(96 * d / maxD), 255, 255);
    else leds[i] = CRGB::Black;
  }
}

// STORM: dark moving clouds with lightning. Landings and hard riding call bolts.
void renderStorm(uint32_t now) {
  static uint32_t boltUntil = 0, nextBolt = 0, seenLand = 0;
  static int boltC = 0, boltW = 10;
  float mn = constrain(motion / MOTION_FULL, 0.0f, 1.0f);

  for (int i = 0; i < NUM_LEDS; i++) {
    uint8_t n = inoise8(i * 20, now / 12);
    leds[i] = CHSV(170 + (n >> 5), 255, 12 + (n >> 3));
  }

  bool newLanding = landTime && landTime != seenLand;
  if (newLanding || (now >= nextBolt && now >= boltUntil)) {
    seenLand = landTime;
    boltC = random16(NUM_LEDS);
    boltW = 6 + random8(14);
    boltUntil = now + 120 + random8(160);
    nextBolt = now + 400 + random16(3500 - (uint16_t)(2800 * mn));
  }

  if (now < boltUntil) {
    if (random8() < 180) {                                // flicker
      for (int k = -boltW / 2; k <= boltW / 2; k++) {
        int idx = (boltC + k + NUM_LEDS) % NUM_LEDS;
        uint8_t v = 255 - (uint8_t)(abs(k) * 255 / (boltW / 2 + 1));
        leds[idx] = CHSV(170, 60, v);
      }
    }
    for (int i = 0; i < NUM_LEDS; i++) leds[i] += CRGB(10, 10, 30);   // sky lights up
  }
}

// Modes where the idle breathing rainbow takes over when the board sits still.
// The others (party, red/blue, road, ambient scenes) look right even when stopped.
static bool usesIdle(Mode m) {
  switch (m) {
    case MODE_RIDE: case MODE_CARVE: case MODE_AIR:
    case MODE_FIRE: case MODE_METER: case MODE_STORM:
      return true;
    default:
      return false;
  }
}

void render(uint32_t now, float dt) {
  if (lightsOff) {                                        // phone "Lights off" button
    fill_solid(leds, NUM_LEDS, CRGB::Black);
    return;
  }

  // Mode change confirmation: whole strip flashes the mode's color and fades
  uint32_t since = now - modeFlashStart;
  if (modeFlashStart && since < MODE_FLASH_MS) {
    uint8_t v = 255 - (uint8_t)(since * 255 / MODE_FLASH_MS);
    fill_solid(leds, NUM_LEDS, CHSV(MODE_HUES[mode], 255, v));
    return;
  }

  bool idle = stillStart && (now - stillStart > IDLE_MS) && usesIdle(mode);
  if (idle) { renderIdle(now); return; }

  switch (mode) {
    case MODE_RIDE:  renderRide(now, dt); break;
    case MODE_CARVE: renderCarve();       break;
    case MODE_AIR:   renderAir(now);      break;
    case MODE_PARTY: renderParty(now);    break;
    case MODE_FIRE:    renderFire();                 break;
    case MODE_REDBLUE: renderRedBlue(now);           break;
    case MODE_ROAD:    renderRoad(now);              break;
    case MODE_STARS:   renderStars();                break;
    case MODE_OCEAN:   renderNoise(dt, oceanPal);    break;
    case MODE_AURORA:  renderNoise(dt, auroraPal);   break;
    case MODE_METER:   renderMeter(dt);              break;
    case MODE_STORM:   renderStorm(now);             break;
    case MODE_COLOR:   fill_solid(leds, NUM_LEDS, CRGB(customR, customG, customB)); break;
    default: break;
  }
}

// ---------- Phone control ----------

WebServer server(80);
int brightness = BRIGHTNESS;

const char PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Truman's Board</title>
<style>
  body{font-family:system-ui,sans-serif;background:#111;color:#eee;margin:0;padding:20px;text-align:center}
  h1{font-size:1.4rem;margin:0 0 20px}
  #modes{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-bottom:20px}
  button{padding:22px 8px;font-size:1.1rem;border:0;border-radius:14px;background:#2a2a2a;color:#eee}
  button.on{background:#00b894;color:#001}
  input[type=range]{width:100%;margin:10px 0 30px}
  #off{width:100%;margin-bottom:14px;background:#5a2020}
  #off.isoff{background:#d63031;color:#fff}
  a.btn{display:block;padding:18px 8px;margin-bottom:14px;font-size:1.1rem;border-radius:14px;
        background:#2a2a2a;color:#eee;text-decoration:none}
</style></head><body>
<h1>Truman's Board</h1>
<button id="off" onclick="toggleOff()">Lights off</button>
<a class="btn" href="/color">Pick a custom color</a>
<div id="modes"></div>
<div>Brightness</div>
<input id="b" type="range" min="10" max="255" oninput="set('bright='+this.value)">
<script>
let built=false, isOff=false;
function toggleOff(){set('off='+(isOff?0:1));}
function show(s){
  isOff=!!s.off;
  const ob=document.getElementById('off');
  ob.className=isOff?'isoff':'';
  ob.textContent=isOff?'Lights are OFF - tap to turn on':'Lights off';
  const box=document.getElementById('modes');
  if(!built){
    s.names.forEach((n,i)=>{
      const b=document.createElement('button');
      b.id='m'+i;b.textContent=n;b.onclick=()=>set('mode='+i);box.appendChild(b);
    });
    built=true;
  }
  s.names.forEach((n,i)=>document.getElementById('m'+i).className=(!isOff&&s.mode==i)?'on':'');
  document.getElementById('b').value=s.bright;
}
function set(q){fetch('/set?'+q).then(r=>r.json()).then(show);}
set('');
</script></body></html>
)rawliteral";

// Second page: pick one solid color from a spectrum (hue left-right, white at top, black at bottom)
const char PAGE_COLOR[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Truman's Board - Color</title>
<style>
  body{font-family:system-ui,sans-serif;background:#111;color:#eee;margin:0;padding:20px;text-align:center}
  h1{font-size:1.4rem;margin:0 0 16px}
  canvas{width:100%;height:300px;border-radius:14px;touch-action:none;display:block}
  #sw{height:50px;border-radius:14px;margin:14px 0;background:#00c8ff}
  .row{display:grid;grid-template-columns:repeat(5,1fr);gap:8px;margin-bottom:14px}
  .row button{height:44px;border:0;border-radius:10px}
  a.btn{display:block;padding:18px 8px;margin-top:14px;font-size:1.1rem;border-radius:14px;
        background:#2a2a2a;color:#eee;text-decoration:none}
  input[type=range]{width:100%;margin:10px 0 20px}
</style></head><body>
<h1>Pick a color</h1>
<canvas id="c" width="360" height="300"></canvas>
<div id="sw"></div>
<div class="row" id="presets"></div>
<div>Brightness</div>
<input id="b" type="range" min="10" max="255" oninput="fetch('/set?bright='+this.value)">
<a class="btn" href="/">Back to modes</a>
<script>
const c=document.getElementById('c'),x=c.getContext('2d'),sw=document.getElementById('sw');
for(let i=0;i<c.width;i++){
  const g=x.createLinearGradient(0,0,0,c.height);
  g.addColorStop(0,'#fff');g.addColorStop(0.5,'hsl('+(i/c.width*360)+',100%,50%)');g.addColorStop(1,'#000');
  x.fillStyle=g;x.fillRect(i,0,1,c.height);
}
let last=0,timer=null;
function send(r,g,b){
  sw.style.background='rgb('+r+','+g+','+b+')';
  const url='/set?r='+r+'&g='+g+'&b='+b,now=Date.now();
  clearTimeout(timer);
  if(now-last>80){last=now;fetch(url);}
  else timer=setTimeout(()=>{last=Date.now();fetch(url);},90);
}
function pick(e){
  const rc=c.getBoundingClientRect();
  const px=Math.min(c.width-1,Math.max(0,Math.floor((e.clientX-rc.left)*c.width/rc.width)));
  const py=Math.min(c.height-1,Math.max(0,Math.floor((e.clientY-rc.top)*c.height/rc.height)));
  const d=x.getImageData(px,py,1,1).data;send(d[0],d[1],d[2]);
}
let down=false;
c.addEventListener('pointerdown',e=>{down=true;c.setPointerCapture(e.pointerId);pick(e);});
c.addEventListener('pointermove',e=>{if(down)pick(e);});
c.addEventListener('pointerup',()=>{down=false;});
[[255,255,255],[255,0,0],[255,100,0],[255,220,0],[0,255,0],
 [0,255,200],[0,120,255],[0,0,255],[160,0,255],[255,0,140]].forEach(v=>{
  const b=document.createElement('button');
  b.style.background='rgb('+v+')';b.onclick=()=>send(v[0],v[1],v[2]);
  document.getElementById('presets').appendChild(b);
});
fetch('/set').then(r=>r.json()).then(s=>{document.getElementById('b').value=s.bright;});
</script></body></html>
)rawliteral";

void handleRoot() { server.send_P(200, "text/html", PAGE); }
void handleColor() { server.send_P(200, "text/html", PAGE_COLOR); }

void handleSet() {
  if (server.hasArg("mode")) {
    int m = server.arg("mode").toInt();
    if (m >= 0 && m < NUM_MODES) {
      setMode((Mode)m, millis());
      lightsOff = false;                                  // picking a mode turns the lights back on
    }
  }
  if (server.hasArg("r") && server.hasArg("g") && server.hasArg("b")) {
    customR = constrain(server.arg("r").toInt(), 0, 255);
    customG = constrain(server.arg("g").toInt(), 0, 255);
    customB = constrain(server.arg("b").toInt(), 0, 255);
    if (mode != MODE_COLOR) setMode(MODE_COLOR, millis());   // one confirmation flash, none while dragging
    lightsOff = false;
  }
  if (server.hasArg("off")) {
    lightsOff = server.arg("off").toInt() != 0;
    Serial.printf("Lights %s\n", lightsOff ? "off" : "on");
  }
  if (server.hasArg("bright")) {
    brightness = constrain(server.arg("bright").toInt(), 10, 255);
    FastLED.setBrightness(brightness);
  }
  String json = String("{\"mode\":") + (int)mode + ",\"bright\":" + brightness + ",\"off\":" + (lightsOff ? 1 : 0) + ",\"names\":[";
  for (int i = 0; i < NUM_MODES; i++) {
    if (i) json += ",";
    json += String("\"") + MODE_NAMES[i] + "\"";
  }
  json += "]}";
  server.send(200, "application/json", json);
}

void startOTA() {
  ArduinoOTA.setHostname("truman-board");
  ArduinoOTA.setPassword(OTA_PASSWORD);
  ArduinoOTA.onStart([]() {
    FastLED.clear(true);                                  // blank the strip during the upload
    Serial.println("OTA update starting");
  });
  ArduinoOTA.onEnd([]() { Serial.println("OTA update done, rebooting"); });
  ArduinoOTA.onError([](ota_error_t e) { Serial.printf("OTA error %u\n", (unsigned)e); });
  ArduinoOTA.begin();
}

void startWeb() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  server.on("/", handleRoot);
  server.on("/color", handleColor);
  server.on("/set", handleSet);
  server.begin();
  Serial.printf("Wi-Fi: join \"%s\", then open http://%s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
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
    lis.setDataRate(LIS3DH_DATARATE_400_HZ);   // fast enough to catch short tap spikes
    sensorOk = true;
    Serial.println("LIS3DH found");
  } else {
    Serial.println("LIS3DH NOT found - running PARTY mode only");
    mode = MODE_PARTY;
  }

  startWeb();
  startOTA();
}

void loop() {
  static uint32_t lastSensor = 0, lastFrame = 0;
  uint32_t now = millis();

  server.handleClient();
  ArduinoOTA.handle();

  if (sensorOk && now - lastSensor >= SENSOR_MS) {
    lastSensor = now;
    updateSensor(now);
#if ENABLE_TAP_MODE
    checkDoubleTap(now);
#endif
  }

  if (now - lastFrame >= FRAME_MS) {
    float dt = (now - lastFrame) / 1000.0f;
    if (dt > 0.1f) dt = 0.1f;
    lastFrame = now;
    render(now, dt);
    FastLED.show();
  }
}
