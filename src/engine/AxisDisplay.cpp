/**
 * @file AxisDisplay.cpp
 * @brief Dibujo de la calibración del eje en la OLED SSD1306 (128x64).
 *
 * @details Usa la librería SSD1306 del proyecto sobre bcm2835 I2C. En
 * compilaciones de simulación no hay pantalla y las funciones no hacen nada.
 */

#include "axis_display.hpp"

#include <cstdio>

#ifdef BCM2835_SIMULATION

namespace cnc {

bool display_init() {
    std::printf("[sim] Sin display OLED\n");
    return false;
}

bool display_available() {
    return false;
}

void display_status(const char*, int) {}
void display_limits(int, int, int, int, double) {}
void display_message(const char*, const char*) {}
void display_close() {}

}  // namespace cnc

#else

#include <bcm2835.h>

#include "oled/SSD1306_OLED.hpp"

namespace cnc {

namespace {

SSD1306* g_oled = nullptr;

/** @brief Borra la pantalla y escribe hasta cinco líneas de texto. */
void render(const char* l1, const char* l2, const char* l3 = nullptr,
            const char* l4 = nullptr, const char* l5 = nullptr) {
    if (!g_oled) {
        return;
    }
    g_oled->clearDisplay();
    const char* lines[5] = {l1, l2, l3, l4, l5};
    for (int i = 0; i < 5; ++i) {
        if (lines[i] && lines[i][0] != '\0') {
            g_oled->drawText(0, static_cast<int>(i) * 12, lines[i], 1, 1);
        }
    }
    g_oled->display();
}

}  // namespace

bool display_init() {
    if (!bcm2835_i2c_begin()) {
        std::printf("[oled] No se pudo iniciar el I2C\n");
        return false;
    }
    bcm2835_i2c_setSlaveAddress(SSD1306_I2C_ADDR);
    bcm2835_i2c_setClockDivider(BCM2835_I2C_CLOCK_DIVIDER_2500);

    g_oled = new SSD1306(128, 64);
    if (!g_oled->initialize()) {
        delete g_oled;
        g_oled = nullptr;
        return false;
    }
    render("CNC - Eje", "Display OK");
    return true;
}

bool display_available() {
    return g_oled != nullptr;
}

void display_status(const char* phase, int steps) {
    if (!g_oled) {
        return;
    }
    char line2[24];
    char line3[24];
    std::snprintf(line2, sizeof(line2), "Pasos: %d", steps);
    std::snprintf(line3, sizeof(line3), "Buscando topes...");
    render("Calibrando el eje", phase, line2, line3);
}

void display_limits(int right_step, int left_step, int travel_steps,
                    int origin_step, double steps_per_mm) {
    if (!g_oled) {
        return;
    }
    char line2[24];
    char line3[24];
    char line4[24];
    char line5[24];
    std::snprintf(line2, sizeof(line2), "Der: paso %d", right_step);
    std::snprintf(line3, sizeof(line3), "Izq: paso %d", left_step);
    if (steps_per_mm > 0.0) {
        std::snprintf(line4, sizeof(line4), "Rec: %d (%.1f mm)", travel_steps,
                      static_cast<double>(travel_steps) / steps_per_mm);
    } else {
        std::snprintf(line4, sizeof(line4), "Recorrido: %d", travel_steps);
    }
    std::snprintf(line5, sizeof(line5), "Origen: paso %d", origin_step);
    render("Calibracion OK", line2, line3, line4, line5);
}

void display_message(const char* line1, const char* line2) {
    render(line1, line2);
}

void display_close() {
    bcm2835_i2c_end();
    // El objeto se conserva: apagar la pantalla borraría el resultado.
}

}  // namespace cnc

#endif  // BCM2835_SIMULATION
