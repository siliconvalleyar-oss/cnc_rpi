#ifndef _GPIO_HAL_H_
#define _GPIO_HAL_H_

#include <stdint.h>
#include <stdbool.h>

// GPIO HAL initialization and control using libgpiod (v2)
// Works on Raspberry Pi 4 and Pi 5
// Single global init from main, no duplicate bcm2835_init()

// Initialize GPIO subsystem (call once at startup)
// Returns true on success, false on failure
bool gpio_hal_init(void);

// Write a GPIO pin (true = HIGH, false = LOW)
bool gpio_hal_write(int gpio, bool value);

// Read a GPIO pin (true = HIGH, false = LOW)
bool gpio_hal_read(int gpio);

// Read a GPIO pin; returns false en *ok si el pin no se pudo leer.
bool gpio_hal_read_ok(int gpio, bool *ok);

// Set GPIO as output
bool gpio_hal_set_output(int gpio);

// Set GPIO as input with pull-up
bool gpio_hal_set_input_pullup(int gpio);

// Delay in microseconds (precision timing using clock_nanosleep)
void gpio_hal_delay_us(uint64_t us);

// Delay in milliseconds
void gpio_hal_delay_ms(uint64_t ms);

// Close GPIO subsystem (call once at cleanup)
void gpio_hal_close(void);

// Global GPIO file descriptors (opaque)
extern int gpio_hal_fd;

// Set global GPIO base (for register-mapped access if needed)
void gpio_hal_set_base(int base);

#endif // _GPIO_HAL_H_