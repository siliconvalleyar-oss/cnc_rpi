/**
 * @file gcode_interpreter.cpp
 * @brief G28, G0/G1 con límites suaves y M114 sobre el eje calibrado.
 *
 * @details El eje se mueve en pasos; X en milímetros se convierte con
 * steps_per_mm. Si no hay steps_per_mm configurado, X se interpreta en pasos y
 * el avance se hace con fast_delay_us. Se usan buffers fijos para no depender
 * de std::string en el firmware.
 */

#include "gcode_interpreter.hpp"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace cnc {

namespace {

/** @brief Rango de retardo por paso que se admite al convertir el avance F. */
constexpr int MIN_DELAY_US = 200;
constexpr int MAX_DELAY_US = 20000;
/** @brief Palabras que se procesan por línea. */
constexpr int MAX_TOKENS = 8;

/** @brief Pasa a mayúsculas la línea y descarta comentarios. */
void clean_line(const char* line, char* out, std::size_t size) {
    bool in_paren = false;
    std::size_t n = 0;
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
        if (!in_paren && n + 1 < size) {
            out[n++] = static_cast<char>(
                std::toupper(static_cast<unsigned char>(*p)));
        }
    }
    out[n] = '\0';
}

/** @brief Separa la línea en palabras, escribiendo '\0' en los separadores. */
int tokenize(char* text, char* tokens[], int max_tokens) {
    int count = 0;
    char* p = text;
    while (*p) {
        while (*p == ' ' || *p == '\t') {
            ++p;
        }
        if (!*p) {
            break;
        }
        if (count < max_tokens) {
            tokens[count++] = p;
        }
        while (*p && *p != ' ' && *p != '\t') {
            ++p;
        }
        if (*p) {
            *p++ = '\0';
        }
    }
    return count;
}

/** @brief Redondea al entero más cercano sin depender de libm. */
int round_to_int(double value) {
    return static_cast<int>(value >= 0.0 ? value + 0.5 : value - 0.5);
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
    char cleaned[128];
    clean_line(line, cleaned, sizeof(cleaned));
    if (cleaned[0] == '\0') {
        return true;
    }

    char* words[MAX_TOKENS] = {nullptr};
    const int word_count = tokenize(cleaned, words, MAX_TOKENS);
    if (word_count == 0) {
        return true;
    }

    const char* g = words[0];
    if (std::strcmp(g, "G28") == 0) {
        return home();
    }
    if (std::strcmp(g, "G0") == 0 || std::strcmp(g, "G1") == 0) {
        double x_mm = 0.0;
        bool has_x = false;
        double feed = 0.0;
        for (int i = 1; i < word_count; ++i) {
            if (words[i][0] == 'X') {
                x_mm = std::atof(words[i] + 1);
                has_x = true;
            } else if (words[i][0] == 'F') {
                feed = std::atof(words[i] + 1);
                if (feed > 0.0) {
                    feed_mm_min_ = feed;
                }
            }
        }
        if (!has_x) {
            std::printf("Error: G0/G1 sin coordenada X.\n");
            return false;
        }
        int target = 0;
        if (limits_.steps_per_mm > 0.0) {
            target = round_to_int(-x_mm * limits_.steps_per_mm);
        } else {
            target = round_to_int(-x_mm);
        }
        if (!absolute_) {
            target += position_steps_;
        }
        return move_to(target, feed > 0.0 ? feed : feed_mm_min_);
    }
    if (std::strcmp(g, "G90") == 0) {
        absolute_ = true;
        std::printf("Modo absoluto.\n");
        return true;
    }
    if (std::strcmp(g, "G91") == 0) {
        absolute_ = false;
        std::printf("Modo relativo.\n");
        return true;
    }
    if (std::strcmp(g, "G21") == 0) {
        std::printf("Unidades en milímetros.\n");
        return true;
    }
    if (std::strcmp(g, "M114") == 0) {
        report_position();
        return true;
    }
    if (std::strcmp(g, "M18") == 0 || std::strcmp(g, "M84") == 0) {
        axis_enable(false);
        std::printf("Motor desactivado.\n");
        return true;
    }

    std::printf("Error: comando no soportado '%s'.\n", cleaned);
    return false;
}

}  // namespace cnc
