/**
 * @file main.cpp
 * @brief Punto de entrada del controlador CNC: calibración del eje.
 *
 * @details Ejecuta la calibración de los dos topes del eje (GPIO4 derecho y
 * GPIO13 izquierdo), informa el recorrido útil y guarda el resultado en
 * limits.json para el arranque de la máquina.
 *
 * Uso:
 *   ./bin/App                 Calibra el eje con los valores por defecto
 *   ./bin/App --version       Muestra la versión y termina
 *   ./bin/App --help          Muestra las opciones
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include "stepper_axis.hpp"

// Versión por defecto si el Makefile no la define.
#ifndef VERSION
#define VERSION "dev"
#endif

namespace {

void print_help(const char* prog) {
    std::printf(
        "Uso: %s [opciones]\n"
        "\n"
        "Calibra el eje: busca el tope derecho (GPIO4) y el izquierdo (GPIO13),\n"
        "aproxima ambos bordes despacio y deja el eje en el origen derecho.\n"
        "\n"
        "Opciones:\n"
        "  --fast-delay US   Retardo por paso en la búsqueda rápida (400)\n"
        "  --slow-delay US   Retardo por paso en la aproximación fina (1500)\n"
        "  --release PASOS   Retracción para liberar un sensor (40)\n"
        "  --max-steps N     Tope de pasos por sentido (25000)\n"
        "  --steps-mm N      Pasos por mm del eje; 0 = no informar mm (0)\n"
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

/** @brief Guarda el resultado de la calibración para el arranque de la CNC.
 *  @details Se escribe el JSON a mano: el header nlohmann/json.hpp del proyecto
 *  es solo un placeholder y dump() devuelve "{}". */
bool save_limits(const cnc::AxisCalibration& cal,
                 const cnc::AxisConfig& config) {
    std::ofstream out("limits.json");
    if (!out) {
        std::printf("Error: no se pudo escribir limits.json\n");
        return false;
    }

    out << "{\n";
    out << "    \"version\": \"" << VERSION << "\",\n";
    out << "    \"calibrado\": " << (cal.ok ? "true" : "false") << ",\n";
    out << "    \"origen\": \"derecho\",\n";
    out << "    \"tope_derecho\": " << cal.right_steps << ",\n";
    out << "    \"tope_izquierdo\": " << cal.travel_steps << ",\n";
    out << "    \"recorrido\": " << cal.travel_steps << ",\n";
    out << "    \"steps_per_mm\": " << config.steps_per_mm << ",\n";
    if (config.steps_per_mm > 0.0) {
        out << "    \"recorrido_mm\": "
            << cal.travel_steps / config.steps_per_mm << ",\n";
    }
    out << "    \"gpio_derecho\": " << cnc::PIN_IR << ",\n";
    out << "    \"gpio_izquierdo\": " << cnc::PIN_LIMIT13 << "\n";
    out << "}\n";

    out.close();
    if (!out) {
        std::printf("Error: falló la escritura de limits.json\n");
        return false;
    }
    std::printf("Guardado: limits.json\n");
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    cnc::AxisConfig config;
    bool save = true;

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

    if (!cnc::axis_init()) {
        return 1;
    }

    const cnc::AxisCalibration cal = cnc::axis_calibrate(config);

    if (save) {
        save_limits(cal, config);
    }

    // Se apaga el driver al terminar; el eje queda en el origen sin retención.
    cnc::axis_enable(false);
    cnc::axis_close();

    if (!cal.ok) {
        std::printf("Calibración incompleta: revise los sensores y repita.\n");
        return 2;
    }
    return 0;
}
