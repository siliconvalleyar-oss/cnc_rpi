/**
 * @file GcodeInterpreter.cpp
 * @brief G28, G0/G1 con límites suaves y M114 sobre el eje calibrado.
 *
 * @details El eje se mueve en pasos; X en milímetros se convierte con
 * steps_per_mm. Si no hay steps_per_mm configurado, X se interpreta en pasos y
 * el avance se hace con fast_delay_us.
 */

#include "gcode_interpreter.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <strings.h>
#include <string>

namespace cnc {

namespace {

/** @brief Rango de retardo por paso que se admite al convertir el avance F. */
constexpr int MIN_DELAY_US = 200;
constexpr int MAX_DELAY_US = 20000;

/** @brief Pasa a mayúsculas la línea y descarta comentarios. */
std::string clean_line(const char* line) {
    std::string out;
    bool in_paren = false;
    for (const char* p = line; *p; ++p) {
        if (*p == '(') {
            in_paren = true;
            continue;
        }
        if (*p == ')') {
            in_paren = false;
            continue;
        }
        if (*p == ';' || *p == '\n' || *p == '\r') {
            break;
        }
        if (!in_paren) {
            out.push_back(static_cast<char>(::toupper(static_cast<unsigned char>(*p))));
        }
    }
    return out;
}

}  // namespace

GcodeInterpreter::GcodeInterpreter(MachineLimits& limits,
                                   const AxisConfig& config,
                                   AxisStatusCallback status,
                                   bool save_limits)
    : limits_(limits),
      config_(config),
      status_(status),
      save_limits_(save_limits) {
    position_steps_ = limits_.origin_step;
}

bool GcodeInterpreter::home() {
    std::printf("G28: calibrando los dos topes...\n");
    const AxisCalibration cal = axis_calibrate(config_, status_);
    if (!cal.ok) {
        std::printf("G28: calibración incompleta; el eje no quedó referenciado.\n");
        limits_.calibrated = false;
        return false;
    }

    limits_.calibrated = true;
    limits_.travel_steps = cal.travel_steps;
    limits_.left_step = -cal.travel_steps;
    limits_.origin_step = cal.origin_steps;
    if (config_.steps_per_mm > 0.0) {
        limits_.steps_per_mm = config_.steps_per_mm;
    }
    if (save_limits_) {
        limits_save(limits_);
    }

    position_steps_ = cal.origin_steps;
    std::printf("G28: origen en el paso %d, recorrido %d pasos.\n",
                position_steps_, limits_.travel_steps);
    return true;
}

bool GcodeInterpreter::move_to(int target_steps, double feed_mm_min) {
    if (!limits_.calibrated || limits_.travel_steps <= 0) {
        std::printf("Error: el eje no está calibrado; ejecute G28.\n");
        return false;
    }

    // Límites suaves: entre el tope derecho (0) y el izquierdo (-recorrido).
    const int min_steps = -limits_.travel_steps;
    int target = target_steps;
    if (target > 0) {
        std::printf("Aviso: X fuera del recorrido; se limita al tope derecho.\n");
        target = 0;
    } else if (target < min_steps) {
        std::printf("Aviso: X fuera del recorrido; se limita al tope izquierdo.\n");
        target = min_steps;
    }

    const int delta = target - position_steps_;
    if (delta == 0) {
        if (limits_.steps_per_mm > 0.0) {
            std::printf("Sin movimiento: ya está en X = %.3f mm.\n",
                        -static_cast<double>(position_steps_) /
                            limits_.steps_per_mm);
        } else {
            std::printf("Sin movimiento: ya está en el paso %d.\n",
                        position_steps_);
        }
        return true;
    }

    int delay_us = config_.fast_delay_us;
    if (limits_.steps_per_mm > 0.0 && feed_mm_min > 0.0) {
        delay_us = static_cast<int>(60000000.0 /
                                    (feed_mm_min * limits_.steps_per_mm));
        if (delay_us < MIN_DELAY_US) {
            delay_us = MIN_DELAY_US;
        }
        if (delay_us > MAX_DELAY_US) {
            delay_us = MAX_DELAY_US;
        }
    }

    axis_enable(true);
    axis_move(delta, delay_us);
    position_steps_ = target;

    if (limits_.steps_per_mm > 0.0) {
        std::printf("X = %.3f mm (paso %d)\n",
                    -static_cast<double>(position_steps_) /
                        limits_.steps_per_mm,
                    position_steps_);
    } else {
        std::printf("X = paso %d\n", position_steps_);
    }
    return true;
}

void GcodeInterpreter::report_position() const {
    if (limits_.steps_per_mm > 0.0) {
        std::printf("X = %.3f mm (paso %d, recorrido %d pasos)\n",
                    -static_cast<double>(position_steps_) /
                        limits_.steps_per_mm,
                    position_steps_, limits_.travel_steps);
    } else {
        std::printf("X = paso %d (recorrido %d pasos)\n", position_steps_,
                    limits_.travel_steps);
    }
}

bool GcodeInterpreter::execute(const char* line) {
    const std::string command = clean_line(line);
    if (command.empty()) {
        return true;
    }

    // Se separan las palabras (G28, X10.5, F300) para procesarlas.
    std::string words[8];
    int word_count = 0;
    std::string current;
    for (size_t i = 0; i <= command.size(); ++i) {
        const char c = i < command.size() ? command[i] : ' ';
        if (c == ' ' || c == '\t') {
            if (!current.empty() && word_count < 8) {
                words[word_count++] = current;
            }
            current.clear();
        } else {
            current.push_back(c);
        }
    }

    const std::string& g = words[0];
    if (g == "G28") {
        return home();
    }
    if (g == "G0" || g == "G1") {
        double x_mm = NAN;
        double feed = 0.0;
        for (int i = 1; i < word_count; ++i) {
            if (words[i][0] == 'X') {
                x_mm = std::atof(words[i].c_str() + 1);
            } else if (words[i][0] == 'F') {
                feed = std::atof(words[i].c_str() + 1);
                if (feed > 0.0) {
                    feed_mm_min_ = feed;
                }
            }
        }
        if (std::isnan(x_mm)) {
            std::printf("Error: G0/G1 sin coordenada X.\n");
            return false;
        }
        int target = 0;
        if (limits_.steps_per_mm > 0.0) {
            target = static_cast<int>(std::lround(-x_mm * limits_.steps_per_mm));
        } else {
            target = static_cast<int>(std::lround(-x_mm));
        }
        if (!absolute_) {
            target += position_steps_;
        }
        return move_to(target, feed > 0.0 ? feed : feed_mm_min_);
    }
    if (g == "G90") {
        absolute_ = true;
        std::printf("Modo absoluto.\n");
        return true;
    }
    if (g == "G91") {
        absolute_ = false;
        std::printf("Modo relativo.\n");
        return true;
    }
    if (g == "G21") {
        std::printf("Unidades en milímetros.\n");
        return true;
    }
    if (g == "M114") {
        report_position();
        return true;
    }
    if (g == "M18" || g == "M84") {
        axis_enable(false);
        std::printf("Motor desactivado.\n");
        return true;
    }

    std::printf("Error: comando no soportado '%s'.\n", command.c_str());
    return false;
}

}  // namespace cnc
