# Wiring

Skateboard LED lights: ESP32 (38-pin dev board) + Adafruit LIS3DH accelerometer + WS2812B strip,
powered from a USB power bank (5 V, 3 A).

## Pin connections

### LED strip (WS2812B, 5 V)

| Strip wire | Connects to | Notes |
|---|---|---|
| **DIN** (data in) | ESP32 **GPIO 18**, through a **330 ohm** resistor | Put the resistor close to the first LED. Use the end of the strip where the arrows point away from. |
| **5V** | Power bank 5 V rail | Not from the ESP32's 3V3 pin. |
| **GND** | Common ground | |

Add a **1000 uF capacitor** across the strip's 5 V and GND at the power input
(the stripe on the can marks the negative leg).

### LIS3DH accelerometer (I2C)

| LIS3DH pin | ESP32 pin | Notes |
|---|---|---|
| **VIN** | **3V3** | Use 3V3, not 5 V. |
| **GND** | **GND** | |
| **SCL** | **GPIO 22** | I2C clock |
| **SDA** | **GPIO 21** | I2C data |
| **INT** | **GPIO 27** | Optional. Wired, but the current sketch does not use it (tap detection is done in software and is off by default). |
| SDO | leave unconnected | I2C address `0x18`. Tie to 3V3 for `0x19`. |
| CS | leave unconnected | Only used for SPI. |
| 3Vo | leave unconnected | Output from the breakout's regulator. |

The sketch tries both addresses (`0x18`, `0x19`). If the sensor is not found, check the ground first,
then SDA/SCL. The `i2c_scan/` sketch lists every device on the bus.

### Summary

| ESP32 pin | Goes to |
|---|---|
| GPIO 18 | LED strip DIN (via 330 ohm) |
| GPIO 21 | LIS3DH SDA |
| GPIO 22 | LIS3DH SCL |
| GPIO 27 | LIS3DH INT (optional) |
| 3V3 | LIS3DH VIN |
| VIN / 5V | Power bank 5 V |
| GND | Common ground |

Avoid GPIO 6-11 (flash), 34/35/36/39 (input only), and 0/2/12/15 (boot pins) for new connections.

## Power

```
Power bank USB-A
   |
   +-- 5V --+--------------> LED strip 5V
   |        +-- 1000 uF cap (+) ... (-) to GND
   |        +--------------> ESP32 VIN pin (5 V)
   |
   +-- GND -+--------------> LED strip GND
            +--------------> ESP32 GND
            +--------------> LIS3DH GND
```

- Tie **all grounds together**: power bank, strip, ESP32, and accelerometer.
- Use wire of about 22 AWG or thicker for the 5 V and GND runs.
- The power bank is 3 A. The ESP32 with Wi-Fi uses about 0.4 A, so the LED power cap
  (`MAX_MILLIAMPS` in `truman_board/truman_board.ino`) should stay at about 2300 mA or less.
- Some power banks shut off when the current draw is very low. If yours does, use one with an
  "always on" mode.

## Uploading code

- **First upload: USB cable.** Do not have the power bank's 5 V connected to VIN while the
  ESP32 is plugged into a computer. Many boards have no diode between the two.
- **After that: Wi-Fi (OTA).** Join the board's Wi-Fi network, then pick the `truman-board`
  network port in the Arduino IDE under Tools > Port. Wi-Fi and OTA passwords are set in the
  config block at the top of `truman_board/truman_board.ino`.
- Board setting: **ESP32 Dev Module**, default partition scheme (needs OTA space).
- If the upload times out at "Connecting......", hold the **BOOT** button on the board.

## Phone control

The board makes its own Wi-Fi network (`AP_SSID` in the sketch). Join it on the phone and open
`http://192.168.4.1` for the mode buttons and the brightness slider.

## Strip layout

The strip runs as one loop around the board's edge, wired to a single data pin. Zones (left, right,
nose, tail) are index ranges set in the sketch (`LEFT_START` ... `NOSE_END`). The values in the
sketch are placeholders until the strip is cut and mounted.

## Enclosures

OpenSCAD sources are in `case/`, with exported STLs in `case/stl/`.

- `electronics_box.scad`: box for the 5 x 7 cm PCB. Four M3 x 25 screws hold both the lid and the board.
- `battery_sleeve.scad`: sleeve for the power bank with a flexing latch.
