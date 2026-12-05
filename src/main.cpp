/**
 * @file main.cpp
 * @brief Punto de entrada del controlador CNC: calibración del eje y G-code.
 *
 * @details Calibra los dos topes (GPIO4 derecho, GPIO19 izquierdo), guarda el
 * resultado en limits.json y permite ejecutar G-code con límites suaves sobre
 * ese recorrido (G28, G0/G1, M114). Al salir siempre apaga el ENABLE del driver.
 *
 * Uso:
 *   ./bin/App                     Calibra el eje con los valores por defecto
 *   ./bin/App --gcode pieza.nc    Ejecuta G-code desde un archivo
 *   ./bin/App --gcode -           Ejecuta G-code desde la entrada estándar
 *   ./bin/App --probe             Muestra el estado de los sensores
 *   ./bin/App --help              Muestra las opciones
 */

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "axis_display.hpp"
#include "gcode_interpreter.hpp"
#include "machine_limits.hpp"
#include "stepper_axis.hpp"

// Versión por defecto si el Makefile no la define.
#ifndef VERSION
#define VERSION "dev"
#endif

namespace {

/**
 * @brief Cierra el eje al salir de cualquier camino de main.
 * @details Deja siempre el ENABLE del driver en inactivo (motor sin retención)
 * y libera bcm2835, también si se sale por un error.
 */
struct AxisSession {
    ~AxisSession() {
        cnc::axis_enable(false);
        cnc::display_close();
        cnc::axis_close();
    }
};

void print_sensors() {
    std::printf("      GPIO%d derecho  : %s (nivel %s)\n", cnc::PIN_IR,
                cnc::axis_sensor_right() ? "ACTIVO" : "libre",
                cnc::axis_raw_right() ? "HIGH" : "LOW");
    std::printf("      GPIO%d izquierdo: %s (nivel %s)\n", cnc::PIN_LIMIT_LEFT,
                cnc::axis_sensor_left() ? "ACTIVO" : "libre",
                cnc::axis_raw_left() ? "HIGH" : "LOW");
}

/** @brief Aviso de avance de la calibración: consola y OLED. */
void status_callback(const char* phase, int steps) {
    std::printf("      [%s] %d pasos\n", phase, steps);
    cnc::display_status(phase, steps);
}

void print_help(const char* prog) {
    std::printf(
        "Uso: %s [opciones]\n"
        "\n"
        "Calibra el eje: busca el tope derecho (GPIO4) y el izquierdo (GPIO19),\n"
        "aproxima ambos bordes despacio y deja el eje en el origen derecho.\n"
        "El resultado se guarda en limits.json y se usa como límite suave.\n"
        "\n"
        "Opciones:\n"
        "  --fast-delay US   Retardo por paso en la búsqueda rápida (400)\n"
        "  --slow-delay US   Retardo por paso en la aproximación fina (1500)\n"
        "  --release PASOS   Retracción para liberar un sensor (40)\n"
        "  --max-steps N     Tope de pasos por sentido (60000)\n"
        "  --steps-mm N      Pasos por mm del eje; 0 = no informar mm (0)\n"
        "  --gcode ARCHIVO   Ejecuta G-code del archivo (\"-\" = stdin)\n"
        "  --invert-dir      Invierte DIR si el eje gira al revés\n"
        "  --left-active-high  El final de carrera izquierdo activa en HIGH\n"
        "  --right-active-low  El sensor derecho (IR) activa en LOW\n"
        "  --probe           Muestra el estado de los sensores y termina\n"
        "  --watch MS        Muestrea los sensores durante MS y reporta flancos\n"
        "  --scan-inputs MS  Muestrea todos los GPIO para ubicar cada sensor\n"
        "  --pin-test        Revisa si GPIO4/GPIO19 tienen algo conectado\n"
        "  --jog N           Mueve N pasos (negativo = izquierda) y muestra\n"
        "                    los sensores (usa --slow-delay)\n"
        "  --no-save         No escribir limits.json\n"
        "  --version         Muestra la versión\n"
        "  --help            Muestra esta ayuda\n",
        prog);
}

/** @brief Lee el valor de una opción y termina si falta. */
const char* option_value(int argc, char** argv, int* index,
                         const char* option) {
    if (*index + 1 >= argc) {
        std::printf("Error: falta el valor de %s\n", option);
        std::exit(1);
    }
    return argv[++(*index)];
}

/** @brief Ejecuta un archivo de G-code (o stdin con "-"). */
int run_gcode(const char* path, cnc::MachineLimits& limits,
              const cnc::AxisConfig& config, bool save_limits) {
    std::FILE* file = std::strcmp(path, "-") == 0 ? stdin : std::fopen(path, "r");
    if (!file) {
        std::printf("Error: no se pudo abrir %s\n", path);
        return 1;
    }

    std::printf("--- G-code: %s\n", std::strcmp(path, "-") == 0 ? "stdin" : path);
    if (limits.calibrated) {
        std::printf("Límites cargados: recorrido %d pasos, origen %d pasos.\n",
                    limits.travel_steps, limits.origin_step);
        cnc::display_message("Limites cargados", "Recorrido OK");
    } else {
        std::printf("Aviso: limits.json no tiene una calibración válida; "
                    "G0/G1 se rechazan hasta ejecutar G28.\n");
        cnc::display_message("Sin calibrar", "Ejecute G28");
    }

    cnc::GcodeInterpreter interpreter(limits, config, status_callback,
                                      save_limits);
    char line[160];
    while (std::fgets(line, sizeof(line), file)) {
        if (!interpreter.execute(line)) {
            std::printf("  (comando rechazado)\n");
        }
    }

    if (file != stdin) {
        std::fclose(file);
    }
    return 0;
}

/** @brief Guarda la calibración como límites de máquina. */
void save_limits(const cnc::AxisCalibration& cal,
                 const cnc::AxisConfig& config) {
    cnc::MachineLimits limits;
    limits.calibrated = cal.ok;
    limits.travel_steps = cal.travel_steps;
    limits.left_step = -cal.travel_steps;
    limits.origin_step = cal.origin_steps;
    limits.steps_per_mm = config.steps_per_mm;
    cnc::limits_save(limits);
}

}  // namespace

int main(int argc, char** argv) {
    cnc::AxisConfig config;
    bool save = true;
    bool probe = false;
    bool watch = false;
    bool pin_test = false;
    int watch_ms = 0;
    int scan_ms = 0;
    int jog_steps = 0;
    const char* gcode_path = nullptr;

    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (std::strcmp(arg, "--version") == 0) {
            std::printf("CNC Controller v%s (calibración de eje)\n", VERSION);
            return 0;
        } else if (std::strcmp(arg, "--help") == 0 ||
                   std::strcmp(arg, "-h") == 0) {
            print_help(argv[0]);
            return 0;
        } else if (std::strcmp(arg, "--fast-delay") == 0) {
            config.fast_delay_us = std::atoi(option_value(argc, argv, &i, arg));
        } else if (std::strcmp(arg, "--slow-delay") == 0) {
            config.slow_delay_us = std::atoi(option_value(argc, argv, &i, arg));
        } else if (std::strcmp(arg, "--release") == 0) {
            config.release_steps = std::atoi(option_value(argc, argv, &i, arg));
        } else if (std::strcmp(arg, "--max-steps") == 0) {
            config.max_steps = std::atoi(option_value(argc, argv, &i, arg));
        } else if (std::strcmp(arg, "--steps-mm") == 0) {
            config.steps_per_mm = std::atof(option_value(argc, argv, &i, arg));
        } else if (std::strcmp(arg, "--gcode") == 0) {
            gcode_path = option_value(argc, argv, &i, arg);
        } else if (std::strcmp(arg, "--invert-dir") == 0) {
            config.invert_dir = true;
        } else if (std::strcmp(arg, "--left-active-high") == 0) {
            config.left_active_high = true;
        } else if (std::strcmp(arg, "--right-active-low") == 0) {
            config.right_active_high = false;
        } else if (std::strcmp(arg, "--probe") == 0) {
            probe = true;
        } else if (std::strcmp(arg, "--pin-test") == 0) {
            pin_test = true;
        } else if (std::strcmp(arg, "--scan-inputs") == 0) {
            scan_ms = std::atoi(option_value(argc, argv, &i, arg));
        } else if (std::strcmp(arg, "--watch") == 0) {
            watch = true;
            watch_ms = std::atoi(option_value(argc, argv, &i, arg));
        } else if (std::strcmp(arg, "--jog") == 0) {
            jog_steps = std::atoi(option_value(argc, argv, &i, arg));
        } else if (std::strcmp(arg, "--no-save") == 0) {
            save = false;
        } else {
            std::printf("Error: opción desconocida '%s' (ver --help)\n", arg);
            return 1;
        }
    }

    if (config.fast_delay_us <= 0 || config.slow_delay_us <= 0 ||
        config.release_steps <= 0 || config.max_steps <= 0) {
        std::printf("Error: los retardos, la retracción y el tope de pasos "
                    "deben ser mayores que 0.\n");
        return 1;
    }
    if (config.slow_delay_us < config.fast_delay_us) {
        std::printf("Aviso: --slow-delay menor que --fast-delay; la "
                    "aproximación fina será más rápida que la búsqueda.\n");
    }

    std::printf("CNC Controller v%s\n", VERSION);

    // Límites guardados: se leen antes de mover nada.
    cnc::MachineLimits limits;
    const bool limits_ok = cnc::limits_load(limits);
    if (limits_ok && limits.calibrated) {
        std::printf("limits.json: recorrido %d pasos, origen %d pasos",
                    limits.travel_steps, limits.origin_step);
        if (limits.steps_per_mm > 0.0) {
            std::printf(" (%.2f mm)",
                        static_cast<double>(limits.travel_steps) /
                            limits.steps_per_mm);
            if (config.steps_per_mm <= 0.0) {
                config.steps_per_mm = limits.steps_per_mm;
            }
        }
        std::printf("\n");
    } else if (limits_ok) {
        std::printf("limits.json: sin calibración válida.\n");
    }

    if (!cnc::axis_init()) {
        return 1;
    }
    AxisSession session;
    cnc::display_init();

    if (pin_test) {
        cnc::axis_pin_test();
        return 0;
    }

    if (scan_ms > 0) {
        cnc::axis_scan_inputs(scan_ms);
        return 0;
    }

    if (probe) {
        // Solo lectura: el driver queda desactivado y el eje no se mueve.
        cnc::axis_set_invert_direction(config.invert_dir);
        cnc::axis_set_left_active_high(config.left_active_high);
        cnc::axis_set_right_active_high(config.right_active_high);
        print_sensors();
        return 0;
    }

    if (watch) {
        // Muestreo de los sensores para revisar el cableado: se imprime cada
        // flanco con el tiempo transcurrido, sin mover el eje.
        cnc::axis_set_left_active_high(config.left_active_high);
        cnc::axis_set_right_active_high(config.right_active_high);
        bool prev_right = cnc::axis_raw_right();
        bool prev_left = cnc::axis_raw_left();
        std::printf("[watch] %d ms - inicial: derecho=%s izquierdo=%s\n",
                    watch_ms, prev_right ? "HIGH" : "LOW",
                    prev_left ? "HIGH" : "LOW");
        for (int t = 0; t < watch_ms; ++t) {
            cnc::axis_delay_ms(1);
            const bool right = cnc::axis_raw_right();
            const bool left = cnc::axis_raw_left();
            if (right != prev_right) {
                std::printf("[watch] %6d ms  GPIO%d -> %s\n", t, cnc::PIN_IR,
                            right ? "HIGH" : "LOW");
                prev_right = right;
            }
            if (left != prev_left) {
                std::printf("[watch] %6d ms  GPIO%d -> %s\n", t,
                            cnc::PIN_LIMIT_LEFT, left ? "HIGH" : "LOW");
                prev_left = left;
            }
        }
        std::printf("[watch] fin: derecho=%s izquierdo=%s\n",
                    prev_right ? "HIGH" : "LOW", prev_left ? "HIGH" : "LOW");
        return 0;
    }

    if (jog_steps != 0) {
        // Prueba corta de sentido de giro y de los sensores.
        cnc::axis_set_invert_direction(config.invert_dir);
        cnc::axis_set_left_active_high(config.left_active_high);
        cnc::axis_set_right_active_high(config.right_active_high);
        std::printf("[jog] Antes:\n");
        print_sensors();
        cnc::axis_enable(true);
        std::printf("[jog] Moviendo %d pasos...\n", jog_steps);
        // Se avanza por tramos para poder seguir los sensores en el recorrido.
        constexpr int CHUNK = 1000;
        const int total = std::abs(jog_steps);
        const int sign = jog_steps > 0 ? 1 : -1;
        int done = 0;
        while (done < total) {
            const int chunk = std::min(CHUNK, total - done);
            cnc::axis_move(sign * chunk, config.slow_delay_us);
            done += chunk;
            std::printf("      %d/%d pasos\n", done, total);
            print_sensors();
            if ((sign > 0 && cnc::axis_sensor_right()) ||
                (sign < 0 && cnc::axis_sensor_left())) {
                std::printf("      Sensor del sentido del avance activo: fin del "
                            "recorrido.\n");
                break;
            }
        }
        cnc::axis_enable(false);
        std::printf("[jog] Después:\n");
        print_sensors();
        return 0;
    }

    if (gcode_path != nullptr) {
        return run_gcode(gcode_path, limits, config, save);
    }

    // Sin argumentos: calibración completa del eje.
    const cnc::AxisCalibration cal =
        cnc::axis_calibrate(config, status_callback);

    if (save) {
        save_limits(cal, config);
    }

    if (cal.ok) {
        cnc::display_limits(0, -cal.travel_steps, cal.travel_steps,
                            cal.origin_steps, config.steps_per_mm);
    } else {
        cnc::display_message("Calibracion", "INCOMPLETA");
    }

    // El AxisSession deja el driver apagado al salir; el eje queda libre.
    if (!cal.ok) {
        std::printf("Calibración incompleta: revise los sensores y repita.\n");
        return 2;
    }
    return 0;
}
