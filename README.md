# Battery-Powered Pressure Monitor Node (ATmega328P)

Bare-metal register-level firmware for an ATmega328P (Arduino Uno / Wokwi simulator) battery-powered pressure monitor node. Zero Arduino core functions (`analogRead`, `delay`, `Serial`, `millis`, etc.) are used—all peripherals are driven directly through `avr-libc` registers.

## Features Implemented

- **Direct Register Control (`sketch.ino`)**:
  - **ADC (`ADMUX`, `ADCSRA`, `DIDR0`, `PRR`)**: Samples potentiometer on `A0` (`PC0` / `ADC0`) using `AVcc` reference and prescaler `128` (`125 kHz` ADC clock at `16 MHz`), scaled linearly to `0–450 kPa`. Performs a dummy S&H settle conversion after power-up and disables `ADEN` + gates `PRADC` before sleeping.
  - **1 Hz Wakeup & Power-Down Sleep (`WDTCSR`, `SMCR`, `MCUCR`, `ACSR`, `PRR`)**: Watchdog Timer configured in Interrupt Mode (`WDIE=1`, `WDE=0`, `1.0 s` timeout). MCU remains in `SLEEP_MODE_PWR_DOWN` with Brown-Out Detector disabled (`BODS`/`BODSE` via `sleep_bod_disable()`) between 1-second samples.
  - **UART Telemetry (`UBRR0H/L`, `UCSR0A/B/C`, `UDR0`)**: Transmits an 8-byte binary frame at `9600 baud, 8N1` every `30 seconds` (or immediately on alarm). Polls `TXC0` (Transmit Complete) before disabling `TXEN0` and entering Power-Down sleep.
- **Alarm & Hysteresis Logic**:
  - **Low-pressure alarm**: Raised when `pressure < 180 kPa`; cleared only when `pressure > 190 kPa` (10 kPa hysteresis band prevents chattering).
  - **Rapid-drop alarm**: Raised when pressure drops by `> 20 kPa` between two consecutive 1-second samples (`prev_pressure - pressure > 20`).
  - **Immediate transmission**: Fires immediately on low-pressure alarm assertion (`0 -> 1` transition) or any rapid-drop event; persistent low-pressure state continues to be reported in `STATUS_FLAGS` on every 30-second periodic packet until cleared above `190 kPa` (avoiding continuous 1 Hz UART battery drain).

---

## How to Run

### Option 1: Wokwi Simulator (Recommended)
1. Open [Wokwi Arduino Uno](https://wokwi.com/projects/new/arduino-uno) (or import `wokwi-pressure-monitor.zip`).
2. Replace `sketch.ino` and `diagram.json` with the files in this repository.
3. Click **Start the simulation** (`F5`).
4. Turn the potentiometer (`pot1`) wired to `A0`:
   - Initial value (`568`) ≈ `250 kPa` (normal). Wait 30 s to observe periodic packet on UART.
   - Turn below `409` (`< 180 kPa`) or turn sharply down (`> 20 kPa/s` drop) to observe immediate alarm packets.
   - Turn back into `180–190 kPa` (`409–432`) and verify `FLAG_LOW_PRESSURE` remains latched until exceeding `190 kPa` (`> 432`).

### Option 2: Real Hardware (`avr-gcc` + `avrdude`)
```bash
avr-gcc -mmcu=atmega328p -DF_CPU=16000000UL -Os -Wall -Wextra -std=c11 sketch.ino -x c -o firmware.elf
avr-objcopy -O ihex -R .eeprom firmware.elf firmware.hex
avrdude -c arduino -p m328p -P /dev/ttyUSB0 -b 115200 -U flash:w:firmware.hex:i
```
*(Or open `sketch.ino` directly in Arduino IDE 2.x targeting **Arduino Uno**.)*

---

## 8-Byte Packet Layout (`9600 baud, 8N1`)

All multi-byte fields are **big-endian** (network byte order).

| Byte Offset | Field | Type | Value / Encoding | Description |
|---:|---|---|---|---|
| `0` | `START_BYTE` | `uint8_t` | `0xAA` | Frame synchronization header |
| `1` | `DEVICE_ID` | `uint8_t` | `0x01` | Node identifier |
| `2` | `PRESSURE_MSB` | `uint16_t` | `0..450` | Pressure in kPa (high byte) |
| `3` | `PRESSURE_LSB` | `uint16_t` | `0..450` | Pressure in kPa (low byte) |
| `4` | `STATUS_FLAGS` | `uint8_t` | Bitmask | Bit 0 (`0x01`): `LOW_PRESSURE` latched (`<180` / `>190`)<br>Bit 1 (`0x02`): `RAPID_DROP` (`>20 kPa/s`)<br>Bit 2 (`0x04`): `ALARM_PACKET` (`1`=immediate, `0`=30s periodic)<br>Bits 3–7: Reserved (`0`) |
| `5` | `SEQ_MSB` | `uint16_t` | `0..65535` | Monotonic packet sequence counter (high byte) |
| `6` | `SEQ_LSB` | `uint16_t` | `0..65535` | Monotonic packet sequence counter (low byte) |
| `7` | `CRC8` | `uint8_t` | `CRC-8/SMBus` | Polynomial `0x07`, init `0x00`, MSB-first over Bytes `0..6` |

### Example Captured Packets (Verified in Wokwi)
- **Boot low-pressure alarm at `0 kPa`**:
  `AA 01 00 00 05 00 00 91`
  (`pressure = 0 kPa`, `flags = 0x05 = LOW_PRESSURE | ALARM_PACKET`, `seq = 0`, `CRC = 0x91`)
- **Rapid-drop alarm from `264 kPa` to `220 kPa`**:
  `AA 01 00 DC 06 00 02 07`
  (`pressure = 0x00DC = 220 kPa`, `flags = 0x06 = RAPID_DROP | ALARM_PACKET`, `seq = 2`, `CRC = 0x07`)
- **Combined low + rapid-drop alarm at `172 kPa`**:
  `AA 01 00 AC 07 00 03 59`
  (`pressure = 0x00AC = 172 kPa`, `flags = 0x07 = LOW_PRESSURE | RAPID_DROP | ALARM_PACKET`, `seq = 3`, `CRC = 0x59`)

---

## Power Optimization Extension & Average Current Estimate

Reference: **Microchip ATmega328P Datasheet (DS40002061B)**, Section 35.1 (*Typical Characteristics*).

### Optimizations Implemented & Estimated Savings

| Technique | Register / Action | Baseline Draw | Optimized Draw | Estimated Saving |
|---|---|---|---|---|
| **Power-Down Sleep** | `SMCR = (1<<SM1)` (`SLEEP_MODE_PWR_DOWN`) | ~9.2 mA Active / ~1.7 mA Idle (@ 5 V, 16 MHz) | ~6.0 µA (WDT running, BOD off) | **~9.19 mA** vs Active |
| **Disable ADC before sleep** | `ADCSRA = 0` + `PRR \|= (1<<PRADC)` | ~250 µA extra in sleep if `ADEN=1` | 0 µA ADC bias | **~250 µA** |
| **Disable BOD during sleep** | `sleep_bod_disable()` (`MCUCR` `BODS`/`BODSE`) | ~20–25 µA BOD in sleep | 0 µA BOD in sleep | **~20 µA** |
| **Disable Analog Comparator & `ADC0` digital buffer** | `ACSR = (1<<ACD)`, `DIDR0 = (1<<ADC0D)` | ~30–70 µA | 0 µA | **~50 µA** |
| **Peripheral Clock Gating (`PRR`)** | Gate `PRTIM0/1/2`, `PRSPI`, `PRTWI`, `PRUSART0` | ~9.2 mA active | ~7.0 mA active | **~2.2 mA** during wake |
| **GPIO Pull-ups & LED Off** | `PB5` output LOW, unused pins pull-up, `PD1` HIGH | ~2–3 mA LED + floating leakage | 0 µA | **~2–3 mA** |

### Average Current Budget (Bare ATmega328P @ 5 V, 16 MHz)

1. **Power-Down sleep floor** (WDT on, BOD disabled):
   `I_sleep ≈ 6.0 µA` (Datasheet Fig. 35-10 / 35-11: ~4.2 µA @ 3 V, ~6 µA @ 5 V).
2. **1 Hz ADC wake window**:
   Dummy conversion (`25` ADC clocks) + measurement (`13` ADC clocks) = `38` ADC clocks @ `125 kHz` = `304 µs` + ~46 µs wake/math ≈ `0.35 ms` @ `7.0 mA`:
   `I_adc_avg = 7000 µA × (0.35 ms / 1000 ms) = 2.45 µA`.
3. **30-second UART transmission** (`8 bytes × 10 bits / 9600 baud = 8.33 ms` @ `7.0 mA`):
   `I_uart_avg = 7000 µA × (8.33 ms / 30000 ms) = 1.94 µA`.

$$\text{Total Bare MCU } I_{\text{avg}} \approx 6.0 + 2.45 + 1.94 = \mathbf{10.4\ \mu\text{A}}\quad (\text{at 5 V, 16 MHz})$$

*(On a 3.0 V coin-cell hardware variant at 8 MHz internal RC, active draw drops to ~3.2 mA and WDT sleep floor to ~4.2 µA, yielding `I_avg ≈ 6.2 µA` — >3 years theoretically on a 220 mAh CR2032 before self-discharge.)*

---

## Testing & Verification

1. **Compilation & Bare-Metal Check**: Compiled cleanly in Wokwi (`int main(void)` entry point; zero Arduino core APIs).
2. **Boot & Periodic Packet Check**: Verified boot packet (`0xAA 0x01 ...`) and 30-second cadence via Wokwi Serial Monitor byte capture.
3. **Alarm & Hysteresis Check**:
   - Stepped `pot1` from `0` (`0 kPa`) -> `600` (`264 kPa`) -> `500` (`220 kPa`) -> verified immediate `RAPID_DROP | ALARM_PACKET` (`flags = 0x06`).
   - Stepped `500` (`220 kPa`) -> `390` (`172 kPa`) -> verified immediate `LOW_PRESSURE | RAPID_DROP | ALARM_PACKET` (`flags = 0x07`).
   - Verified every captured 8-byte packet matched independently computed `CRC-8/SMBus (poly 0x07)`.

---

## Known Problems & Simulator Limitations

1. **Wokwi does not model microamp sleep current**: Wokwi is a functional/cycle simulator; it does not simulate `BODS`, `PRR` current reduction, or analog comparator power draw.
2. **Arduino Uno board overhead**: A physical Uno board draws ~35–50 mA continuously through its `ATmega16U2` USB-UART bridge, `AMS1117` LDO regulator, and green `ON` LED. True `~10 µA` operation requires a bare ATmega328P or stripped Pro Mini.
3. **Potentiometer static draw**: A 10 kΩ potentiometer tied directly between `5V` and `GND` consumes `500 µA` constantly. On battery hardware, power the divider from a GPIO pin enabled only during the `0.35 ms` ADC window.
4. **WDT 128 kHz RC drift**: The ATmega328P watchdog oscillator is an uncalibrated RC (~±10% across voltage/temperature), so "1 s" and "30 s" timings are nominal unless calibrated against an external `32.768 kHz` watch crystal on `Timer2`.
5. **Hardware Verification Plan**: Measure real current on a standalone ATmega328P using a Nordic Power Profiler Kit II (PPK2) or oscilloscope across a 10 Ω series shunt on `VCC` to confirm `~0.35 ms` ADC bursts, `8.33 ms` UART bursts, and `~4–6 µA` sleep floor, and decode UART TX with a logic analyzer.

---

## AI Usage Disclosure

AI assistance was used for:
- Reviewing ATmega328P register sequences (`WDTCSR` timed unlock, `BODS`, `TXC0` completion wait) against datasheet behavior.
- Structuring `sketch.ino` bare-metal drivers, Wokwi `diagram.json` setup, and running browser-based simulation verification.
- Drafting documentation and formatting calculations in `README.md` and `WRITTEN_ANSWERS.md`.
