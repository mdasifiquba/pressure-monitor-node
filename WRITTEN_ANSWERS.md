# Written Questions — Answers

### 1. A device draws 8 mA for 5 ms once a second and 5 µA otherwise. How long will it run on a 220 mAh cell, ideally?

- Active energy per 1 s period: $8\text{ mA} \times 5\text{ ms} = 8000\ \mu\text{A} \times 0.005\text{ s} = 40\ \mu\text{As}$
- Sleep energy per 1 s period: $5\ \mu\text{A} \times 995\text{ ms} = 5\ \mu\text{A} \times 0.995\text{ s} = 4.975\ \mu\text{As}$
- Average current:
  $$I_{\text{avg}} = \frac{40 + 4.975}{1\text{ s}} = 44.975\ \mu\text{A} \approx 0.044975\text{ mA}$$
- Ideal runtime on a 220 mAh cell:
  $$T = \frac{220\text{ mAh}}{0.044975\text{ mA}} \approx 4891.6\text{ hours} \approx \mathbf{203.8\text{ days}}\ (\approx 6.7\text{ months})$$

---

### 2. An interrupt sets a 16-bit value that `main()` reads on an 8-bit MCU. What can go wrong, and how do you fix it?

- **What can go wrong**:
  1. **Torn (non-atomic) read**: An 8-bit CPU reads a 16-bit variable in two separate 8-bit instructions (low byte, then high byte). If the ISR fires between those two instructions and updates the value (e.g., `0x00FF` → `0x0100`), `main()` can read a corrupted mix such as `0x01FF` or `0x0000`.
  2. **Compiler optimization**: Without `volatile`, the compiler may cache the variable in a register or eliminate repeated reads in `main()`.
- **Fix**: Declare the variable `volatile uint16_t`, and read it inside a critical section with interrupts disabled using `<util/atomic.h>` (`ATOMIC_BLOCK(ATOMIC_RESTORESTATE)`) or by saving `SREG`, calling `cli()`, copying the value to a local variable, and restoring `SREG`.

---

### 3. A 10 kΩ + 10 kΩ divider sits permanently across a 3.7 V battery to measure its voltage. What is the problem, and what would you change?

- **Problem**: The divider creates a permanent `20 kΩ` load across the battery, drawing $I = \frac{3.7\text{ V}}{20\text{ k}\Omega} = \mathbf{185\ \mu\text{A}}$ continuously—even during deep sleep, wasting ~1.62 Ah/year and dwarfing a `5 µA` sleep budget by 37×.
- **What to change**:
  - Either **high-side/low-side switch the divider** (using an N-MOSFET + P-MOSFET load switch controlled by a GPIO so current only flows during the sub-millisecond ADC sample; avoid a bare GPIO high-side switch when $V_{\text{bat}} > V_{\text{CC}}$ to prevent ESD diode back-powering),
  - Or scale the divider up to **1 MΩ + 1 MΩ** (~`1.85 µA` static drain) with a **100 nF** bypass capacitor at the ADC pin to keep dynamic source impedance low during ADC sample-and-hold charging.

---

### 4. Why does I2C need pull-up resistors? What happens if they are too large or too small?

- **Why**: I2C uses **open-drain** drivers on `SDA` and `SCL`; devices can only pull lines `LOW` to `GND` and never drive them `HIGH`. Pull-up resistors return the bus to `HIGH` when released and enable wired-AND arbitration, clock stretching, and multi-device sharing without driver contention.
- **Too large ($R_p$ too high)**: Combined with bus capacitance ($C_{\text{bus}}$), the $RC$ rise time ($t_r \approx 0.8473 \cdot R_p \cdot C_{\text{bus}}$) becomes too slow, rounding rising edges, violating setup/rise-time specs, and causing missed bits or NACKs (especially at 400 kHz).
- **Too small ($R_p$ too low)**: Excessive current ($I_{\text{OL}} = V_{\text{CC}} / R_p$) flows whenever a device pulls the bus `LOW`, wasting power and potentially exceeding the I2C `I_OL` limit (typically 3 mA), preventing `V_OL` from falling below `0.4 V` so receivers fail to detect logic `LOW`.

---

### 5. How long does it take to send your 8-byte packet at 9600 baud, 8N1? Why does this matter before going to sleep?

- **Transmission time**: Under 8N1 framing, each byte takes `1 start + 8 data + 1 stop = 10 bits`.
  $$t_{\text{tx}} = \frac{8\text{ bytes} \times 10\text{ bits/byte}}{9600\text{ bits/s}} = \frac{80}{9600}\text{ s} \approx \mathbf{8.33\text{ ms}}$$
- **Why it matters before sleeping**: Polling `UDRE0` (Data Register Empty) only confirms the last byte moved into the transmit shift register—it has **not** finished shifting out on the `TX` pin (still ~1.04 ms remaining). Entering `Power-Down` immediately halts the USART peripheral clock (`clk_IO`), truncating the final stop/data bits and corrupting the frame. Firmware must clear and wait on the **Transmit Complete flag (`TXC0`)** before entering sleep.
