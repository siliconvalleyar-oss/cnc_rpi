/**
 * @file main.cpp
 * @brief Consola serie del controlador de un eje calibrado en el LPC1769.
 *
 * @details Al arrancar se leen los límites guardados en flash, se inicializa
 * el eje y se atienden líneas por UART0. Las líneas G-code se ejecutan con
 * GcodeInterpreter; además hay dos comandos de diagnóstico: HELP y PROBE.
 */

#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "board.hpp"
#include "gcode_interpreter.hpp"
#include "machine_limits.hpp"
#include "stepper_axis.hpp"

#ifndef FW_VERSION
#define FW_VERSION "1.1.0-lpc1769"
#endif

namespace {

cnc::MachineLimits g_limits;

/** @brief Aviso de avance de la calibración por la consola. */
void status_callback(const char* phase, int steps) {
    std::printf("      [%s] %d pasos\n", phase, steps);
}

/** @brief Muestra los dos sensores y los caracteres perdidos por la UART. */
void print_sensors() {
    std::printf("      P0.7 derecho  : %s (nivel %s)\n",
                cnc::axis_sensor_right() ? "ACTIVO" : "libre",
                cnc::axis_raw_right() ? "HIGH" : "LOW");
    std::printf("      P0.8 izquierdo: %s (nivel %s)\n",
                cnc::axis_sensor_left() ? "ACTIVO" : "libre",
                cnc::axis_raw_left() ? "HIGH" : "LOW");
    std::printf("      UART: %lu caracteres descartados\n",
                static_cast<unsigned long>(board::console_dropped_count()));
}

void print_help() {
    std::printf(
        "Comandos:\n"
        "  G28                Calibra los dos topes y guarda la calibración\n"
        "  G0/G1 X<mm> [F]    Movimiento con límites suaves\n"
        "  G90 / G91          Posicionamiento absoluto / relativo\n"
        "  G21                Unidades en milímetros\n"
        "  M114               Posición actual\n"
        "  M18 / M84          Desactiva el motor\n"
        "  PROBE              Estado crudo de los sensores\n"
        "  HELP               Esta ayuda\n");
}

/** @brief Copia la línea a mayúsculas para comparar comandos de consola. */
void uppercase_copy(const char* in, char* out, std::size_t size) {
    std::size_t i = 0;
    for (; in[i] && i + 1 < size; ++i) {
        out[i] = static_cast<char>(
            std::toupper(static_cast<unsigned char>(in[i])));
    }
    out[i] = '\0';
}

}  // namespace

int app_main() {
    board::init();
    std::setvbuf(stdout, nullptr, _IONBF, 0);

    cnc::axis_init();
    cnc::AxisConfig config;

    // La calibración se lee antes de imprimir para que la línea de arranque
    // lleve versión y flash juntas: scripts/flash_and_test.py la parsea como
    // una sola línea (banner + recorrido + origen).
    const bool calibrated = cnc::limits_load(g_limits) && g_limits.calibrated;
    if (calibrated && g_limits.steps_per_mm > 0.0) {
        config.steps_per_mm = g_limits.steps_per_mm;
    }

    std::printf("\nCNC Controller v%s (LPC1769)", FW_VERSION);
    if (calibrated) {
        std::printf(": recorrido %d pasos, origen %d pasos",
                    g_limits.travel_steps, g_limits.origin_step);
        if (g_limits.steps_per_mm > 0.0) {
            std::printf(" (%.2f mm)",
                        static_cast<double>(g_limits.travel_steps) /
                            g_limits.steps_per_mm);
        }
        std::printf("\n");
    } else {
        std::printf(": sin calibración en flash; ejecute G28\n");
    }
    std::printf("UART0 115200 8N1 - escriba HELP para los comandos\n");
    std::printf("Eje: STEP=P0.4 DIR=P0.5 EN=P0.6 derecho=P0.7 izquierdo=P0.8\n");

    cnc::GcodeInterpreter interpreter(g_limits, config, status_callback, true);

    char line[128];
    std::size_t length = 0;
    bool last_was_cr = false;
    std::printf("> ");

    for (;;) {
        char c = 0;
        if (!board::console_read_char(&c)) {
            continue;
        }

        // Un CRLF cuenta como un solo fin de línea.
        if (c == '\n' && last_was_cr) {
            last_was_cr = false;
            continue;
        }
        last_was_cr = (c == '\r');

        if (c == '\r' || c == '\n') {
            if (length == 0) {
                std::printf("\n> ");
                continue;
            }
            line[length] = '\0';
            std::printf("\n");

            char upper[128];
            uppercase_copy(line, upper, sizeof(upper));
            if (std::strcmp(upper, "HELP") == 0 ||
                std::strcmp(upper, "?") == 0) {
                print_help();
            } else if (std::strcmp(upper, "PROBE") == 0) {
                print_sensors();
            } else if (!interpreter.execute(line)) {
                std::printf("  (comando rechazado)\n");
            }

            length = 0;
            std::printf("> ");
        } else if (c == '\b' || c == 127) {
            if (length > 0) {
                --length;
                std::printf("\b \b");
            }
        } else if (c >= 32 && c < 127 && length + 1 < sizeof(line)) {
            line[length++] = c;
            board::console_putc(c);
        }
    }
}
