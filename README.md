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
