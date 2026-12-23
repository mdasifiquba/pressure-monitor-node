/*
 * Pressure Monitor Node - ATmega328P (Bare-Metal Register Implementation)
 * Target: Arduino Uno (ATmega328P @ 16 MHz) / Wokwi Simulator
 * Constraint: Direct register programming only (avr-libc headers allowed;
 *             no Arduino core functions such as analogRead, delay, Serial).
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

/* Set to 1 to also append a human-readable ASCII summary for text serial monitors */
#define UART_DEBUG_ASCII        0

static volatile uint8_t wdt_wake_flag = 0U;

ISR(WDT_vect) {
    /* Re-enable WDIE in Interrupt Mode (WDE=0) for continuous 1 s wakeups */
    WDTCSR |= (1 << WDIE);
    wdt_wake_flag = 1U;
}

/*
 * Configure GPIO directions/pull-ups and disable unused analog blocks to
 * eliminate floating CMOS input leakage and quiescent peripheral draw.
 */
static void gpio_and_power_init(void) {
    /* Disable Analog Comparator (saves ~30-70 uA) */
    ACSR = (1 << ACD);

    /* Disable digital input buffer on ADC0 / PC0 (A0) */
    DIDR0 = (1 << ADC0D);

    /* PORTB: PB5 (onboard LED) output LOW; remaining pins input pull-up */
    DDRB  = (1 << DDB5);
    PORTB = (uint8_t)~(1 << PB5);

    /* PORTC: PC0 (A0) analog input without pull-up; PC1..PC6 input pull-up */
    DDRC  = 0x00U;
    PORTC = (uint8_t)~(1 << PC0);

    /* PORTD: PD1 (UART TX) output idle HIGH; others input pull-up */
    DDRD  = (1 << DDD1);
    PORTD = 0xFFU;

    /* Gate all peripheral clocks in PRR until explicitly needed */
    PRR = (1 << PRTWI) | (1 << PRTIM2) | (1 << PRTIM0) |
          (1 << PRTIM1) | (1 << PRSPI) | (1 << PRUSART0) | (1 << PRADC);
}

/*
 * Configure Watchdog Timer in Interrupt Mode (WDIE=1, WDE=0) with ~1.0 s
 * timeout (WDP[3:0] = 0b0110 -> 128K WDT oscillator cycles).
 */
static void wdt_init_1s(void) {
    cli();
    wdt_reset();
    MCUSR &= (uint8_t)~(1 << WDRF);
    /* Timed sequence required to clear WDE and update prescaler */
    WDTCSR |= (1 << WDCE) | (1 << WDE);
    WDTCSR = (1 << WDIE) | (1 << WDP2) | (1 << WDP1);
    sei();
}

/*
 * Enter Power-Down sleep with Brown-Out Detector disabled during sleep.
 * Race-free check ensures a pending WDT interrupt cannot cause a missed wake.
 */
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

/*
 * Perform a single 10-bit ADC conversion on channel ADC0 (A0) using AVcc
 * reference and prescaler 128 (125 kHz ADC clock @ 16 MHz).
 * Power-gates ADC before and after conversion to minimize sleep current.
 */
static uint16_t adc_read_a0(void) {
    /* Enable ADC peripheral clock */
    PRR &= (uint8_t)~(1 << PRADC);

    /* AVcc reference (REFS0=1), right-adjusted, channel ADC0 (MUX[3:0]=0) */
    ADMUX = (1 << REFS0);

    /* Enable ADC, prescaler = 128 (16 MHz / 128 = 125 kHz, within 50-200 kHz spec) */
    ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1) | (1 << ADPS0);

    /* Discard first conversion after power-up (25 ADC clocks for S&H settle) */
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }

    /* Perform actual measurement conversion (13 ADC clocks) */
    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC)) {
    }
    uint16_t raw = ADC;

    /* Disable ADC analog circuitry before sleeping (saves ~250 uA) */
    ADCSRA = 0x00U;
    PRR |= (1 << PRADC);

    return raw;
}

/*
 * Convert 10-bit ADC count (0..1023) to pressure in kPa (0..450), rounded.
 */
static uint16_t adc_to_kpa(uint16_t raw) {
    return (uint16_t)(((uint32_t)raw * PRESSURE_MAX_KPA + (ADC_MAX_COUNTS / 2UL)) / ADC_MAX_COUNTS);
}

/*
 * Compute CRC-8/SMBus (polynomial 0x07, initial value 0x00, MSB-first).
 */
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

/*
 * Enable USART0, transmit a raw byte buffer at 9600 8N1, wait for TXC0
 * (full shift-register + stop-bit completion), then power-gate USART0.
 */
static void uart_send_bytes(const uint8_t *buf, uint8_t len) {
    PRR &= (uint8_t)~(1 << PRUSART0);

    UBRR0H = (uint8_t)(UBRR_VAL >> 8);
    UBRR0L = (uint8_t)(UBRR_VAL & 0xFFU);
    UCSR0A = 0x00U;                                   /* 1x baud rate (U2X0 = 0) */
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);           /* 8 data bits, no parity, 1 stop bit */
    UCSR0B = (1 << TXEN0);                            /* Enable transmitter only */

    for (uint8_t i = 0U; i < len; i++) {
        while (!(UCSR0A & (1 << UDRE0))) {
        }
        UCSR0A |= (1 << TXC0);                        /* Clear TXC0 by writing 1 */
        UDR0 = buf[i];
    }

    /* Critical: wait until last stop bit leaves TX pin before Power-Down sleep */
    while (!(UCSR0A & (1 << TXC0))) {
    }

    UCSR0B = 0x00U;                                   /* Disable TX (PD1 stays HIGH) */
    PRR |= (1 << PRUSART0);                           /* Power-gate USART0 */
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

            /* Rapid-drop check: > 20 kPa fall between two consecutive 1 s samples */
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

            /* Low-pressure alarm with hysteresis: set < 180 kPa, clear > 190 kPa */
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
                if (low_alarm) {
                    flags |= FLAG_LOW_PRESSURE;
                }
                if (rapid_drop) {
                    flags |= FLAG_RAPID_DROP;
                }
                if (send_alarm_now) {
                    flags |= FLAG_ALARM_PACKET;
                }

                build_and_send_packet(pressure_kpa, flags, seq_counter);
                seq_counter++;
            }
        }

        enter_power_down();
    }

    return 0;
}
