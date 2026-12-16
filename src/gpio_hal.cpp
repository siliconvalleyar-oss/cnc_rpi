#include "gpio_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>

// GPIO HAL using /sys/class/gpio (sysfs interface)
// Works on Raspberry Pi 4 and Pi 5 without external dependencies
// Single global init from main, no duplicate bcm2835_init()

// Global GPIO file descriptor (opaque)
int gpio_hal_fd = -1;

// GPIO base register offset (for reference, not used in sysfs mode)
// Default for Raspberry Pi 4/5: GPIO0 starts at physical address 0x3F200000
static int gpio_hal_gpio_base = 0x3F200000;

// Initialize GPIO subsystem using sysfs
// Must be called once at startup before any GPIO operations
bool gpio_hal_init(void) {
    if (gpio_hal_fd >= 0) {
        // Already initialized
        return true;
    }

    printf("GPIO HAL initialized (sysfs /sys/class/gpio)\n");
    gpio_hal_fd = 1;  // Mark as initialized (open file fds managed per-pin)
    return true;
}

// Write a GPIO pin (true = HIGH, false = LOW)
// Uses /sys/class/gpio/export and /sys/class/gpio/gpioN/value
bool gpio_hal_write(int gpio, bool value) {
    char path[64];
    int fd;
    char value_str[3];

    // Convert boolean to string
    snprintf(value_str, sizeof(value_str), "%s", value ? "1" : "0");

    // Use /sys/class/gpio/export if not already exported
    // First try to export
    int fd_export = open("/sys/class/gpio/export", O_WRONLY);
    if (fd_export >= 0) {
        dprintf(fd_export, "%d", gpio);
        close(fd_export);
    } else {
        // Already exported or permission issue - continue anyway
    }

    // Now write to the pin value file
    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/value", gpio);
    fd = open(path, O_WRONLY);
    if (fd < 0) {
        printf("Error: Could not open GPIO %d value (may need export first)\n", gpio);
        return false;
    }

    if (write(fd, value_str, 1) != 1) {
        printf("Error: Could not write to GPIO %d\n", gpio);
        close(fd);
        return false;
    }

    close(fd);
    return true;
}

// Read a GPIO pin (true = HIGH, false = LOW)
// Uses /sys/class/gpio/gpioN/value
bool gpio_hal_read(int gpio) {
    char path[64];
    int fd;
    char value;

    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/value", gpio);
    fd = open(path, O_RDONLY);
    if (fd < 0) {
        printf("Error: Could not open GPIO %d value for read\n", gpio);
        return false;
    }

    if (read(fd, &value, 1) != 1) {
        printf("Error: Could not read GPIO %d\n", gpio);
        close(fd);
        return false;
    }

    close(fd);
    return (value == '1');
}

// Set GPIO as output
bool gpio_hal_set_output(int gpio) {
    // Export if needed
    int fd = open("/sys/class/gpio/export", O_WRONLY);
    if (fd >= 0) {
        dprintf(fd, "%d", gpio);
        close(fd);
    } else {
        // Already exported
    }

    // Set direction to out
    char path[64];
    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/direction", gpio);
    fd = open(path, O_WRONLY);
    if (fd < 0) {
        printf("Error: Could not open GPIO %d direction\n", gpio);
        return false;
    }

    if (write(fd, "out", 3) != 3) {
        printf("Error: Could not set GPIO %d direction to out\n", gpio);
        close(fd);
        return false;
    }

    close(fd);
    return true;
}

// Set GPIO as input with pull-up
bool gpio_hal_set_input_pullup(int gpio) {
    // Export if needed
    int fd = open("/sys/class/gpio/export", O_WRONLY);
    if (fd >= 0) {
        dprintf(fd, "%d", gpio);
        close(fd);
    } else {
        // Already exported
    }

    // Set direction to in
    char path[64];
    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/direction", gpio);
    fd = open(path, O_WRONLY);
    if (fd < 0) {
        printf("Error: Could not open GPIO %d direction\n", gpio);
        return false;
    }

    if (write(fd, "in", 2) != 2) {
        printf("Error: Could not set GPIO %d direction to in\n", gpio);
        close(fd);
        return false;
    }

    // Set pull-up (some implementations support this via /sys)
    // For broad compatibility, we note this may not work on all Pis
    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/pullup", gpio);
    fd = open(path, O_WRONLY);
    if (fd >= 0) {
        if (write(fd, "up", 2) != 2) {
            printf("Warning: Could not set pull-up on GPIO %d\n", gpio);
        }
        close(fd);
    } else {
        printf("Warning: Pull-up sysfs not available on GPIO %d\n", gpio);
    }

    return true;
}

// Delay in microseconds using clock_nanosleep for precision
void gpio_hal_delay_us(uint64_t us) {
    struct timespec req;
    req.tv_sec = 0;
    req.tv_nsec = (long)(us * 1000);  // Convert us to ns
    nanosleep(&req, NULL);
}

// Delay in milliseconds
void gpio_hal_delay_ms(uint64_t ms) {
    struct timespec req;
    req.tv_sec = (time_t)ms / 1000;
    req.tv_nsec = (long)((ms % 1000) * 1000000);
    nanosleep(&req, NULL);
}

// Close GPIO subsystem
void gpio_hal_close(void) {
    if (gpio_hal_fd >= 0) {
        // gpiod_line_release would go here if using libgpiod
        gpio_hal_fd = -1;
    }
    printf("GPIO HAL closed\n");
}

// Set global GPIO base (for register-mapped access - not used in sysfs mode)
void gpio_hal_set_base(int base) {
    gpio_hal_gpio_base = base;
    // No-op in sysfs mode
}