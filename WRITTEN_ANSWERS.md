# Written Questions — Answers (Simple English)

### 1. A device draws 8 mA for 5 ms once a second and 5 µA otherwise. How long will it run on a 220 mAh cell, ideally?

- Every 1 second (1000 ms), the device spends:
  - **Active time**: `5 ms = 0.005 s` at `8 mA = 8000 µA` -> `8000 × 0.005 = 40 µAs`
  - **Sleep time**: `995 ms = 0.995 s` at `5 µA` -> `5 × 0.995 = 4.975 µAs`
- **Average current**:
  $$I_{\text{avg}} = \frac{40 + 4.975}{1\text{ s}} = 44.975\ \mu\text{A} = 0.044975\text{ mA}$$
- **Ideal battery life on a 220 mAh cell**:
  $$T = \frac{220\text{ mAh}}{0.044975\text{ mA}} \approx 4891.6\text{ hours} \approx \mathbf{203.8\text{ days}}\ (\approx 6.7\text{ months})$$

---

### 2. An interrupt sets a 16-bit value that `main()` reads on an 8-bit MCU. What can go wrong, and how do you fix it?

- **What can go wrong**:
  1. **Torn (half-updated) read**: An 8-bit CPU (like ATmega328P) cannot read 16 bits in one step. It reads the low byte first, then the high byte. If the interrupt fires right between those two reads and changes the value (for example from `0x00FF` to `0x0100`), `main()` can read `0x01FF` or `0x0000`, which is completely wrong.
  2. **Compiler caching**: If the variable is not marked `volatile`, the compiler may keep an old copy in a CPU register and never see new updates from the interrupt.
- **How to fix it**:
  1. Declare the variable as `volatile uint16_t`.
  2. Temporarily disable interrupts when reading it in `main()`, copy it to a local variable, and then re-enable interrupts — for example using `<util/atomic.h>` (`ATOMIC_BLOCK(ATOMIC_RESTORESTATE)`) or saving `SREG`, calling `cli()`, copying, and restoring `SREG`.

---

### 3. A 10 kΩ + 10 kΩ divider sits permanently across a 3.7 V battery to measure its voltage. What is the problem, and what would you change?

- **The problem**: Both resistors stay connected across the battery all the time, creating a permanent `20 kΩ` load. That wastes:
  $$I_{\text{leak}} = \frac{3.7\text{ V}}{20\text{ k}\Omega} = \mathbf{185\ \mu\text{A}}$$
  Even when the MCU is in `5 µA` deep sleep, the divider alone burns `37×` more current than the whole microcontroller (`~1.62 Ah` per year), draining a coin cell very quickly.
- **What to change**:
  1. **Switch the divider ON only during measurement**: Use a P-MOSFET (driven by an N-MOSFET/GPIO) on the high side so the divider is disconnected during sleep (`0 µA` waste) and turned on for `< 1 ms` only when taking an ADC reading. *(Do not connect a bare GPIO directly to the top of a 3.7 V divider if the MCU runs at 3.0 V or 3.3 V, because current will leak through the GPIO protection diode.)*
  2. **Or use very high resistor values + capacitor**: Use `1 MΩ + 1 MΩ` (`1.85 µA` steady drain) with a `100 nF` capacitor from the ADC pin to `GND` so the ADC sample-and-hold capacitor still charges cleanly during sampling.

---

### 4. Why does I2C need pull-up resistors? What happens if they are too large or too small?

- **Why pull-up resistors are needed**:
  - I2C `SDA` and `SCL` pins are **open-drain** (open-collector). Chips can only pull the wire **LOW** (`0 V`) using a MOSFET to `GND`; they cannot push the wire **HIGH**.
  - Pull-up resistors gently pull `SDA` and `SCL` back up to `VCC` (`HIGH`) when no chip is pulling them down. This also allows multiple devices to share the same two wires safely without short-circuiting each other.
- **If pull-up resistors are too large (e.g., 100 kΩ)**:
  - The resistor and the wire capacitance (`C_bus`) form an RC filter. The rising edge becomes very slow (`t_r ≈ 0.8473 × R_p × C_bus`), so signals fail to reach `HIGH` before the clock edge, causing corrupted data, missed bits, or NACK errors.
- **If pull-up resistors are too small (e.g., 330 Ω)**:
  - Every time a chip pulls `SDA` or `SCL` LOW, a large current (`VCC / R_p`) flows through the resistor, wasting battery power. If the current exceeds the chip's sink limit (around `3 mA`), the pin cannot pull the voltage low enough (`< 0.4 V`), so receivers fail to read a valid `LOW`.

---

### 5. How long does it take to send your 8-byte packet at 9600 baud, 8N1? Why does this matter before going to sleep?

- **Transmission time**:
  - In **8N1** format, every byte uses `1 start bit + 8 data bits + 1 stop bit = 10 bits`.
  - For an **8-byte packet**: `8 × 10 = 80 bits`.
  - At **9600 bits/second**:
    $$t_{\text{tx}} = \frac{80\text{ bits}}{9600\text{ bps}} \approx 0.008333\text{ s} = \mathbf{8.33\text{ ms}}$$
- **Why this matters before going to sleep**:
  - Writing the last byte to `UDR0` and checking `UDRE0` (Data Register Empty) only tells you that the byte moved into the internal transmit shift register — it still takes about **1.04 ms** (`10 / 9600 s`) for those final 10 bits to actually leave the `TX` pin.
  - Entering `Power-Down` sleep stops the peripheral clock (`clk_IO`) immediately. If the MCU sleeps while `UDRE0` is set but before the shift register finishes, the last byte is cut off mid-bit and corrupted.
  - **Fix**: Before going to sleep, clear `TXC0` (by writing `1` to it) and wait until `TXC0` (Transmit Complete) becomes `1`.
