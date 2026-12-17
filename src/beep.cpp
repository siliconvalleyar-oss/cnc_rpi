#include "beep.h"
#include "config.h"
#include "gpio_hal.h"
#include <stdio.h>

static bool g_beep_ready = false;
static bool g_beep_driver_conflict = false;

void beep_init(void) {
    g_beep_ready = false;
    g_beep_driver_conflict = false;
    if (cnf.beep_pin < 0) return;

    // Aviso si el pin del beep choca con otro uso conocido (EN del eje Z).
    if (cnf.beep_pin == EN_PIN_Z) {
        g_beep_driver_conflict = true;
        printf("Aviso: beep_pin = GPIO%d coincide con EN_PIN_Z (GPIO%d); beep deshabilitado\n",
               cnf.beep_pin, EN_PIN_Z);
        return;
    }

    if (!gpio_hal_set_output(cnf.beep_pin)) {
        printf("Aviso: no se pudo configurar el beep en GPIO%d\n", cnf.beep_pin);
        return;
    }
    gpio_hal_write(cnf.beep_pin, cnf.beep_level ? false : true); // reposo (apagado)
    g_beep_ready = true;
}

static void beep_set_active(bool on) {
    if (!g_beep_ready || cnf.beep_pin < 0) return;
    bool level = cnf.beep_level ? on : !on;
    gpio_hal_write(cnf.beep_pin, level);
}

void beep_tone(int ms) {
    if (!g_beep_ready || ms <= 0) return;
    if (g_beep_driver_conflict) return;  // no molestar el EN del eje Z
    beep_set_active(true);
    gpio_hal_delay_ms((uint64_t)ms);
    beep_set_active(false);
}

void beep_ok(void) { beep_tone(60); }

void beep_error(void) {
    beep_tone(80);
    if (g_beep_ready && !g_beep_driver_conflict) gpio_hal_delay_ms(60);
    beep_tone(80);
}

void beep_exit(void) { beep_tone(180); }

// Melodia de arranque: secuencia de tonos con pausas (buzzer activo).
void beep_startup(void) {
    static const int notes[] = { 120, 120, 120, 200, 120, 300 };
    static const int gaps[]  = { 70, 70, 70, 90, 70, 0 };
    for (size_t i = 0; i < sizeof(notes) / sizeof(notes[0]); i++) {
        beep_tone(notes[i]);
        if (gaps[i] > 0) gpio_hal_delay_ms((uint64_t)gaps[i]);
    }
}
