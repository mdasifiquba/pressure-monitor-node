/*
 * Pressure Monitor Node - ATmega328P (Bare-Metal Register Implementation)
 * Target: Arduino Uno (ATmega328P @ 16 MHz) / Wokwi Simulator
 * Constraint: Direct register programming only (avr-libc headers allowed;
 *             no Arduino core functions such as analogRead, delay, Serial).
 *
 * Peripherals (Direct Registers):
 *   - Potentiometer on A0 (PC0 / ADC0) -> 0..450 kPa
 *   - I2C LCD1602 (PCF8574 @ 0x27) on A4 (SDA) / A5 (SCL) via TWI registers
 *   - Red Indicator LED on D4 (PD4) via DDRD/PORTD
 *   - Piezo Buzzer on D3 (PD3 / OC2B) via Timer2 CTC hardware toggle (~2 kHz)
 *   - UART TX on D1 (PD1) at 9600 baud, 8N1 (8-byte binary packet)
 *
 * 8-Byte Packet Layout (9600 baud, 8N1):
 *   Byte 0 : Start byte      (0xAA)
 *   Byte 1 : Device ID       (0x01)
 *   Byte 2 : Pressure MSB    (uint16_t big-endian, 0..450 kPa)
 *   Byte 3 : Pressure LSB
 *   Byte 4 : Status flags    (bit0: LOW_PRESSURE latched <180/>190,
 *                             bit1: RAPID_DROP >20 kPa/s,
 *                             bit2: ALARM_PACKET immediate tx)
 *   Byte 5 : Sequence MSB    (uint16_t big-endian, increments per packet)
 *   Byte 6 : Sequence LSB
 *   Byte 7 : CRC-8/SMBus     (poly 0x07, init 0x00, computed over Bytes 0..6)
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>
#include <avr/wdt.h>
#include <util/delay.h>
#include <stdint.h>

#define UART_BAUD               9600UL
#define UBRR_VAL                ((F_CPU / (16UL * UART_BAUD)) - 1UL) /* 103 @ 16 MHz */

#define PRESSURE_MAX_KPA        450UL
#define ADC_MAX_COUNTS          1023UL

#define REPORT_INTERVAL_SEC     30U
#define LOW_PRESSURE_SET_KPA    180U
#define LOW_PRESSURE_CLR_KPA    190U
#define RAPID_DROP_KPA          20U

#define PACKET_LEN              8U
#define PACKET_START_BYTE       0xAAU
#define DEVICE_ID               0x01U

#define FLAG_LOW_PRESSURE       (1U << 0)
#define FLAG_RAPID_DROP         (1U << 1)
#define FLAG_ALARM_PACKET       (1U << 2)

/* I2C PCF8574 LCD1602 (7-bit address 0x27) */
#define LCD_I2C_ADDR_W          (0x27U << 1)
#define LCD_RS                  0x01U
#define LCD_EN                  0x04U
#define LCD_BL                  0x08U

static volatile uint8_t wdt_wake_flag = 0U;

ISR(WDT_vect) {
    /* Re-enable WDIE in Interrupt Mode (WDE=0) for continuous 1 s wakeups */
    WDTCSR |= (1 << WDIE);
    wdt_wake_flag = 1U;
}

static void gpio_and_power_init(void) {
    /* Disable Analog Comparator (saves ~30-70 uA) */
    ACSR = (1 << ACD);

    /* Disable digital input buffer on ADC0 / PC0 (A0) */
    DIDR0 = (1 << ADC0D);

    /* PORTB: PB5 (onboard LED) output LOW; remaining pins input pull-up */
    DDRB  = (1 << DDB5);
    PORTB = (uint8_t)~(1 << PB5);

    /* PORTC: PC0 (A0) analog input, PC4/PC5 (SDA/SCL) external I2C; others pull-up */
    DDRC  = 0x00U;
    PORTC = (uint8_t)~((1 << PC0) | (1 << PC4) | (1 << PC5));

    /* PORTD: PD1 (UART TX) HIGH, PD3 (OC2B buzzer) LOW, PD4 (alarm LED) LOW */
    DDRD  = (1 << DDD1) | (1 << DDD3) | (1 << DDD4);
    PORTD = (uint8_t)~((1 << PORTD3) | (1 << PORTD4));

    /* Gate all peripheral clocks in PRR until explicitly needed */
    PRR = (1 << PRTWI) | (1 << PRTIM2) | (1 << PRTIM0) |
          (1 << PRTIM1) | (1 << PRSPI) | (1 << PRUSART0) | (1 << PRADC);
}

static void wdt_init_1s(void) {
    cli();
    wdt_reset();
    MCUSR &= (uint8_t)~(1 << WDRF);
    WDTCSR |= (1 << WDCE) | (1 << WDE);
    WDTCSR = (1 << WDIE) | (1 << WDP2) | (1 << WDP1);
    sei();
}

static void enter_power_down(void) {
    set_sleep_mode(SLEEP_MODE_PWR_DOWN);
    cli();
    if (!wdt_wake_flag) {
        sleep_enable();
        sleep_bod_disable();
        sei();
        sleep_cpu();
        sleep_disable();
    }
    sei();
}

static uint16_t adc_read_a0(void) {
    PRR &= (uint8_t)~(1 << PRADC);
    ADMUX = (1 << REFS0);
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);

    /* Dummy conversion for S&H settle after ADC power-up */
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }

    /* Actual conversion */
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    uint16_t raw = ADC;

    ADCSRA = 0x00U;
    PRR |= (1 << PRADC);
    return raw;
}

static uint16_t adc_to_kpa(uint16_t raw) {
    return (uint16_t)(((uint32_t)raw * PRESSURE_MAX_KPA + (ADC_MAX_COUNTS / 2UL)) / ADC_MAX_COUNTS);
}

/* ---------------- Bare-Metal TWI (I2C) + PCF8574 LCD1602 ---------------- */

static void twi_enable(void) {
    PRR &= (uint8_t)~(1 << PRTWI);
    TWSR = 0x00U;  /* Prescaler = 1 */
    TWBR = 72U;    /* 100 kHz SCL @ 16 MHz */
    TWCR = (1 << TWEN);
}

static void twi_disable(void) {
    TWCR = 0x00U;
    PRR |= (1 << PRTWI);
}

static uint8_t twi_wait_int(void) {
    uint16_t timeout = 10000U;
    while (!(TWCR & (1 << TWINT))) {
        if (--timeout == 0U) {
            return 0U;
        }
    }
    return 1U;
}

static uint8_t twi_start(uint8_t addr_rw) {
    TWCR = (1 << TWINT) | (1 << TWSTA) | (1 << TWEN);
    if (!twi_wait_int()) return 0U;
    TWDR = addr_rw;
    TWCR = (1 << TWINT) | (1 << TWEN);
    return twi_wait_int();
}

static uint8_t twi_write_byte(uint8_t data) {
    TWDR = data;
    TWCR = (1 << TWINT) | (1 << TWEN);
    return twi_wait_int();
}

static void twi_stop(void) {
    TWCR = (1 << TWINT) | (1 << TWSTO) | (1 << TWEN);
    _delay_us(20);
}

static void lcd_write_nibble(uint8_t nibble_hi, uint8_t rs) {
    uint8_t base = (uint8_t)(nibble_hi & 0xF0U) | rs | LCD_BL;
    if (twi_start(LCD_I2C_ADDR_W)) {
        twi_write_byte(base | LCD_EN);
        _delay_us(1);
        twi_write_byte(base);
        twi_stop();
    }
    _delay_us(50);
}

static void lcd_send(uint8_t val, uint8_t rs) {
    lcd_write_nibble(val & 0xF0U, rs);
    lcd_write_nibble((uint8_t)(val << 4), rs);
}

static void lcd_cmd(uint8_t cmd) {
    lcd_send(cmd, 0U);
}

static void lcd_data(uint8_t ch) {
    lcd_send(ch, LCD_RS);
}

static void lcd_init(void) {
    twi_enable();
    _delay_ms(50);

    lcd_write_nibble(0x30U, 0U);
    _delay_ms(5);
    lcd_write_nibble(0x30U, 0U);
    _delay_us(150);
    lcd_write_nibble(0x30U, 0U);
    lcd_write_nibble(0x20U, 0U); /* 4-bit mode */

    lcd_cmd(0x28U); /* 2 lines, 5x8 font */
    lcd_cmd(0x0CU); /* Display ON, cursor OFF */
    lcd_cmd(0x06U); /* Increment cursor */
    lcd_cmd(0x01U); /* Clear display */
    _delay_ms(2);
    twi_disable();
}

static void lcd_write_line(uint8_t row, const char *str16) {
    lcd_cmd((row == 0U) ? 0x80U : 0xC0U);
    for (uint8_t i = 0U; i < 16U; i++) {
        char c = str16[i];
        lcd_data((uint8_t)(c ? c : ' '));
    }
}

static void fmt_u16_3(char *dst, uint16_t val) {
    dst[0] = (char)('0' + ((val / 100U) % 10U));
    dst[1] = (char)('0' + ((val / 10U) % 10U));
    dst[2] = (char)('0' + (val % 10U));
}

static void fmt_u16_4(char *dst, uint16_t val) {
    dst[0] = (char)('0' + ((val / 1000U) % 10U));
    dst[1] = (char)('0' + ((val / 100U) % 10U));
    dst[2] = (char)('0' + ((val / 10U) % 10U));
    dst[3] = (char)('0' + (val % 10U));
}

static void lcd_update_status(uint16_t pressure_kpa, uint8_t low_alarm,
                              uint8_t rapid_drop, uint8_t sec_elapsed,
                              uint16_t seq_counter) {
    char line1[17] = "P:000 kPa NORMAL";
    char line2[17] = "TX:30s  SEQ:0000";

    fmt_u16_3(&line1[2], pressure_kpa);
    if (low_alarm) {
        const char *tag = "!ALARM";
        for (uint8_t i = 0U; i < 6U; i++) line1[10U + i] = tag[i];
    } else if (rapid_drop) {
        const char *tag = "!DROP!";
        for (uint8_t i = 0U; i < 6U; i++) line1[10U + i] = tag[i];
    }

    if (low_alarm) {
        const char *msg = (pressure_kpa < LOW_PRESSURE_SET_KPA) ? "LOW<180 " : "HLD<=190";
        for (uint8_t i = 0U; i < 8U; i++) line2[i] = msg[i];
    } else if (rapid_drop) {
        const char *msg = "DROP>20 ";
        for (uint8_t i = 0U; i < 8U; i++) line2[i] = msg[i];
    } else {
        uint8_t rem = (uint8_t)(REPORT_INTERVAL_SEC - sec_elapsed);
        line2[3] = (char)('0' + ((rem / 10U) % 10U));
        line2[4] = (char)('0' + (rem % 10U));
    }
    fmt_u16_4(&line2[12], seq_counter);

    twi_enable();
    lcd_write_line(0U, line1);
    lcd_write_line(1U, line2);
    twi_disable();
}

/* ---------------- Indicator LED (PD4) & Timer2 Buzzer (PD3 / OC2B) ---------------- */

static void alarm_led_set(uint8_t on) {
    if (on) {
        PORTD |= (1 << PORTD4);
        PORTB |= (1 << PORTB5);
    } else {
        PORTD &= (uint8_t)~(1 << PORTD4);
        PORTB &= (uint8_t)~(1 << PORTB5);
    }
}

static void buzzer_beep_2khz(uint16_t duration_ms) {
    PRR &= (uint8_t)~(1 << PRTIM2);
    TCNT2 = 0U;
    OCR2A = 62U;
    OCR2B = 62U;
    /* Timer2 CTC mode (WGM21=1), toggle OC2B (PD3) on compare match */
    TCCR2A = (1 << COM2B0) | (1 << WGM21);
    TCCR2B = (1 << CS22); /* Prescaler 64 -> ~1984 Hz tone */

    for (uint16_t i = 0U; i < duration_ms; i++) {
        _delay_ms(1);
    }

    TCCR2A = 0x00U;
    TCCR2B = 0x00U;
    PORTD &= (uint8_t)~(1 << PORTD3);
    PRR |= (1 << PRTIM2);
}

/* ---------------- CRC-8/SMBus & Bare-Metal UART ---------------- */

static uint8_t crc8_compute(const uint8_t *data, uint8_t len) {
    uint8_t crc = 0x00U;
    for (uint8_t i = 0U; i < len; i++) {
        crc ^= data[i];
        for (uint8_t bit = 0U; bit < 8U; bit++) {
            if (crc & 0x80U) {
                crc = (uint8_t)((crc << 1) ^ 0x07U);
            } else {
                crc <<= 1;
            }
        }
    }
    return crc;
}

static void uart_send_bytes(const uint8_t *buf, uint8_t len) {
    PRR &= (uint8_t)~(1 << PRUSART0);

    UBRR0H = (uint8_t)(UBRR_VAL >> 8);
    UBRR0L = (uint8_t)(UBRR_VAL & 0xFFU);
    UCSR0A = 0x00U;
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
    UCSR0B = (1 << TXEN0);

    for (uint8_t i = 0U; i < len; i++) {
        while (!(UCSR0A & (1 << UDRE0))) {
        }
        UCSR0A |= (1 << TXC0);
        UDR0 = buf[i];
    }

    while (!(UCSR0A & (1 << TXC0))) {
    }

    UCSR0B = 0x00U;
    PRR |= (1 << PRUSART0);
}

static void build_and_send_packet(uint16_t pressure_kpa, uint8_t flags, uint16_t seq) {
    uint8_t pkt[PACKET_LEN];
    pkt[0] = PACKET_START_BYTE;
    pkt[1] = DEVICE_ID;
    pkt[2] = (uint8_t)(pressure_kpa >> 8);
    pkt[3] = (uint8_t)(pressure_kpa & 0xFFU);
    pkt[4] = flags;
    pkt[5] = (uint8_t)(seq >> 8);
    pkt[6] = (uint8_t)(seq & 0xFFU);
    pkt[7] = crc8_compute(pkt, PACKET_LEN - 1U);

    uart_send_bytes(pkt, PACKET_LEN);
}

int main(void) {
    MCUSR &= (uint8_t)~(1 << WDRF);
    wdt_disable();

    gpio_and_power_init();
    lcd_init();
    wdt_init_1s();

    uint16_t prev_pressure_kpa = 0U;
    uint8_t  has_prev_sample   = 0U;
    uint8_t  low_alarm         = 0U;
    uint8_t  seconds_elapsed   = 0U;
    uint16_t seq_counter       = 0U;

    wdt_wake_flag = 1U; /* Take baseline sample immediately at boot */

    while (1) {
        if (wdt_wake_flag) {
            wdt_wake_flag = 0U;

            uint16_t raw          = adc_read_a0();
            uint16_t pressure_kpa = adc_to_kpa(raw);

            uint8_t rapid_drop = 0U;
            if (has_prev_sample) {
                if ((prev_pressure_kpa > pressure_kpa) &&
                    ((prev_pressure_kpa - pressure_kpa) > RAPID_DROP_KPA)) {
                    rapid_drop = 1U;
                }
                seconds_elapsed++;
            }
            prev_pressure_kpa = pressure_kpa;
            has_prev_sample   = 1U;

            /* Hysteresis: set < 180 kPa, clear only > 190 kPa */
            uint8_t prev_low_alarm = low_alarm;
            if (pressure_kpa < LOW_PRESSURE_SET_KPA) {
                low_alarm = 1U;
            } else if (pressure_kpa > LOW_PRESSURE_CLR_KPA) {
                low_alarm = 0U;
            }
            uint8_t low_alarm_raised = (!prev_low_alarm && low_alarm) ? 1U : 0U;

            uint8_t send_alarm_now = (low_alarm_raised || rapid_drop) ? 1U : 0U;
            uint8_t send_periodic  = 0U;

            if (seconds_elapsed >= REPORT_INTERVAL_SEC) {
                seconds_elapsed = 0U;
                send_periodic   = 1U;
            }

            if (send_alarm_now || send_periodic) {
                uint8_t flags = 0U;
                if (low_alarm)      flags |= FLAG_LOW_PRESSURE;
                if (rapid_drop)     flags |= FLAG_RAPID_DROP;
                if (send_alarm_now) flags |= FLAG_ALARM_PACKET;

                build_and_send_packet(pressure_kpa, flags, seq_counter);
                seq_counter++;
            }

            uint8_t alarm_active = (low_alarm || rapid_drop) ? 1U : 0U;
            alarm_led_set(alarm_active);
            lcd_update_status(pressure_kpa, low_alarm, rapid_drop,
                              seconds_elapsed, seq_counter);

            if (alarm_active) {
                buzzer_beep_2khz(350U);
            }
        }

        enter_power_down();
    }

    return 0;
}
