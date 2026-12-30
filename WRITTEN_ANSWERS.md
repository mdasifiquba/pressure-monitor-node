# Written Questions — Answers

Simple-English answers to all five written questions, with a diagram or Wokwi screenshot for each question.

---

### 1. A device draws 8 mA for 5 ms once a second and 5 µA otherwise. How long will it run on a 220 mAh cell, ideally?

- In every 1 second (`1000 ms`) cycle:
  - **Active time**: `8 mA` (`8000 µA`) for `5 ms` (`0.005 s`) = `8000 × 0.005 = 40 µAs`
  - **Sleep time**: `5 µA` for `995 ms` (`0.995 s`) = `5 × 0.995 = 4.975 µAs`
- **Average current**:
  `I_avg = (40 + 4.975) µAs / 1 s = 44.975 µA = 0.044975 mA`
- **Ideal battery life on a 220 mAh cell**:
  `T = 220 mAh / 0.044975 mA = 4,891.6 hours ≈ 203.8 days` (roughly `6.7 months`).

![Q1 Duty Cycle Diagram](diagrams/q1_duty_cycle.png)

---

### 2. An interrupt sets a 16-bit value that `main()` reads on an 8-bit MCU. What can go wrong, and how do you fix it?

- **What can go wrong**:
  1. **Torn read (half-old, half-new value)**: An 8-bit CPU reads a 16-bit variable in two steps (low byte first, then high byte). If the interrupt runs right between those two reads and changes `0x00FF` to `0x0100`, `main()` can read `0x01FF` or `0x0000`, which is wrong.
  2. **Compiler caching**: If the variable is not marked `volatile`, the compiler can keep an old copy in a CPU register and ignore updates from the interrupt.
- **How to fix it**:
  1. Declare the variable as `volatile uint16_t`.
  2. Briefly disable interrupts while copying it in `main()`, then restore interrupts right away (for example using `ATOMIC_BLOCK(ATOMIC_RESTORESTATE)` from `<util/atomic.h>`):
     ```c
     volatile uint16_t sensor_value;

     uint16_t read_safe(void) {
         uint16_t copy;
         ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
             copy = sensor_value;
         }
         return copy;
     }
     ```

![Q2 Torn Read vs Atomic Block Diagram](diagrams/q2_atomic_read.png)

---

### 3. A 10 kΩ + 10 kΩ divider sits permanently across a 3.7 V battery to measure its voltage. What is the problem, and what would you change?

- **The problem**: The two resistors form a permanent `20 kΩ` path from `3.7 V` to `GND`. It drains:
  `I = 3.7 V / 20 kΩ = 185 µA`
  all the time, even when the MCU is sleeping. That wastes `~1.62 Ah` in a year and is `37×` larger than a `5 µA` sleep budget.
- **What to change**:
  1. **Best fix (MOSFET switch)**: Put a P-MOSFET (controlled by an N-MOSFET/GPIO) at the top of the divider so it turns ON only for `< 1 ms` during ADC sampling, and stays at `0 µA` during sleep. *(Do not wire a 3.7 V divider directly to a GPIO pin on a 3.0 V/3.3 V MCU, or current will leak into the GPIO protection diode.)*
  2. **Simpler fix**: Use `1 MΩ + 1 MΩ` (`1.85 µA` drain) with a `100 nF` capacitor from the ADC pin to `GND` so the ADC sample-and-hold capacitor still charges cleanly.

![Q3 Permanent Divider vs Switched Divider](diagrams/q3_battery_divider.png)

---

### 4. Why does I2C need pull-up resistors? What happens if they are too large or too small?

- **Why pull-up resistors are needed**:
  I2C `SDA` and `SCL` pins are **open-drain**. A chip can only pull the wire **LOW** to `GND`; it cannot push it **HIGH**. Pull-up resistors bring the lines back to `VCC` (`HIGH`) when nobody is pulling them down, and let multiple chips share the bus without shorting out.
- **If the resistors are too large (e.g. `100 kΩ`)**:
  The resistor and wire capacitance (`C_bus`) slow down the rising edge (`t_r ≈ 0.85 × R_p × C_bus`). The signal may not reach `HIGH` before the next clock pulse, causing corrupted bits or NACK errors.
- **If the resistors are too small (e.g. `330 Ω`)**:
  Pulling the line `LOW` draws too much current (`VCC / R_p`), wasting battery power. If it goes past the chip's sink limit (`~3 mA`), the pin cannot pull the line below `0.4 V`, so other chips do not see a valid `LOW`.

![Q4 I2C Pull-up Resistors Diagram](diagrams/q4_i2c_pullups.png)

*Wokwi proof of our bare-metal TWI (`A4`/`A5`) I2C LCD1602 running alongside the red alarm LED and piezo buzzer:*

<p align="center">
  <img src="screenshots/zoom_low_alarm.png" alt="Wokwi I2C LCD1602 and Low Pressure Alarm" width="280"/>
</p>

---

### 5. How long does it take to send your 8-byte packet at 9600 baud, 8N1? Why does this matter before going to sleep?

- **Transmission time**:
  In **8N1**, each byte needs `1 start + 8 data + 1 stop = 10 bits`.
  For **8 bytes**: `8 × 10 = 80 bits`.
  At `9600 bps`: `80 / 9600 = 0.008333 s ≈ 8.33 ms`.
- **Why this matters before sleeping**:
  `UDRE0 = 1` only means the last byte moved from `UDR0` into the internal transmit shift register — it still takes about `1.04 ms` (`10 / 9600 s`) for those final bits to finish leaving the `TX` pin.
  Going into `Power-Down` sleep stops the peripheral clock immediately, cutting off the last byte and corrupting the packet. Code must clear `TXC0` and wait until **`TXC0 == 1`** (Transmit Complete) before sleeping.

![Q5 UART 8N1 Sleep Timing Diagram](diagrams/q5_uart_sleep_timing.png)

*Wokwi simulation showing live binary UART packets in the Serial Monitor (verified with `receiver.py`):*

<p align="center">
  <img src="screenshots/zoom_serial_monitor.png" alt="Wokwi Serial Monitor UART Output" width="340"/>
</p>
