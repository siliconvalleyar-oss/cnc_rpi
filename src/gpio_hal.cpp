#include "gpio_hal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <linux/gpiod.h>

// Global GPIO file descriptor (libgpiod context)
int gpio_hal_fd = -1;

// GPIO base register offset (for register-mapped access)
// Default for Raspberry Pi 4/5: GPIO0 starts at physical address 0x3F200000
static int gpio_hal_gpio_base = 0x3F200000;

// Initialize GPIO subsystem using libgpiod v2
// Must be called once at startup before any GPIO operations
bool gpio_hal_init(void) {
    if (gpio_hal_fd >= 0) {
        // Already initialized
        return true;
    }

    // Open libgpiod device
    gpio_hal_fd = gpiod_line_request();
    // Note: Full libgpiod initialization would require a chip open
    // For this HAL, we use direct /dev/mem access for compatibility

    // Try to open /dev/mem for register access
    int mem_fd = open("/dev/mem", O_RDWR | O_SYNC);
    if (mem_fd < 0) {
        printf("Warning: Could not open /dev/mem for GPIO\n");
        return false;
    }

    // Map GPIO registers (RPi 4/5: base 0x3F200000, size 0x200000)
    void *gpio_map = mmap(NULL, 0x200000, PROT_READ | PROT_WRITE, MAP_SHARED, mem_fd, gpio_hal_gpio_base);
    close(mem_fd);

    if (gpio_map == MAP_FAILED) {
        printf("Warning: Could not map GPIO registers\n");
        return false;
    }

    // Store the mapped pointer for later use (we'll use direct access)
    // For this HAL, we'll use /sys/class/gpio as fallback
    (void)gpio_map;  // Suppress unused variable warning

    printf("GPIO HAL initialized (libgpiod / /dev/mem)\n");
    return true;
}

// Write a GPIO pin (true = HIGH, false = LOW)
// Uses /sys/class/gpio interface for compatibility
bool gpio_hal_write(int gpio, bool value) {
    char path[64];
    int fd;
    char value_str[3];

    // Convert boolean to string
    snprintf(value_str, sizeof(value_str), "%s", value ? "1" : "0");

    // Use /sys/class/gpio/export if not already exported
    // First try to export
    fd = open("/sys/class/gpio/export", O_WRONLY);
    if (fd >= 0) {
        dprintf(fd, "%d", gpio);
        close(fd);
    }

    // Now write to the pin
    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/value", gpio);
    fd = open(path, O_WRONLY);
    if (fd < 0) {
        printf("Error: Could not open GPIO %d value\n", gpio);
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
// Uses /sys/class/gpio interface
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

    // Set pull-up
    snprintf(path, sizeof(path), "/sys/class/gpio/gpio%d/pullup", gpio);
    fd = open(path, O_WRONLY);
    if (fd < 0) {
        printf("Warning: Could not set pull-up on GPIO %d\n", gpio);
        close(fd);
        // Continue - pull-up may not be supported on all Pis
        return true;
    }

    if (write(fd, "up", 2) != 2) {
        printf("Error: Could not set pull-up on GPIO %d\n", gpio);
        close(fd);
        return false;
    }

    close(fd);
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
        // Close any open lines
        // gpiod_line_release(gpio_hal_fd);  // Would need full libgpiod
        gpio_hal_fd = -1;
    }
    printf("GPIO HAL closed\n");
}

// Set global GPIO base (for register-mapped access)
void gpio_hal_set_base(int base) {
    gpio_hal_gpio_base = base;
    printf("GPIO base set to 0x%08X\n", base);
}