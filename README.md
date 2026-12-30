# Battery-Powered Pressure Monitor Node (ATmega328P)

Bare-metal register-level firmware for an **ATmega328P (Arduino Uno / Wokwi simulator)** battery-powered pressure monitor node. Zero Arduino core functions (`analogRead`, `delay`, `Serial`, `Wire`, `LiquidCrystal`, `tone`, `digitalWrite`, `millis`, etc.) are used — every peripheral is controlled directly via `avr-libc` hardware registers.

---

## 1. Features & Hardware Components

- **Pressure Sensor Input (`A0` / `PC0` / `ADC0`)**: Potentiometer mapped linearly from `0` to `450 kPa` using direct ADC registers (`ADMUX`, `ADCSRA`, `DIDR0`, `PRR`).
- **1 Hz Wakeup & Power-Down Sleep**: Watchdog Timer (`WDTCSR` in Interrupt Mode: `WDIE=1`, `WDE=0`, `~1.0 s`) wakes the MCU from `SLEEP_MODE_PWR_DOWN` with Brown-Out Detector disabled during sleep (`sleep_bod_disable()`).
- **Local I2C Display (`A4` `SDA`, `A5` `SCL`)**: `16×2` I2C LCD (`PCF8574 @ 0x27`) driven through bare-metal ATmega328P TWI registers (`TWBR`, `TWSR`, `TWDR`, `TWCR`) showing live pressure (`kPa`), alarm reason, countdown to next periodic TX, and packet sequence number.
- **Low-Pressure Indicator LED (`D4` / `PD4` + `220 Ω`)**: Red indicator LED lights up whenever a low-pressure or rapid-drop alarm is active and stays latched until pressure rises above `190 kPa`.
- **Audible Piezo Buzzer (`D3` / `PD3` / `OC2B`)**: Driven by hardware **Timer2 CTC mode** (`~1984 Hz` square wave) to emit a `350 ms` alarm tone on every 1 s wakeup while an alarm is active, then gates Timer2 off before returning to `PWR_DOWN`.
- **UART Binary Telemetry (`D1` / `PD1`, `9600 baud, 8N1`)**: Sends an 8-byte binary packet every `30 seconds`, or **immediately** when:
  - Pressure drops **below `180 kPa`** (low-pressure alarm raised; cleared only **above `190 kPa`**), or
  - Pressure falls by **more than `20 kPa`** between two consecutive 1-second samples.
- **PC Receiver Script (`receiver.py`)**: Decodes the 8-byte binary packets, checks `CRC-8/SMBus`, rejects corrupted frames, and counts missed packets via the 16-bit sequence counter.

---

## 2. How to Run

### Option A: Wokwi Simulator
1. Open [Wokwi Arduino Uno](https://wokwi.com/projects/new/arduino-uno) (or import `wokwi-pressure-monitor/`).
2. Load `sketch.ino` and `diagram.json`.
3. Click **Start the simulation**.
4. Adjust the potentiometer (`pot1` on `A0`):
   - Default `568` (`250 kPa`): LCD shows `P:250 kPa NORMAL`, LED off, buzzer silent, packet sent every `30 s`.
   - Turn below `409` (`< 180 kPa`, e.g., `360` = `158 kPa`): Immediate UART alarm packet, LCD shows `P:158 kPa !ALARM` / `LOW<180`, Red LED turns ON, and Buzzer sounds (`♪`).
   - Turn into `180–190 kPa` (`409–432`, e.g., `421` = `185 kPa`): LCD shows `HLD<=190`; Red LED and Buzzer stay latched until pressure exceeds `190 kPa`.
   - Turn sharply down by `> 20 kPa` in 1 s (e.g., `330 kPa -> 229 kPa`): Immediate `RAPID_DROP` UART packet (`flags = 0x06`), `!DROP!` display, LED + buzzer alert.

### Option B: Receiver Script Self-Test
```bash
python3 receiver.py --demo
```

### Option C: Real Hardware (`avr-gcc` + `avrdude`)
```bash
avr-gcc -mmcu=atmega328p -DF_CPU=16000000UL -Os -Wall -Wextra -std=c11 sketch.ino -x c -o firmware.elf
avr-objcopy -O ihex -R .eeprom firmware.elf firmware.hex
avrdude -c arduino -p m328p -P /dev/ttyUSB0 -b 115200 -U flash:w:firmware.hex:i
```

---

## 3. 8-Byte Packet Layout (`9600 baud, 8N1`)

All multi-byte fields use **big-endian** byte order.

| Offset | Field | Type | Value / Encoding | Description |
|---:|---|---|---|---|
| `0` | `START_BYTE` | `uint8_t` | `0xAA` | Frame start marker |
| `1` | `DEVICE_ID` | `uint8_t` | `0x01` | Node identifier |
| `2` | `PRESSURE_MSB` | `uint16_t` | `0..450` | Pressure in kPa (high byte) |
| `3` | `PRESSURE_LSB` | `uint16_t` | `0..450` | Pressure in kPa (low byte) |
| `4` | `STATUS_FLAGS` | `uint8_t` | Bitmask | Bit 0 (`0x01`): `LOW_PRESSURE` (`<180` / `>190`)<br>Bit 1 (`0x02`): `RAPID_DROP` (`>20 kPa/s`)<br>Bit 2 (`0x04`): `ALARM_PACKET` (`1`=immediate, `0`=periodic) |
| `5` | `SEQ_MSB` | `uint16_t` | `0..65535` | Packet sequence number (high byte) |
| `6` | `SEQ_LSB` | `uint16_t` | `0..65535` | Packet sequence number (low byte) |
| `7` | `CRC8` | `uint8_t` | `CRC-8/SMBus` | Polynomial `0x07`, init `0x00`, over Bytes `0..6` |

### Verified Packets Captured from Wokwi
- `AA 01 00 9E 07 00 00 D5` -> `158 kPa`, `LOW_PRESSURE | RAPID_DROP | ALARM_PACKET`, `seq = 0`, `CRC = 0xD5`
- `AA 01 00 9E 01 00 01 AF` -> `158 kPa`, `LOW_PRESSURE` (30 s periodic), `seq = 1`, `CRC = 0xAF`
- `AA 01 00 B9 01 00 02 0A` -> `185 kPa`, `LOW_PRESSURE` (hysteresis hold `<= 190`), `seq = 2`, `CRC = 0x0A`
- `AA 01 00 E5 06 00 03 0F` -> `229 kPa`, `RAPID_DROP | ALARM_PACKET` (`330 -> 229 kPa`), `seq = 3`, `CRC = 0x0F`
- `AA 01 00 E5 00 00 04 67` -> `229 kPa`, `NORMAL` (30 s periodic), `seq = 4`, `CRC = 0x67`

---

## 4. Power Optimization Extension & Average Current Estimate

Reference: **Microchip ATmega328P Datasheet (DS40002061B)**, Section 35.1 (*Typical Characteristics*).

| Optimization | Register / Change | Before | After | Estimated Saving |
|---|---|---|---|---|
| **Power-Down Sleep** | `SMCR` (`SLEEP_MODE_PWR_DOWN`) | ~9.2 mA active | ~6.0 µA (WDT on, BOD off) | **~9.19 mA** vs active |
| **Disable ADC before sleep** | `ADCSRA = 0` + `PRR \|= (1<<PRADC)` | ~250 µA in sleep | 0 µA ADC bias | **~250 µA** |
| **Disable BOD in sleep** | `sleep_bod_disable()` (`BODS`/`BODSE`) | ~20–25 µA in sleep | 0 µA BOD in sleep | **~20 µA** |
| **Analog Comparator & `ADC0D` off** | `ACSR = (1<<ACD)`, `DIDR0 = (1<<ADC0D)` | ~30–70 µA | 0 µA | **~50 µA** |
| **Peripheral Clock Gating (`PRR`)** | Gate `PRTWI`, `PRTIM0/1/2`, `PRSPI`, `PRUSART0`, `PRADC` | ~9.2 mA active | ~7.0 mA active | **~2.2 mA** active |
| **GPIO Pull-ups & Idle State** | Input pull-ups on unused pins; `PD1` HIGH | Floating pin leakage | 0 µA | **~1–3 mA** |

### Bare-Node Average Current Budget (MCU Core Only, Headless Telemetry Mode)
1. **Sleep floor** (WDT on, BOD off, @ 5 V): `6.0 µA` (Datasheet Fig. 35-10/35-11: ~4.2 µA @ 3 V, ~6.0 µA @ 5 V).
2. **1 Hz ADC wake**: `38` ADC clocks @ `125 kHz` + math ≈ `0.35 ms` @ `7.0 mA` -> `7000 × 0.00035 = 2.45 µA`.
3. **30 s UART TX**: `8.33 ms` @ `7.0 mA` every `30 s` -> `7000 × (8.33 / 30000) = 1.94 µA`.
- **Total Bare MCU (`5 V, 16 MHz`)**: `6.0 + 2.45 + 1.94 = 10.4 µA`
- **3.0 V Coin-Cell Target (`3.0 V, 8 MHz` internal RC)**: `4.2 µA` sleep + `~1.1 µA` ADC + `~0.9 µA` UART ≈ **`6.2 µA`** average (>3 years theoretical on `220 mAh` CR2032, limited in practice by battery self-discharge).

*(Note: When the 16×2 LCD backlight and continuous alarm buzzer/LED are active for local bench testing, they add ~15–25 mA during display/alarm; on the 3 V battery version, the LCD is optional/MOSFET-switched or omitted in headless mode.)*

---

## 5. 3 V Coin-Cell Hardware Schematic & Part Justification

See [diagrams/coin_cell_schematic.svg](diagrams/coin_cell_schematic.svg) and [docs/ABCRL_Pressure_Monitor_Report.pdf](docs/ABCRL_Pressure_Monitor_Report.pdf):
1. **ATmega328P at `8 MHz` Internal RC (`3.0 V`)**: The datasheet Safe Operating Area requires `>= 3.78 V` for `16 MHz`. Running at `8 MHz` (or `1 MHz`) internal RC allows safe operation from `3.0 V` down to `2.4 V` with zero external crystal load or startup delay.
2. **CR2032 + `100 µF` Bulk Cap + `100 nF` Ceramic Caps**: A CR2032 has `~10–30 Ω` internal ESR. A `100 µF` low-ESR bulk capacitor supplies brief ADC/UART/buzzer current pulses without brown-out voltage droop, while `100 nF` caps near `VCC`, `AVCC`, and `AREF` suppress high-frequency noise.
3. **GPIO-Switched Sensor Divider (`PD5`)**: Instead of connecting the `10 kΩ` potentiometer/bridge permanently across `3.0 V` (`300 µA` continuous waste), powering the top from `PD5` limits divider current to the `< 0.5 ms` ADC sample window (`~0.15 µA` average).
4. **I2C Pull-ups (`4.7 kΩ` on `SDA`/`SCL`) & Alarm Indicators**: `4.7 kΩ` gives crisp `100 kHz` edges (`~0.64 mA` sink at `3 V`); `PD4` drives a red LED via `470 Ω` (`~2 mA`) and `PD3` drives a passive piezo buzzer.

---

## 6. Known Problems, Simulator Limitations & Hardware Verification

1. **Sleep current not simulated in Wokwi**: Wokwi models logic and timers (`WDT`, `ADC`, `TWI`, `USART0`, `Timer2`) accurately, but does not measure microamp `BODS`/`PRR`/`PWR_DOWN` current draw.
2. **Uno Board Quiescent Draw**: A physical Arduino Uno wastes `~35–50 mA` in its `ATmega16U2`, LDO, and `ON` LED; true microamp operation requires a bare ATmega328P or modified Pro Mini.
3. **WDT Oscillator Drift**: The internal `128 kHz` WDT RC oscillator varies by `~±10%` across temperature/voltage; use an external `32.768 kHz` crystal on `Timer2` if exact wall-clock timing is required.
4. **Hardware Verification Plan**: Measure current on a bare ATmega328P with a **Nordic Power Profiler Kit II (PPK2)** or `10 Ω` shunt + oscilloscope (`0.35 ms` ADC pulse, `8.33 ms` UART burst, `~4–6 µA` sleep floor), and verify `9600 8N1` framing with a logic analyzer.

---

## 7. Repository Contents & AI Usage Disclosure

- `sketch.ino`: Bare-metal ATmega328P firmware (ADC, WDT, Power-Down, TWI LCD, Timer2 Buzzer, LED, UART + CRC-8).
- `diagram.json`: Wokwi circuit configuration (Uno, Potentiometer, I2C LCD1602, Piezo Buzzer, Red LED + 220 Ω).
- `receiver.py`: Python UART packet decoder, CRC-8 checker, and missed-packet counter.
- `WRITTEN_ANSWERS.md`: Simple English answers to all 5 written questions.
- `screenshots/`: Captured Wokwi simulation screenshots (Normal, Low Alarm, Hysteresis + Buzzer, Cleared).
- `diagrams/`: Vector circuit wiring diagram, 3 V coin-cell schematic, packet & timing diagrams.
- `docs/ABCRL_Pressure_Monitor_Report.pdf`: Complete compiled PDF report (also saved in `/sdcard/Documents/`).

**AI Usage Disclosure**: AI tools were used to cross-check ATmega328P register sequences (`WDTCSR` timed unlock, `sleep_bod_disable()`, `TWBR`/`TWCR` TWI sequence, `Timer2` CTC `OC2B` setup, `TXC0` completion wait), automate Wokwi browser testing/screenshot capture, generate vector schematics, and draft/format documentation. All code, register settings, and calculations were verified line-by-line against the ATmega328P datasheet and Wokwi simulation.
