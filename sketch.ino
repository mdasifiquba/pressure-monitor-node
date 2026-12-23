/*
 * Pressure Monitor Node - ATmega328P (Bare-Metal Register Implementation)
 * Target: Arduino Uno (ATmega328P @ 16 MHz) / Wokwi Simulator
 * Constraint: Direct register programming only (avr-libc headers allowed;
 *             no Arduino core functions such as analogRead, delay, Serial).
 */

#define F_CPU 16000000UL

#include <avr/io.h>
#include <stdint.h>

#define PRESSURE_MAX_KPA    450UL
#define ADC_MAX_COUNTS      1023UL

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
    gpio_and_power_init();

    while (1) {
        uint16_t raw = adc_read_a0();
        volatile uint16_t pressure_kpa = adc_to_kpa(raw);
        (void)pressure_kpa;
    }

    return 0;
}
