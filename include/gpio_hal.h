#ifndef _GPIO_HAL_H_
#define _GPIO_HAL_H_

#include <stdint.h>
#include <stdbool.h>

// GPIO HAL using the Linux GPIO character device (/dev/gpiochipN, uAPI v2).
// Works on Raspberry Pi 3/4/5 without bcm2835 or libgpiod.
// No root needed if the user belongs to the "gpio" group.

// Initialize GPIO subsystem (call once at startup).
// Opens the Raspberry Pi gpiochip automatically ("pinctrl-rp1" on Pi 5,
// "pinctrl-bcm*" on Pi 1-4). Returns true on success.
bool gpio_hal_init(void);

// Initialize using an explicit chip path ("/dev/gpiochip0") or "auto".
bool gpio_hal_init_chip(const char* chip);

// Write a GPIO pin (true = HIGH, false = LOW). Pin must be a configured output.
bool gpio_hal_write(int gpio, bool value);

// Read a GPIO pin (true = HIGH, false = LOW).
bool gpio_hal_read(int gpio);

// Read a GPIO pin; returns false and sets *ok=false if the pin cannot be read.
bool gpio_hal_read_ok(int gpio, bool *ok);

// Read a GPIO pin; returns 0/1, or -1 if the pin is not requested/readable.
int gpio_hal_read_raw(int gpio);

// Configure GPIO as output (initial level LOW).
bool gpio_hal_set_output(int gpio);

// Configure GPIO as input with pull-up (or without if pullup=false).
bool gpio_hal_set_input(int gpio, bool pullup);
bool gpio_hal_set_input_pullup(int gpio);

// Precision timing (CLOCK_MONOTONIC, hybrid sleep + spin for the last 60 us).
int64_t gpio_hal_time_ns(void);
void gpio_hal_delay_us(uint64_t us);
// Espera activa hasta el instante absoluto t (CLOCK_MONOTONIC, nanosegundos).
void gpio_hal_wait_until_ns(int64_t t);
void gpio_hal_delay_ms(uint64_t ms);

// Best-effort real-time priority for the current thread (step generation).
void gpio_hal_realtime_thread(void);
// Return the current thread to normal scheduling (OLED, red, consola).
void gpio_hal_normal_thread(void);

// Close GPIO subsystem (call once at cleanup).
void gpio_hal_close(void);

const char* gpio_hal_chip_name(void);

// Kept for source compatibility.
extern int gpio_hal_fd;
void gpio_hal_set_base(int base);

#endif // _GPIO_HAL_H_
