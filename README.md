# Pressure Monitor Node (ATmega328P)

Bare-metal pressure monitor node built on Arduino Uno (ATmega328P) for Wokwi simulation and 3 V coin-cell design. All peripherals use direct ATmega328P registers (`avr-libc` headers only — no `analogRead`, `delay`, `Serial`, `Wire`, or `tone`).

- Firmware: [sketch.ino](sketch.ino)
- Wokwi wiring: [diagram.json](diagram.json)
- UART packet decoder: [receiver.py](receiver.py)
- Written answers: [WRITTEN_ANSWERS.md](WRITTEN_ANSWERS.md)
- Demo video: [demo/wokwi_testing_demo.mp4](demo/wokwi_testing_demo.mp4)

## Demo Video

https://github.com/mdasifiquba/pressure-monitor-node/raw/main/demo/wokwi_testing_demo.mp4

Shows normal operation (`250 kPa`), low-pressure alarm (`< 180 kPa`, red LED + ~2 kHz buzzer), hysteresis hold (`180–190 kPa`), rapid drop alert (`> 20 kPa/s`), and UART packets in the Serial Monitor.

## Circuit Diagram

![Circuit Wiring Diagram](diagrams/circuit_wiring_diagram.png)

### Pins and Peripherals
- **Potentiometer (`A0` / `PC0`)**: ADC0 (`ADMUX` AVcc ref, `ADCSRA` prescaler 128 -> `125 kHz`). Dummy conversion runs after wakeup; ADC is disabled and gated via `PRADC` before sleep.
- **Watchdog & Sleep**: `WDTCSR` set to Interrupt Mode (`WDIE=1`, `WDE=0`, `1.0 s`). Between samples the MCU enters `SLEEP_MODE_PWR_DOWN` with BOD disabled (`sleep_bod_disable()`).
- **I2C LCD1602 (`A4` SDA, `A5` SCL)**: Direct TWI registers (`TWBR = 72`, `TWSR = 0`, `TWCR`, `TWDR`) for PCF8574 at `0x27`, with `TWSR` ACK checks and `TWSTO` stop timeout.
- **Alarm LED (`D4` / `PD4` + onboard `PB5`)**: Turns ON while low-pressure alarm or rapid drop is active.
- **Piezo Buzzer (`D3` / `PD3` / `OC2B`)**: Timer2 CTC toggle (`OCR2A = OCR2B = 62`, prescaler 64 -> `~1984 Hz`) for a `350 ms` beep during alarm wakeups.
- **UART TX (`D1` / `PD1`)**: `9600 baud, 8N1`. Waits for `TXC0` before disabling USART0 and entering sleep.

## Packet Format

![Packet Format and Timing](diagrams/packet_and_timings.png)

| Byte | Field | Notes |
|---:|---|---|
| 0 | Start byte | `0xAA` |
| 1 | Device ID | `0x01` |
| 2–3 | Pressure | `uint16_t` big-endian (`0–450 kPa`) |
| 4 | Status flags | Bit 0: `LOW_FLAG`, Bit 1: `DROP_FLAG`, Bit 2: `ALARM_FLAG` |
| 5–6 | Sequence number | `uint16_t` big-endian |
| 7 | CRC-8 | SMBus (poly `0x07`, init `0x00`) over bytes `0–6` |

Run the decoder self-test:
```bash
python3 receiver.py --demo
```

## How to Run

### Wokwi
1. Open [Wokwi Arduino Uno](https://wokwi.com/projects/new/arduino-uno).
2. Copy [sketch.ino](sketch.ino) and [diagram.json](diagram.json) into the project.
3. Start simulation and move `pot1`:
   - `568` (`250 kPa`): Normal, packet every `30 s`.
   - Below `409` (`< 180 kPa`): Low-pressure alarm, LED ON, buzzer beeps.
   - `409–432` (`180–190 kPa`): Hysteresis hold until `> 190 kPa`.
   - Fast drop `> 20 kPa` in 1 s: Immediate rapid-drop packet (`LOW+DRP` shown on LCD if both active).

### Real ATmega328P
```bash
avr-gcc -mmcu=atmega328p -DF_CPU=16000000UL -Os -Wall -Wextra -std=c11 sketch.ino -x c -o firmware.elf
avr-objcopy -O ihex -R .eeprom firmware.elf firmware.hex
avrdude -c arduino -p m328p -P /dev/ttyUSB0 -b 115200 -U flash:w:firmware.hex:i
```

## 3 V Coin-Cell Design Notes

![3V Coin-Cell Schematic](diagrams/coin_cell_schematic.png)

- Use `8 MHz` internal RC on a real `3 V` CR2032 (`16 MHz` is kept in `sketch.ino` for Arduino Uno / Wokwi).
- Set `LCD_BACKLIGHT` to `0x00U` on battery hardware so the PCF8574 backlight does not stay ON during sleep.
- Power the `10 kΩ` sensor divider through a GPIO pin only during ADC reads (`~0.35 ms`), and add a `100 µF` bulk cap across the coin cell to absorb peak load spikes.

---

## Written Questions & Answers

*(Also available separately in [WRITTEN_ANSWERS.md](WRITTEN_ANSWERS.md).)*

### 1. A device draws 8 mA for 5 ms once a second and 5 µA otherwise. How long will it run on a 220 mAh cell, ideally?

- Active charge per 1 s cycle: `8000 µA × 0.005 s = 40 µAs`
- Sleep charge per 1 s cycle: `5 µA × 0.995 s = 4.975 µAs`
- Average current: `(40 + 4.975) µAs / 1 s = 44.975 µA = 0.044975 mA`
- Ideal runtime: `220 mAh / 0.044975 mA ≈ 4,891.6 hours ≈ 203.8 days` (`~6.7 months`).

![Q1 Duty Cycle Diagram](diagrams/q1_duty_cycle.png)

### 2. An interrupt sets a 16-bit value that `main()` reads on an 8-bit MCU. What can go wrong, and how do you fix it?

- **Torn read:** An 8-bit CPU reads 16 bits in two separate byte reads. If the ISR changes `0x00FF -> 0x0100` in between, `main()` can get `0x01FF` or `0x0000`.
- **Compiler caching:** Without `volatile`, the compiler can keep a stale value in a register.
- **Fix:** Mark it `volatile uint16_t` and copy it inside `ATOMIC_BLOCK(ATOMIC_RESTORESTATE)` from `<util/atomic.h>`.

![Q2 Torn Read vs Atomic Block Diagram](diagrams/q2_atomic_read.png)

### 3. A 10 kΩ + 10 kΩ divider sits permanently across a 3.7 V battery to measure its voltage. What is the problem, and what would you change?

- **Problem:** It continuously draws `3.7 V / 20 kΩ = 185 µA` even during sleep (`~1.62 Ah/year`, much larger than a `5 µA` sleep budget).
- **Fix:** Switch the divider on only during ADC sampling using a P-MOSFET (driven by an N-MOSFET/GPIO) for `0 µA` sleep current, or use `1 MΩ + 1 MΩ` (`1.85 µA`) with a `100 nF` capacitor at the ADC pin.

![Q3 Permanent Divider vs Switched Divider Diagram](diagrams/q3_battery_divider.png)

### 4. Why does I2C need pull-up resistors? What happens if they are too large or too small?

- **Why:** `SDA` and `SCL` are open-drain — devices can only pull the line `LOW`, not push it `HIGH`. Pull-up resistors return the bus to `HIGH` when idle.
- **Too large (e.g. `100 kΩ`):** Slow RC rise time causes missed transitions, corrupted bits, or NACKs.
- **Too small (e.g. `330 Ω`):** Excess sink current (`VCC / R`) wastes power and can exceed the `~3 mA` limit so the line fails to drop below a valid `LOW` (`0.4 V`).

![Q4 I2C Pull-up Resistors Diagram](diagrams/q4_i2c_pullups.png)

### 5. How long does it take to send your 8-byte packet at 9600 baud, 8N1? Why does this matter before going to sleep?

- **Time:** In `8N1`, each byte is `10 bits` (`1 start + 8 data + 1 stop`), so `8 bytes = 80 bits`. At `9600 bps`, `80 / 9600 ≈ 8.33 ms`.
- **Why it matters:** `UDRE0 = 1` only means the last byte moved into the shift register; ~`1.04 ms` is still needed to shift it out. Entering `Power-Down` immediately stops the clock and cuts off the last byte, so the firmware waits for **`TXC0 == 1`** (Transmit Complete) before sleeping.

![Q5 UART 8N1 Sleep Timing Diagram](diagrams/q5_uart_sleep_timing.png)
