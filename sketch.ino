/*
 * Pressure Monitor Node - ATmega328P (Bare-Metal Register Implementation)
 * Target: Arduino Uno (ATmega328P @ 16 MHz) / Wokwi Simulator
 * Constraint: Direct register programming only (avr-libc headers allowed;
 *             no Arduino core functions such as analogRead, delay, Serial).
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>
#include <avr/wdt.h>
#include <stdint.h>

#define PRESSURE_MAX_KPA    450UL
#define ADC_MAX_COUNTS      1023UL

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

int main(void) {
    MCUSR &= (uint8_t)~(1 << WDRF);
    wdt_disable();

    gpio_and_power_init();
    wdt_init_1s();

    wdt_wake_flag = 1U; /* Take baseline sample immediately at boot */

    while (1) {
        if (wdt_wake_flag) {
            wdt_wake_flag = 0U;
            uint16_t raw = adc_read_a0();
            volatile uint16_t pressure_kpa = adc_to_kpa(raw);
            (void)pressure_kpa;
        }
        enter_power_down();
    }

    return 0;
}
