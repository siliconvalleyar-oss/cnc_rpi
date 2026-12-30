#ifndef _GPIO_HAL_BB_H_
#define _GPIO_HAL_BB_H_

#include <stdint.h>
#include <stdbool.h>

// GPIO HAL for BeagleBone Black using sysfs and /dev/gpiochip.
// Works on BeagleBone Black (AM335x) and other ARM Linux systems.
// No root needed if sysfs gpio is accessible (may need permissions).

// Initialize GPIO subsystem using sysfs export.
// Requests the GPIO line and sets it as input or output.
// Returns true on success.
bool gpio_hal_bb_init_sysfs(void);

// Initialize GPIO subsystem using /dev/gpiochip (uAPI v2).
// Detects BeagleBone Black gpiochip and initializes lines.
// Returns true on success.
bool gpio_hal_bb_init_gpiochip(void);

// Hybrid init: try gpiochip first, then sysfs as fallback.
bool gpio_hal_bb_init(void);

// Write a GPIO pin (true = HIGH, false = LOW). Pin must be a configured output.
bool gpio_hal_bb_write(int gpio, bool value);

// Read a GPIO pin (true = HIGH, false = LOW).
bool gpio_hal_bb_read(int gpio);

// Read a GPIO pin; returns false and sets *ok=false if the pin cannot be read.
bool gpio_hal_bb_read_ok(int gpio, bool *ok);

// Read a GPIO pin; returns 0/1, or -1 if the pin is not requested/readable.
int gpio_hal_bb_read_raw(int gpio);

// Configure GPIO as output (initial level LOW).
bool gpio_hal_bb_set_output(int gpio);

// Configure GPIO as input with pull-up (or without if pullup=false).
bool gpio_hal_bb_set_input(int gpio, bool pullup);
bool gpio_hal_bb_set_input_pullup(int gpio);

// Precision timing (CLOCK_MONOTONIC, hybrid sleep + spin for the last 60 us).
int64_t gpio_hal_bb_time_ns(void);
void gpio_hal_bb_delay_us(uint64_t us);
void gpio_hal_bb_delay_ms(uint64_t ms);
void gpio_hal_bb_wait_until_ns(int64_t t);

// Best-effort real-time priority for the current thread (step generation).
void gpio_hal_bb_realtime_thread(void);

// Close GPIO subsystem (call once at cleanup).
void gpio_hal_bb_close(void);

const char* gpio_hal_bb_chip_name(void);

// Platform detection
extern bool gpio_hal_is_bbc;

// Kept for source compatibility.
extern int gpio_hal_bb_fd;
void gpio_hal_bb_set_base(int base);

#endif // _GPIO_HAL_BB_H_