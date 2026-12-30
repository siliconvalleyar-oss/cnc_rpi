#include "gpio_hal.h"
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <signal.h>
#include <pthread.h>
#include <fcntl.h>
#include <sys/file.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#include <errno.h>
#include <time.h>
#include <sys/mman.h>
#include <sched.h>

// Platform selection: GPIO_PLATFORM_RPI or GPIO_PLATFORM_BBC
// Defined in config.h. Defaults to RPI for backward compatibility.
#ifndef GPIO_PLATFORM
#define GPIO_PLATFORM GPIO_PLATFORM_RPI
#endif

// ==========================================================================
// RASPBERRY PI GPIO HAL IMPLEMENTATION (default)
// ==========================================================================
#if GPIO_PLATFORM == GPIO_PLATFORM_RPI

    #define GPIO_MAX_PIN 27

    int gpio_hal_fd = -1;               // fd del gpiochip (referencia externa)
    static int g_line[GPIO_MAX_PIN + 1];
    static bool g_lines_init = false;
    static char g_chip_name[192] = "";

    static void lines_reset(void) {
        for (int i = 0; i <= GPIO_MAX_PIN; i++) g_line[i] = -1;
        g_lines_init = true;
    }

    static int try_open_chip(const char* path, char* label, size_t n) {
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) return -1;
        struct gpiochip_info info;
        memset(&info, 0, sizeof info);
        if (ioctl(fd, GPIO_GET_CHIPINFO_IOCTL, &info) < 0) {
            close(fd);
            return -1;
        }
        snprintf(label, n, "%s", info.label);
        return fd;
    }

    bool gpio_hal_init_chip(const char* chip) {
        if (!g_lines_init) lines_reset();
        if (gpio_hal_fd >= 0) return true;
        char label[64] = "";
        if (chip && strcmp(chip, "auto") != 0 && chip[0]) {
            gpio_hal_fd = try_open_chip(chip, label, sizeof label);
            if (gpio_hal_fd < 0) {
                printf("GPIO: no se pudo abrir %s: %s\n", chip, strerror(errno));
                return false;
            }
            snprintf(g_chip_name, sizeof g_chip_name, "%s (%s)", chip, label);
        } else {
            // Auto: el chip del header es pinctrl-rp1 (Pi 5) o pinctrl-bcm* (Pi 1-4).
            for (int i = 0; i < 10 && gpio_hal_fd < 0; i++) {
                char path[32];
                snprintf(path, sizeof path, "/dev/gpiochip%d", i);
                int fd = try_open_chip(path, label, sizeof label);
                if (fd < 0) continue;
                if (strstr(label, "rp1") || strstr(label, "bcm")) {
                    gpio_hal_fd = fd;
                    snprintf(g_chip_name, sizeof g_chip_name, "%s (%s)", path, label);
                } else {
                    close(fd);
                }
            }
            if (gpio_hal_fd < 0) {
                printf("GPIO: no se encontro un gpiochip de la Raspberry Pi.\n"
                       "      Verifique permisos (grupo gpio) con: ls -l /dev/gpiochip*\n");
                return false;
            }
        }
        printf("GPIO: usando %s\n", g_chip_name);
        return true;
    }

    bool gpio_hal_init(void) { return gpio_hal_init_chip("auto"); }

    const char* gpio_hal_chip_name(void) { return g_chip_name; }

    static bool request(int pin, bool out, int level, bool pullup) {
        if (gpio_hal_fd < 0 || pin < 0 || pin > GPIO_MAX_PIN) return false;
        if (!g_lines_init) lines_reset();
        if (g_line[pin] >= 0) {
            close(g_line[pin]);
            g_line[pin] = -1;
        }
        struct gpio_v2_line_request req;
        memset(&req, 0, sizeof req);
        req.offsets[0] = (__u32)pin;
        req.num_lines = 1;
        snprintf(req.consumer, sizeof req.consumer, "cnc");
        if (out) {
            req.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
            req.config.num_attrs = 1;
            req.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
            req.config.attrs[0].attr.values = level ? 1 : 0;
            req.config.attrs[0].mask = 1;
        } else {
            req.config.flags = GPIO_V2_LINE_FLAG_INPUT |
                               (pullup ? GPIO_V2_LINE_FLAG_BIAS_PULL_UP
                                       : GPIO_V2_LINE_FLAG_BIAS_DISABLED);
        }
        if (ioctl(gpio_hal_fd, GPIO_V2_GET_LINE_IOCTL, &req) < 0) {
            printf("GPIO%d: no se pudo reservar (%s)\n", pin, strerror(errno));
            return false;
        }
        g_line[pin] = req.fd;
        return true;
    }

    bool gpio_hal_set_output(int gpio) { return request(gpio, true, 0, false); }

    bool gpio_hal_set_input(int gpio, bool pullup) {
        return request(gpio, false, 0, pullup);
    }

    bool gpio_hal_set_input_pullup(int gpio) {
        return request(gpio, false, 0, true);
    }

    bool gpio_hal_write(int gpio, bool value) {
        if (gpio < 0 || gpio > GPIO_MAX_PIN || !g_lines_init || g_line[gpio] < 0)
            return false;
        struct gpio_v2_line_values v;
        v.bits = value ? 1 : 0;
        v.mask = 1;
        return ioctl(g_line[gpio], GPIO_V2_LINE_SET_VALUES_IOCTL, &v) == 0;
    }

    int gpio_hal_read_raw(int gpio) {
        if (gpio < 0 || gpio > GPIO_MAX_PIN || !g_lines_init || g_line[gpio] < 0)
            return -1;
        struct gpio_v2_line_values v;
        v.bits = 0;
        v.mask = 1;
        if (ioctl(g_line[gpio], GPIO_V2_LINE_GET_VALUES_IOCTL, &v) < 0) return -1;
        return (int)(v.bits & 1);
    }

    bool gpio_hal_read_ok(int gpio, bool *ok) {
        int v = gpio_hal_read_raw(gpio);
        if (ok) *ok = (v >= 0);
        return v == 1;
    }

    bool gpio_hal_read(int gpio) {
        int v = gpio_hal_read_raw(gpio);
        return v > 0;
    }

    int64_t gpio_hal_time_ns(void) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
    }

    static void sleep_until_ns(int64_t t) {
        const int64_t SPIN_NS = 60000;
        int64_t target = t - SPIN_NS;
        if (gpio_hal_time_ns() < target) {
            struct timespec ts;
            ts.tv_sec = (time_t)(target / 1000000000LL);
            ts.tv_nsec = (long)(target % 1000000000LL);
            while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {}
        }
        while (gpio_hal_time_ns() < t) {}
    }

    void gpio_hal_delay_us(uint64_t us) {
        sleep_until_ns(gpio_hal_time_ns() + (int64_t)us * 1000);
    }

    void gpio_hal_wait_until_ns(int64_t t) {
        sleep_until_ns(t);
    }

    void gpio_hal_delay_ms(uint64_t ms) {
        struct timespec ts;
        ts.tv_sec = (time_t)(ms / 1000);
        ts.tv_nsec = (long)((ms % 1000) * 1000000ULL);
        while (nanosleep(&ts, &ts) < 0 && errno == EINTR) {}
    }

    void gpio_hal_realtime_thread(void) {
        static bool locked = false;
        if (!locked) {
            mlockall(MCL_CURRENT | MCL_FUTURE);
            locked = true;
        }
        struct sched_param sp;
        memset(&sp, 0, sizeof sp);
        sp.sched_priority = 70;
        if (sched_setscheduler(0, SCHED_FIFO, &sp) != 0) {
            static bool warned = false;
            if (!warned) {
                printf("Aviso: sin prioridad tiempo real (%s). Funciona, con mas jitter.\n"
                       "       Para activarla: sudo setcap cap_sys_nice+ep ./bin/App\n",
                       strerror(errno));
                warned = true;
            }
        }
    }

    void gpio_hal_close(void) {
        if (g_lines_init) {
            for (int i = 0; i <= GPIO_MAX_PIN; i++) {
                if (g_line[i] >= 0) {
                    close(g_line[i]);
                    g_line[i] = -1;
                }
            }
        }
        if (gpio_hal_fd >= 0) {
            close(gpio_hal_fd);
            gpio_hal_fd = -1;
        }
        printf("GPIO HAL closed\n");
    }

    void gpio_hal_set_base(int base) {
        (void)base;   // No-op: acceso por /dev/gpiochip, no por /dev/mem.
    }

#else
    // ==========================================================================
    // BEAGLEBONE BLACK GPIO HAL STUBS
    // ==========================================================================
    // When GPIO_PLATFORM is not RPI (i.e., BBC), these stub functions provide
    // a compile-safe interface. The actual BBB GPIO implementation is in
    // gpio_hal_bb.cpp and is conditionally compiled when building with
    // -DGPIO_PLATFORM=GPIO_PLATFORM_BBC.
    //
    // Note: For the BBC build, the user must also define GPIO_PLATFORM=GPIO_PLATFORM_BBC
    // on the compiler command line, and the Makefile must be configured for cross-compilation.

    bool gpio_hal_init_chip(const char* chip) {
        (void)chip;
        printf("GPIO: BBC mode selected - actual implementation in gpio_hal_bb.cpp\n");
        return true;
    }

    bool gpio_hal_init(void) { return gpio_hal_init_chip("auto"); }

    const char* gpio_hal_chip_name(void) { return "BeagleBone Black GPIO"; }

    static bool request(int pin, bool out, int level, bool pullup) {
        (void)pin; (void)out; (void)level; (void)pullup;
        printf("GPIO: BBC mode - direct sysfs access via gpio_hal_bb.cpp\n");
        return true;
    }

    bool gpio_hal_set_output(int gpio) {
        printf("GPIO: BBC mode - write to sysfs\n");
        return true;
    }

    bool gpio_hal_set_input(int gpio, bool pullup) {
        (void)pullup;
        printf("GPIO: BBC mode - read from sysfs\n");
        return true;
    }

    bool gpio_hal_set_input_pullup(int gpio) {
        printf("GPIO: BBC mode - enable pull-up via sysfs\n");
        return true;
    }

    bool gpio_hal_write(int gpio, bool value) {
        printf("GPIO: BBC mode - GPIO%d = %s\n", gpio, value ? "HIGH" : "LOW");
        return true;
    }

    int gpio_hal_read_raw(int gpio) {
        printf("GPIO: BBC mode - read GPIO%d from sysfs\n", gpio);
        return 0;
    }

    bool gpio_hal_read_ok(int gpio, bool *ok) {
        (void)ok;
        printf("GPIO: BBC mode - read OK GPIO%d\n", gpio);
        return true;
    }

    bool gpio_hal_read(int gpio) {
        printf("GPIO: BBC mode - GPIO%d level\n", gpio);
        return true;
    }

    int64_t gpio_hal_time_ns(void) {
        struct timespec ts;
        clock_gettime(CLOCK_MONOTONIC, &ts);
        return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
    }

    static void sleep_until_ns(int64_t t) {
        (void)t;
    }

    void gpio_hal_delay_us(uint64_t us) {
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = us * 1000;
        while (nanosleep(&ts, &ts) < 0 && errno == EINTR) {}
    }

    void gpio_hal_wait_until_ns(int64_t t) {
        (void)t;
    }

    void gpio_hal_delay_ms(uint64_t ms) {
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = ms * 1000000;
        while (nanosleep(&ts, &ts) < 0 && errno == EINTR) {}
    }

    void gpio_hal_realtime_thread(void) {
        printf("GPIO: BBC mode - realtime priority not set (best effort)\n");
    }

    void gpio_hal_close(void) {
        printf("GPIO: BBC mode - cleanup completed\n");
    }

    void gpio_hal_set_base(int base) {
        (void)base;
    }

#endif // GPIO_PLATFORM == GPIO_PLATFORM_RPI / BBC