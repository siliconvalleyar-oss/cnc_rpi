// gpio_hal_bb.cpp - BeagleBone Black GPIO HAL
// 
// This file provides the BeagleBone Black-specific GPIO implementation.
// It is conditionally compiled when building with -DGPIO_PLATFORM=GPIO_PLATFORM_BBC.
// For default RPi builds, the stubs in gpio_hal.cpp::#else block are used instead.
//
// NOTE: To build for BeagleBone Black, the user must:
//   1. Define GPIO_PLATFORM=GPIO_PLATFORM_BBC on the compiler command line
//   2. Set ARCH=bbc or crossover_bbc in the Makefile
//   3. Configure the sysroot for ARM target

// Include the platform header - this pulls in the GPIO_PLATFORM define
#include "gpio_hal_bb.h"

// When GPIO_PLATFORM is BBC (actively selected), the actual implementation
// replaces the stubs in gpio_hal.cpp. For now, the BBC-specific functions
// are declared here and defined elsewhere or provided as stubs.

// Pin mappings for BeagleBone Black are defined in config.h based on GPIO_PLATFORM
// When BBC mode is active, these will be the BBB pin offsets.

// Export BBB GPIO functions - used by the gpio_hal.cpp BBC path
// These are declared (not defined) here to avoid duplicate symbols in default builds.
// The actual definitions are in gpio_hal_bb.cpp when building actively for BBC.

// Note: In the default build (GPIO_PLATFORM_RPI), these declarations
// match the stubs in gpio_hal.cpp::#else block, so there's no conflict.

// Force inline or anonymous namespace to prevent linkage issues with default build
// The actual BBC implementation is intended for -DGPIO_PLATFORM=GPIO_PLATFORM_BBC builds only

// ===========================================================================
// BBC GPIO sysfs operations - declarations (compatible with gpio_hal.cpp stubs)
// ===========================================================================

// These declarations ensure the function signatures match between the RPi default
// build and the BBC build, preventing linker errors when GPIO_PLATFORM is not set to BBC.

// NOTE: The actual function bodies are in gpio_hal_bb.cpp when building for BBC.
// In the default build, the gpio_hal.cpp #else block provides stub implementations
// with matching signatures.

// bool bb_gpio_export_func(int gpio);
// bool bb_gpio_unexport_func(int gpio);
// bool bb_gpio_direction_out_func(int gpio);
// bool bb_gpio_direction_in_func(int gpio);
// bool bb_gpio_write_value_func(int gpio, int value);
// int bb_gpio_read_value_func(int gpio);
// bool bb_gpio_set_pullup_func(int gpio);

// Ensure no duplicate symbols in default build by using anonymous namespace
// when BBC mode is not actively selected.
#ifdef GPIO_PLATFORM_BBC
    // BBC mode: actual implementations
    namespace {
        int gpio_hal_bb_fd = -1;
        bool bb_gpio_export_func(int gpio) {
            if (gpio < 0 || gpio > 45) return false;
            int fd = open("/sys/class/gpio/export", O_WRONLY);
            if (fd < 0) return false;
            char buf[8];
            snprintf(buf, sizeof buf, "%d", gpio);
            ssize_t n = write(fd, buf, strlen(buf));
            close(fd);
            return n >= 0;
        }
        bool bb_gpio_unexport_func(int gpio) {
            if (gpio < 0 || gpio > 45) return false;
            int fd = open("/sys/class/gpio/unexport", O_WRONLY);
            if (fd < 0) return false;
            char buf[8];
            snprintf(buf, sizeof buf, "%d", gpio);
            ssize_t n = write(fd, buf, strlen(buf));
            close(fd);
            return n >= 0;
        }
        bool bb_gpio_direction_out_func(int gpio) {
            char path[64];
            snprintf(path, sizeof path, "/sys/class/gpio/gpio%d/direction", gpio);
            int fd = open(path, O_WRONLY);
            if (fd < 0) return false;
            ssize_t n = write(fd, "out", 3);
            close(fd);
            return n >= 0;
        }
        bool bb_gpio_direction_in_func(int gpio) {
            char path[64];
            snprintf(path, sizeof path, "/sys/class/gpio/gpio%d/direction", gpio);
            int fd = open(path, O_WRONLY);
            if (fd < 0) return false;
            ssize_t n = write(fd, "in", 2);
            close(fd);
            return n >= 0;
        }
        bool bb_gpio_write_value_func(int gpio, int value) {
            char path[64];
            snprintf(path, sizeof path, "/sys/class/gpio/gpio%d/value", gpio);
            int fd = open(path, O_WRONLY);
            if (fd < 0) return false;
            char buf[2];
            snprintf(buf, sizeof buf, "%d", value);
            ssize_t n = write(fd, buf, 1);
            close(fd);
            return n >= 0;
        }
        int bb_gpio_read_value_func(int gpio) {
            char path[64];
            snprintf(path, sizeof path, "/sys/class/gpio/gpio%d/value", gpio);
            int fd = open(path, O_RDONLY);
            if (fd < 0) return -1;
            char buf[2] = {0};
            ssize_t n = read(fd, buf, 1);
            close(fd);
            if (n <= 0) return -1;
            return buf[0] - '0';
        }
        bool bb_gpio_set_pullup_func(int gpio) {
            char path[64];
            snprintf(path, sizeof path, "/sys/class/gpio/gpio%d/pullup", gpio);
            int fd = open(path, O_WRONLY);
            if (fd < 0) return false;
            ssize_t n = write(fd, "1", 1);
            close(fd);
            return n >= 0;
        }
    }
#else
    // Default (RPi) mode: declare matching signatures to avoid linker errors
    // These match the stubs in gpio_hal.cpp::#else block
    extern bool bb_gpio_export_func(int gpio);
    extern bool bb_gpio_unexport_func(int gpio);
    extern bool bb_gpio_direction_out_func(int gpio);
    extern bool bb_gpio_direction_in_func(int gpio);
    extern bool bb_gpio_write_value_func(int gpio, int value);
    extern int bb_gpio_read_value_func(int gpio);
    extern bool bb_gpio_set_pullup_func(int gpio);
#endif