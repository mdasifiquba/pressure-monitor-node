# Written Questions — Answers

### 1. A device draws 8 mA for 5 ms once a second and 5 µA otherwise. How long will it run on a 220 mAh cell, ideally?

- Active charge per 1 s cycle: `8000 µA × 0.005 s = 40 µAs`
- Sleep charge per 1 s cycle: `5 µA × 0.995 s = 4.975 µAs`
- Average current: `(40 + 4.975) µAs / 1 s = 44.975 µA = 0.044975 mA`
- Ideal runtime: `220 mAh / 0.044975 mA ≈ 4,891.6 hours ≈ 203.8 days` (`~6.7 months`).

![Q1 Duty Cycle Diagram](diagrams/q1_duty_cycle.png)

---

### 2. An interrupt sets a 16-bit value that `main()` reads on an 8-bit MCU. What can go wrong, and how do you fix it?

- **Torn read:** An 8-bit CPU reads 16 bits in two separate byte reads. If the ISR changes `0x00FF -> 0x0100` in between, `main()` can get `0x01FF` or `0x0000`.
- **Compiler caching:** Without `volatile`, the compiler can keep a stale value in a register.
- **Fix:** Mark it `volatile uint16_t` and copy it with interrupts temporarily disabled (`ATOMIC_BLOCK(ATOMIC_RESTORESTATE)` from `<util/atomic.h>`):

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

- **Problem:** It continuously draws `3.7 V / 20 kΩ = 185 µA` even during sleep (`~1.62 Ah/year`, much larger than a `5 µA` sleep budget).
- **Fix:**
  1. Switch the divider on only during ADC sampling using a P-MOSFET (driven by an N-MOSFET/GPIO) for `0 µA` sleep current.
  2. Or increase values to `1 MΩ + 1 MΩ` (`1.85 µA`) with a `100 nF` capacitor at the ADC pin to keep sampling stable.

![Q3 Permanent Divider vs Switched Divider Diagram](diagrams/q3_battery_divider.png)

---

### 4. Why does I2C need pull-up resistors? What happens if they are too large or too small?

- **Why:** `SDA` and `SCL` are open-drain — devices can only pull the line `LOW`, not push it `HIGH`. Pull-up resistors return the bus to `HIGH` when idle.
- **Too large (e.g. `100 kΩ`):** Slow RC rise time causes missed transitions, corrupted bits, or NACKs.
- **Too small (e.g. `330 Ω`):** Excess sink current (`VCC / R`) wastes power and can exceed the `~3 mA` limit so the line fails to drop below a valid `LOW` (`0.4 V`).

![Q4 I2C Pull-up Resistors Diagram](diagrams/q4_i2c_pullups.png)

---

### 5. How long does it take to send your 8-byte packet at 9600 baud, 8N1? Why does this matter before going to sleep?

- **Time:** In `8N1`, each byte is `10 bits` (`1 start + 8 data + 1 stop`), so `8 bytes = 80 bits`. At `9600 bps`, `80 / 9600 ≈ 8.33 ms`.
- **Why it matters:** `UDRE0 = 1` only means the last byte moved into the shift register; ~`1.04 ms` is still needed to shift it out. Entering `Power-Down` immediately stops the clock and cuts off the last byte, so the firmware waits for **`TXC0 == 1`** (Transmit Complete) before sleeping.

![Q5 UART 8N1 Sleep Timing Diagram](diagrams/q5_uart_sleep_timing.png)
