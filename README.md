# Pressure Monitor Node (ATmega328P)

This is a bare-metal pressure monitor built for the **ABCRL internship technical test** using an Arduino Uno (ATmega328P) in Wokwi. All peripherals are controlled directly through ATmega328P hardware registers (`avr-libc` headers only, no `analogRead`, `delay`, `Serial`, `Wire`, or `tone`).

> **Full compiled report PDF (with screenshots, diagrams, and written answers):** [docs/ABCRL_Pressure_Monitor_Report.pdf](docs/ABCRL_Pressure_Monitor_Report.pdf)  
> **Written questions with diagrams & screenshots:** [WRITTEN_ANSWERS.md](WRITTEN_ANSWERS.md)  
> **45-second live Wokwi simulation video:** [demo/wokwi_testing_demo.mp4](demo/wokwi_testing_demo.mp4)

---

## Live Wokwi Simulation Recording (45 Seconds)

https://github.com/mdasifiquba/pressure-monitor-node/raw/main/demo/wokwi_testing_demo.mp4

*(Real Wokwi browser simulation capture showing live timer, potentiometer changes, I2C LCD updates, Red LED + 2 kHz buzzer sound during `< 180 kPa` alarm, hysteresis hold at `185 kPa`, alarm clear at `330 kPa`, `!DROP!` at `229 kPa`, and Serial Monitor UART output.)*

---

## Live Wokwi Simulation Screenshots

The potentiometer on `A0` acts as a `0–450 kPa` pressure sensor. The node wakes up once per second from `PWR_DOWN` sleep using the watchdog timer, updates the I2C `16×2` LCD, and turns on the red indicator LED + `2 kHz` piezo buzzer when pressure drops below `180 kPa` (or falls by more than `20 kPa` in 1 s).

<table>
  <tr>
    <th align="center">Normal (250 kPa)</th>
    <th align="center">Low Alarm (158 kPa &lt; 180)</th>
    <th align="center">Hysteresis Hold (185 kPa)</th>
  </tr>
  <tr>
    <td align="center"><img src="screenshots/zoom_normal.png" alt="Wokwi Normal State 250 kPa" width="260"/></td>
    <td align="center"><img src="screenshots/zoom_low_alarm.png" alt="Wokwi Low Alarm 158 kPa with LED and Buzzer" width="260"/></td>
    <td align="center"><img src="screenshots/zoom_hysteresis_buzzer.png" alt="Wokwi Hysteresis Hold 185 kPa" width="260"/></td>
  </tr>
  <tr>
    <td align="center"><code>P:250 kPa NORMAL</code><br/>LED OFF · Buzzer OFF</td>
    <td align="center"><code>P:158 kPa !ALARM</code><br/>Red LED ON · Buzzer ringing (<code>♪</code>)</td>
    <td align="center"><code>HLD&lt;=190</code> (stays latched until &gt;190 kPa)<br/>Red LED ON · Buzzer ringing (<code>♪</code>)</td>
  </tr>
</table>

<p align="center">
  <img src="screenshots/zoom_serial_monitor.png" alt="Wokwi Full Simulation and Serial Monitor" width="420"/>
</p>

---

## Circuit Wiring Diagram

![Wokwi Hardware Wiring Diagram](diagrams/circuit_wiring_diagram.png)

### Pins and Registers Used
- **Potentiometer (`A0` / `PC0`)**: Read with `ADMUX` (`AVcc` ref) and `ADCSRA` (prescaler 128 -> `125 kHz`). A dummy conversion runs first after waking the ADC, then `ADEN` and `PRADC` are turned off before sleep.
- **1 Hz Wakeup & Sleep**: Watchdog timer (`WDTCSR`) runs in Interrupt Mode (`WDIE=1`, `WDE=0`, `1.0 s`). Between samples, the chip stays in `SLEEP_MODE_PWR_DOWN` with Brown-Out Detector turned off (`sleep_bod_disable()`).
- **I2C LCD1602 (`A4` SDA, `A5` SCL)**: Driven via bare-metal TWI registers (`TWBR = 72`, `TWSR = 0`, `TWCR`, `TWDR`) talking to the PCF8574 backpack at `0x27`.
- **Indicator LED (`D4` / `PD4`)**: Connected through a `220 Ω` resistor. Stays ON while the low-pressure alarm is latched (`<180` until `>190 kPa`).
- **Piezo Buzzer (`D3` / `PD3` / `OC2B`)**: Timer2 in CTC toggle mode (`OCR2A = OCR2B = 62`, prescaler 64 -> `~1984 Hz`) plays a `350 ms` chirp on alarm wakeups, then shuts down before sleep.
- **UART TX (`D1` / `PD1`)**: Sends an 8-byte binary packet at `9600 baud, 8N1` every `30 s` or right away on an alarm. Code waits for `TXC0 = 1` before going back to sleep so the stop bit is never cut short.

---

## 8-Byte Packet Format & Hysteresis Logic

![8-Byte Packet Layout and Timing](diagrams/packet_and_timings.png)

| Byte | Field | Size | Details |
|---:|---|---:|---|
| 0 | Start byte | 1 B | Fixed `0xAA` |
| 1 | Device ID | 1 B | `0x01` |
| 2–3 | Pressure | 2 B | `uint16_t` big-endian (`0..450 kPa`) |
| 4 | Status flags | 1 B | Bit 0: `LOW_PRESSURE`, Bit 1: `RAPID_DROP`, Bit 2: `ALARM_PACKET` |
| 5–6 | Sequence counter | 2 B | `uint16_t` big-endian, increments each packet |
| 7 | CRC-8 | 1 B | `CRC-8/SMBus` (poly `0x07`, init `0x00`) over bytes `0..6` |

### Captured Packets & Decoder (`receiver.py`)
Run `python3 receiver.py --demo` to test the decoder against packets captured from Wokwi:
```text
[OK] dev=0x01 seq=0000 pressure=158 kPa flags=0x07 (LOW_PRESSURE | RAPID_DROP | ALARM_PACKET) crc=0xD5
[OK] dev=0x01 seq=0001 pressure=158 kPa flags=0x01 (LOW_PRESSURE) crc=0xAF
[OK] dev=0x01 seq=0002 pressure=185 kPa flags=0x01 (LOW_PRESSURE) crc=0x0A
[OK] dev=0x01 seq=0003 pressure=229 kPa flags=0x06 (RAPID_DROP | ALARM_PACKET) crc=0x0F
[OK] dev=0x01 seq=0004 pressure=229 kPa flags=0x00 (NORMAL_PERIODIC) crc=0x67
[BAD CRC] frame=AA 01 00 E5 00 00 04 FF expected=0x67 got=0xFF
[OK] dev=0x01 seq=0006 pressure=158 kPa flags=0x07 (LOW_PRESSURE | RAPID_DROP | ALARM_PACKET) crc=0xC7 [MISSED=1]
[OK] dev=0x01 seq=0007 pressure=158 kPa flags=0x01 (LOW_PRESSURE) crc=0xBD

Summary: valid=7, bad_crc=1, missed=1
```

---

## How to Run

### Wokwi
1. Open [Wokwi Arduino Uno](https://wokwi.com/projects/new/arduino-uno) and paste [sketch.ino](sketch.ino) and [diagram.json](diagram.json) (or load `wokwi-pressure-monitor/`).
2. Start the simulation.
3. Move `pot1`:
   - `568` (`250 kPa`) -> Normal, packet every `30 s`.
   - Below `409` (`< 180 kPa`, e.g., `360` = `158 kPa`) -> Immediate alarm packet, Red LED ON, Buzzer rings.
   - `409–432` (`180–190 kPa`, e.g., `421` = `185 kPa`) -> Alarm stays ON until above `190 kPa`.
   - Drop fast by `> 20 kPa` in 1 s -> Immediate `RAPID_DROP` packet.

### Real ATmega328P (`avr-gcc` + `avrdude`)
```bash
avr-gcc -mmcu=atmega328p -DF_CPU=16000000UL -Os -Wall -Wextra -std=c11 sketch.ino -x c -o firmware.elf
avr-objcopy -O ihex -R .eeprom firmware.elf firmware.hex
avrdude -c arduino -p m328p -P /dev/ttyUSB0 -b 115200 -U flash:w:firmware.hex:i
```

---

## Power Saving & Average Current Estimate

Numbers from **ATmega328P Datasheet (DS40002061B)**, Section 35.1:

| Change Made | Register | Before | After | Saving |
|---|---|---|---|---|
| Power-Down sleep | `SMCR` (`PWR_DOWN`) | ~9.2 mA active | ~6.0 µA (WDT on, BOD off) | ~9.19 mA |
| Turn ADC off in sleep | `ADCSRA = 0`, `PRADC` | ~250 µA extra | 0 µA | ~250 µA |
| Disable BOD in sleep | `sleep_bod_disable()` | ~20–25 µA | 0 µA | ~20 µA |
| Turn off Analog Comp & `ADC0D` | `ACSR`, `DIDR0` | ~30–70 µA | 0 µA | ~50 µA |
| Gate unused clocks | `PRR` | ~9.2 mA active | ~7.0 mA active | ~2.2 mA active |
| Pull-ups on unused pins | `DDR*` / `PORT*` | Floating leakage | 0 µA | ~1–3 mA |

**Bare MCU average current (without local bench LCD/buzzer):**
- Sleep floor (`5 V`, WDT on, BOD off): `6.0 µA` (`~4.2 µA` at `3.0 V`)
- 1 Hz ADC wake (`0.35 ms` @ `7.0 mA`): `7000 × 0.00035 = 2.45 µA`
- 30 s UART packet (`8.33 ms` @ `7.0 mA`): `7000 × (8.33 / 30000) = 1.94 µA`
- **Total (`5 V, 16 MHz`)**: `6.0 + 2.45 + 1.94 = 10.4 µA`
- **3.0 V coin-cell version (`8 MHz` RC)**: `~4.2 + 1.12 + 0.89 = ~6.2 µA`

---

## 3 V Coin-Cell Hardware Schematic

![3V Coin Cell Schematic](diagrams/coin_cell_schematic.png)

**Why these parts are chosen:**
1. **Bare ATmega328P at `8 MHz` internal RC (no 16 MHz crystal)**: The datasheet requires at least `3.78 V` for `16 MHz`. Running on the `8 MHz` internal RC works safely down to `2.4 V` on a `3.0 V` CR2032.
2. **CR2032 + `100 µF` bulk cap + `100 nF` ceramic caps**: Coin cells have `10–30 Ω` internal resistance. The `100 µF` capacitor handles short current spikes during ADC/UART/buzzer activity so `VCC` does not dip.
3. **Switched sensor divider on `PD5`**: A `10 kΩ` pot wired straight across `3.0 V` wastes `300 µA` continuously. Powering it from `PD5` only during the `0.35 ms` ADC read cuts divider drain close to `0 µA`.
4. **`4.7 kΩ` I2C pull-ups, `470 Ω` LED resistor, and `10 kΩ` RESET pull-up**: `4.7 kΩ` gives clean `100 kHz` I2C edges (`0.64 mA` sink), and `470 Ω` sets LED current around `2.1 mA` at `3 V`.

---

## Simulator Limitations & Hardware Testing Plan

- **Wokwi does not simulate µA sleep current**: Wokwi tests the logic, timers, I2C, ADC, buzzer, and UART framing well, but does not model real microamp savings from `BODS`, `PRR`, or `ACSR`.
- **Arduino Uno board loss**: A physical Uno board wastes `35–50 mA` in its USB-to-UART chip (`ATmega16U2`), voltage regulator, and `ON` LED. Low-µA sleep needs a bare ATmega328P.
- **WDT RC drift**: The `128 kHz` watchdog RC drifts around `±10%` with temperature and voltage.
- **How to verify on real hardware**: Measure current on a bare ATmega328P with a Nordic PPK2 (or a `10 Ω` shunt resistor and oscilloscope) to verify the `~4–6 µA` sleep floor, `0.35 ms` ADC pulse, and `8.33 ms` UART burst, and check UART bytes with a logic analyzer.

---

## Written Questions & Answers (with Diagrams & Screenshots)

*(Also available separately in [WRITTEN_ANSWERS.md](WRITTEN_ANSWERS.md).)*

### 1. A device draws 8 mA for 5 ms once a second and 5 µA otherwise. How long will it run on a 220 mAh cell, ideally?

- Active time per 1 s cycle: `8000 µA × 0.005 s = 40 µAs`
- Sleep time per 1 s cycle: `5 µA × 0.995 s = 4.975 µAs`
- Average current: `I_avg = (40 + 4.975) / 1 s = 44.975 µA = 0.044975 mA`
- Ideal runtime: `220 mAh / 0.044975 mA = 4,891.6 hours ≈ 203.8 days` (around `6.7 months`).

![Q1 Duty Cycle Diagram](diagrams/q1_duty_cycle.png)

### 2. An interrupt sets a 16-bit value that `main()` reads on an 8-bit MCU. What can go wrong, and how do you fix it?

- **Torn read**: An 8-bit MCU reads a 16-bit number as two separate bytes. If the ISR updates `0x00FF -> 0x0100` in between, `main()` can read a broken value like `0x01FF` or `0x0000`.
- **Compiler caching**: Without `volatile`, the compiler may keep an old copy in a register.
- **Fix**: Declare it `volatile uint16_t` and read it inside `ATOMIC_BLOCK(ATOMIC_RESTORESTATE)` from `<util/atomic.h>`.

![Q2 Torn Read vs Atomic Block](diagrams/q2_atomic_read.png)

### 3. A 10 kΩ + 10 kΩ divider sits permanently across a 3.7 V battery to measure its voltage. What is the problem, and what would you change?

- **Problem**: It pulls `3.7 V / 20 kΩ = 185 µA` nonstop, even in deep sleep (`~1.62 Ah/year` wasted, `37×` bigger than a `5 µA` sleep budget).
- **Fix**: Switch the divider on only during the ADC reading using a P-MOSFET (driven by an N-MOSFET/GPIO) for `0 µA` sleep drain, or use `1 MΩ + 1 MΩ` (`1.85 µA`) with a `100 nF` capacitor at the ADC pin.

![Q3 Permanent Divider vs Switched Divider](diagrams/q3_battery_divider.png)

### 4. Why does I2C need pull-up resistors? What happens if they are too large or too small?

- **Why**: I2C `SDA` and `SCL` are open-drain (chips only pull `LOW`, never push `HIGH`). Pull-ups bring the bus back to `HIGH` when released.
- **Too large (`100 kΩ`)**: Slow RC rise edges cause bit errors or NACKs.
- **Too small (`330 Ω`)**: High current (`VCC / R_p`) wastes power and can exceed the `~3 mA` sink limit so lines fail to drop below `0.4 V`.

![Q4 I2C Pull-ups Diagram](diagrams/q4_i2c_pullups.png)

<p align="center">
  <img src="screenshots/zoom_low_alarm.png" alt="Wokwi I2C LCD1602 and Alarm State" width="280"/>
</p>

### 5. How long does it take to send your 8-byte packet at 9600 baud, 8N1? Why does this matter before going to sleep?

- **Time**: `8 bytes × 10 bits/byte (1 start + 8 data + 1 stop) = 80 bits`, so `80 / 9600 = 8.33 ms`.
- **Why it matters**: `UDRE0 = 1` only means the last byte moved into the shift register (~`1.04 ms` still left to shift out). Entering `Power-Down` immediately stops the clock and cuts off the last byte, so code must wait for **`TXC0 == 1`** before sleeping.

![Q5 UART Sleep Timing Diagram](diagrams/q5_uart_sleep_timing.png)

<p align="center">
  <img src="screenshots/zoom_serial_monitor.png" alt="Wokwi UART Serial Monitor Output" width="320"/>
</p>

## AI Use

AI tools were used to double-check ATmega328P register sequences (`WDTCSR`, `BODS`, `TWBR`/`TWCR`, `Timer2` CTC, `TXC0`), help automate Wokwi screenshot testing, draw the SVG diagrams, and format the PDF/README. All code and calculations were tested and verified in Wokwi.
