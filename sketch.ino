#ifndef F_CPU
#define F_CPU 16000000UL /* 16 MHz for Uno/Wokwi; use 8 MHz RC for 3V coin cell */
#endif

#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>
#include <avr/wdt.h>
#include <util/delay.h>
#include <stdint.h>

/* Project settings */

#define UART_BAUD       9600UL
#define PRESSURE_MAX    450U
#define ADC_MAX         1023U

#define LOW_LIMIT       180U
#define CLEAR_LIMIT     190U
#define DROP_LIMIT      20U
#define REPORT_TIME     30U

#define PACKET_SIZE     8U
#define START_BYTE      0xAAU
#define DEVICE_ID       0x01U

#define LOW_FLAG        (1U << 0)
#define DROP_FLAG       (1U << 1)
#define ALARM_FLAG      (1U << 2)

#define LCD_ADDRESS     (0x27U << 1)
#define LCD_RS          0x01U
#define LCD_ENABLE      0x04U
#define LCD_BACKLIGHT   0x08U /* Set 0x00U to save battery on 3V hardware */

#define UART_VALUE      ((F_CPU / (16UL * UART_BAUD)) - 1UL)

volatile uint8_t wake_up = 0;

/* Watchdog Timer */

ISR(WDT_vect)
{
    wake_up = 1;
}

static void watchdog_init(void)
{
    cli();

    wdt_reset();
    MCUSR &= ~(1 << WDRF);

    WDTCSR = (1 << WDCE) | (1 << WDE);
    WDTCSR = (1 << WDIE) | (1 << WDP2) | (1 << WDP1);

    sei();
}

static void sleep_mode_start(void)
{
    set_sleep_mode(SLEEP_MODE_PWR_DOWN);

    cli();

    if (!wake_up)
    {
        sleep_enable();
        sleep_bod_disable();
        sei();
        sleep_cpu();
        sleep_disable();
    }

    sei();
}

/* Hardware initialization */

static void hardware_init(void)
{
    ACSR = (1 << ACD);
    DIDR0 = (1 << ADC0D);

    DDRB = (1 << DDB5);
    PORTB = (uint8_t)~(1 << PB5);

    DDRC = 0x00;
    PORTC = (uint8_t)~((1 << PC0) | (1 << PC4) | (1 << PC5));

    DDRD = (1 << DDD1) | (1 << DDD3) | (1 << DDD4);
    PORTD = (uint8_t)~((1 << PORTD3) | (1 << PORTD4));

    PRR = (1 << PRTWI) | (1 << PRTIM2) |
          (1 << PRTIM0) | (1 << PRTIM1) |
          (1 << PRSPI) | (1 << PRUSART0) |
          (1 << PRADC);
}

/* Read pressure from potentiometer */

static uint16_t read_pressure_adc(void)
{
    PRR &= ~(1 << PRADC);

    ADMUX = (1 << REFS0);

    ADCSRA = (1 << ADEN) |
             (1 << ADPS2) |
             (1 << ADPS1) |
             (1 << ADPS0);

    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC));

    ADCSRA |= (1 << ADSC);
    while (ADCSRA & (1 << ADSC));

    uint16_t adc_value = ADC;

    ADCSRA = 0;
    PRR |= (1 << PRADC);

    return adc_value;
}

static uint16_t convert_pressure(uint16_t adc_value)
{
    return (uint16_t)(((uint32_t)adc_value * PRESSURE_MAX + ADC_MAX / 2)
                      / ADC_MAX);
}

/* I2C communication */

static void i2c_init(void)
{
    PRR &= ~(1 << PRTWI);

    TWSR = 0;
    TWBR = 72;
    TWCR = (1 << TWEN);
}

static void i2c_stop(void)
{
    TWCR = (1 << TWINT) | (1 << TWSTO) | (1 << TWEN);

    uint16_t timeout = 10000;
    while (TWCR & (1 << TWSTO))
    {
        if (--timeout == 0)
            break;
    }
}

static uint8_t i2c_wait(void)
{
    uint16_t timeout = 10000;

    while (!(TWCR & (1 << TWINT)))
    {
        if (--timeout == 0)
            return 0;
    }

    return 1;
}

static uint8_t i2c_start(uint8_t address)
{
    TWCR = (1 << TWINT) | (1 << TWSTA) | (1 << TWEN);

    if (!i2c_wait())
        return 0;

    uint8_t status = TWSR & 0xF8;
    if (status != 0x08 && status != 0x10)
        return 0;

    TWDR = address;
    TWCR = (1 << TWINT) | (1 << TWEN);

    if (!i2c_wait())
        return 0;

    return (TWSR & 0xF8) == 0x18;
}

static uint8_t i2c_write(uint8_t data)
{
    TWDR = data;
    TWCR = (1 << TWINT) | (1 << TWEN);

    if (!i2c_wait())
        return 0;

    return (TWSR & 0xF8) == 0x28;
}

static void i2c_disable(void)
{
    TWCR = 0;
    PRR |= (1 << PRTWI);
}

/* LCD functions */

static void lcd_nibble(uint8_t data, uint8_t mode)
{
    uint8_t value = (data & 0xF0) | mode | LCD_BACKLIGHT;

    if (i2c_start(LCD_ADDRESS))
    {
        if (i2c_write(value | LCD_ENABLE))
        {
            _delay_us(1);
            i2c_write(value);
        }
    }

    i2c_stop();
    _delay_us(50);
}

static void lcd_send(uint8_t data, uint8_t mode)
{
    lcd_nibble(data, mode);
    lcd_nibble((uint8_t)(data << 4), mode);
}

static void lcd_command(uint8_t command)
{
    lcd_send(command, 0);
}

static void lcd_character(uint8_t character)
{
    lcd_send(character, LCD_RS);
}

static void lcd_init(void)
{
    i2c_init();

    _delay_ms(50);

    lcd_nibble(0x30, 0);
    _delay_ms(5);

    lcd_nibble(0x30, 0);
    _delay_us(150);

    lcd_nibble(0x30, 0);
    lcd_nibble(0x20, 0);

    lcd_command(0x28);
    lcd_command(0x0C);
    lcd_command(0x06);
    lcd_command(0x01);

    _delay_ms(2);

    i2c_disable();
}

static void lcd_print_line(uint8_t row, const char *message)
{
    lcd_command(row == 0 ? 0x80 : 0xC0);

    for (uint8_t i = 0; i < 16; i++)
    {
        lcd_character((uint8_t)(message[i] ? message[i] : ' '));
    }
}

static void lcd_update(uint16_t pressure,
                       uint8_t low_alarm,
                       uint8_t rapid_drop,
                       uint8_t elapsed,
                       uint16_t sequence)
{
    char line1[17] = "P:000 kPa NORMAL";
    char line2[17] = "TX:30s  SEQ:0000";

    line1[2] = '0' + (pressure / 100) % 10;
    line1[3] = '0' + (pressure / 10) % 10;
    line1[4] = '0' + pressure % 10;

    if (low_alarm)
    {
        const char *message = "!ALARM";

        for (uint8_t i = 0; i < 6; i++)
            line1[10 + i] = message[i];
    }
    else if (rapid_drop)
    {
        const char *message = "!DROP!";

        for (uint8_t i = 0; i < 6; i++)
            line1[10 + i] = message[i];
    }

    if (low_alarm)
    {
        const char *message;

        if (rapid_drop)
            message = "LOW+DRP ";
        else if (pressure < LOW_LIMIT)
            message = "LOW<180 ";
        else
            message = "HLD<=190";

        for (uint8_t i = 0; i < 8; i++)
            line2[i] = message[i];
    }
    else if (rapid_drop)
    {
        const char *message = "DROP>20 ";

        for (uint8_t i = 0; i < 8; i++)
            line2[i] = message[i];
    }
    else
    {
        uint8_t remaining = REPORT_TIME - elapsed;

        line2[3] = '0' + remaining / 10;
        line2[4] = '0' + remaining % 10;
    }

    line2[12] = '0' + (sequence / 1000) % 10;
    line2[13] = '0' + (sequence / 100) % 10;
    line2[14] = '0' + (sequence / 10) % 10;
    line2[15] = '0' + sequence % 10;

    i2c_init();

    lcd_print_line(0, line1);
    lcd_print_line(1, line2);

    i2c_disable();
}

/* LED and buzzer */

static void alarm_led(uint8_t enabled)
{
    if (enabled)
    {
        PORTD |= (1 << PORTD4);
        PORTB |= (1 << PORTB5);
    }
    else
    {
        PORTD &= ~(1 << PORTD4);
        PORTB &= ~(1 << PORTB5);
    }
}

static void buzzer_beep(uint16_t duration)
{
    PRR &= ~(1 << PRTIM2);

    TCNT2 = 0;
    OCR2A = 62;
    OCR2B = 62;

    TCCR2A = (1 << COM2B0) | (1 << WGM21);
    TCCR2B = (1 << CS22);

    while (duration--)
        _delay_ms(1);

    TCCR2A = 0;
    TCCR2B = 0;

    PORTD &= ~(1 << PORTD3);

    PRR |= (1 << PRTIM2);
}

/* CRC-8 calculation */

static uint8_t calculate_crc(const uint8_t *data, uint8_t length)
{
    uint8_t crc = 0;

    for (uint8_t i = 0; i < length; i++)
    {
        crc ^= data[i];

        for (uint8_t bit = 0; bit < 8; bit++)
        {
            if (crc & 0x80)
                crc = (uint8_t)((crc << 1) ^ 0x07);
            else
                crc = (uint8_t)(crc << 1);
        }
    }

    return crc;
}

/* UART communication */

static void uart_send(const uint8_t *data, uint8_t length)
{
    PRR &= ~(1 << PRUSART0);

    UBRR0H = (uint8_t)(UART_VALUE >> 8);
    UBRR0L = (uint8_t)UART_VALUE;

    UCSR0A = 0;
    UCSR0C = (1 << UCSZ01) | (1 << UCSZ00);
    UCSR0B = (1 << TXEN0);

    for (uint8_t i = 0; i < length; i++)
    {
        while (!(UCSR0A & (1 << UDRE0)));

        UCSR0A = (1 << TXC0);
        UDR0 = data[i];
    }

    while (!(UCSR0A & (1 << TXC0)));

    UCSR0B = 0;
    PRR |= (1 << PRUSART0);
}

/* Create and send data packet */

static void send_packet(uint16_t pressure,
                        uint8_t flags,
                        uint16_t sequence)
{
    uint8_t packet[PACKET_SIZE];

    packet[0] = START_BYTE;
    packet[1] = DEVICE_ID;

    packet[2] = (uint8_t)(pressure >> 8);
    packet[3] = (uint8_t)(pressure & 0xFF);

    packet[4] = flags;

    packet[5] = (uint8_t)(sequence >> 8);
    packet[6] = (uint8_t)(sequence & 0xFF);

    packet[7] = calculate_crc(packet, 7);

    uart_send(packet, PACKET_SIZE);
}

/* Main program */

int main(void)
{
    MCUSR &= ~(1 << WDRF);
    wdt_disable();

    hardware_init();
    lcd_init();
    watchdog_init();

    uint16_t previous_pressure = 0;
    uint16_t sequence_number = 0;

    uint8_t first_sample = 0;
    uint8_t low_alarm = 0;
    uint8_t elapsed_seconds = 0;

    wake_up = 1;

    while (1)
    {
        if (wake_up)
        {
            cli();
            wake_up = 0;
            sei();

            uint16_t adc_value = read_pressure_adc();
            uint16_t pressure = convert_pressure(adc_value);

            uint8_t rapid_drop = 0;

            if (first_sample)
            {
                if (previous_pressure > pressure &&
                    previous_pressure - pressure > DROP_LIMIT)
                {
                    rapid_drop = 1;
                }

                elapsed_seconds++;
            }

            previous_pressure = pressure;
            first_sample = 1;

            /* Low pressure alarm with hysteresis */

            uint8_t old_alarm = low_alarm;

            if (pressure < LOW_LIMIT)
                low_alarm = 1;
            else if (pressure > CLEAR_LIMIT)
                low_alarm = 0;

            uint8_t alarm_started = (!old_alarm && low_alarm);

            uint8_t send_alarm = alarm_started || rapid_drop;
            uint8_t send_periodic = 0;

            if (elapsed_seconds >= REPORT_TIME)
            {
                elapsed_seconds = 0;
                send_periodic = 1;
            }

            if (send_alarm || send_periodic)
            {
                uint8_t flags = 0;

                if (low_alarm)
                    flags |= LOW_FLAG;

                if (rapid_drop)
                    flags |= DROP_FLAG;

                if (send_alarm)
                    flags |= ALARM_FLAG;

                send_packet(pressure, flags, sequence_number);
                sequence_number++;
            }

            uint8_t alarm_active = low_alarm || rapid_drop;

            alarm_led(alarm_active);

            lcd_update(pressure, low_alarm,
                       rapid_drop, elapsed_seconds,
                       sequence_number);

            if (alarm_active)
                buzzer_beep(350);
        }

        sleep_mode_start();
    }

    return 0;
}
