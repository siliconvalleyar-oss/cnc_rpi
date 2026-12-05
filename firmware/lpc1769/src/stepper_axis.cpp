/**
 * @file stepper_axis.cpp
 * @brief Control y calibración de un eje CNC en el LPC1769.
 *
 * @details Sensor derecho en P0.7 (IR, activo en LOW) y final de carrera
 * izquierdo en P0.8 (conmutador a GND con pull-up, activo en LOW). El pulso
 * STEP es corto y fijo (2 us) y el resto del período queda en bajo, igual que
 * el demo de referencia de la Pololu, para que cada paso ocupe exactamente el
 * retardo pedido.
 */

#include "stepper_axis.hpp"

#include <cstdio>
#include <cstdlib>

#include "board.hpp"

namespace cnc {

namespace {

/** @brief Ancho del pulso STEP (el A4988 pide >= 1 us). */
constexpr int STEP_PULSE_US = 2;
/** @brief Margen entre DIR y el pulso STEP que exige el driver. */
constexpr int DIR_SETUP_US = 10;
/** @brief Cada cuántos pasos se avisa del progreso de una fase larga. */
constexpr int STATUS_EVERY_STEPS = 1024;
/** @brief Muestras que deben coincidir para dar un nivel por firme. */
constexpr int DEBOUNCE_SAMPLES = 5;
/** @brief DIR en bajo acerca el eje al sensor derecho en este montaje. */
constexpr bool DIR_RIGHT_LEVEL_HIGH = false;

bool g_enabled = false;
bool g_left_active_high = false;
bool g_right_active_high = false;
bool g_invert_dir = false;

/**
 * @brief Antirrebote por mayoría de las últimas muestras.
 * @details El sensor IR entrega flancos falsos de un solo muestreo por ruido
 * en el cable; con 5 lecturas seguidas (una por paso) un pulso aislado no
 * cambia el estado que ve la calibración.
 */
class Debouncer {
public:
    bool update(bool level) {
        if (count_ < DEBOUNCE_SAMPLES) {
            buffer_[count_] = level;
            ++count_;
            samples_ += level ? 1 : 0;
            return samples_ * 2 > count_;
        }
        samples_ += level ? 1 : 0;
        samples_ -= buffer_[next_] ? 1 : 0;
        buffer_[next_] = level;
        next_ = (next_ + 1) % DEBOUNCE_SAMPLES;
        return samples_ * 2 > DEBOUNCE_SAMPLES;
    }

private:
    bool buffer_[DEBOUNCE_SAMPLES] = {false, false, false, false, false};
    int next_ = 0;
    int count_ = 0;
    int samples_ = 0;
};

Debouncer g_right_filter;
Debouncer g_left_filter;

}  // namespace

bool axis_init() {
    board::write(board::PIN_EN, true);   // desactivado (EN activo en bajo)
    board::write(board::PIN_STEP, false);
    board::write(board::PIN_DIR, false);
    g_enabled = false;
    std::printf("[lpc1769] Eje inicializado - STEP=P0.4 DIR=P0.5 EN=P0.6 "
                "IR=P0.7 LIMIT=P0.8\n");
    return true;
}

void axis_close() {
    axis_enable(false);
}

void axis_enable(bool enabled) {
    board::write(board::PIN_EN, !enabled);
    g_enabled = enabled;
}

bool axis_raw_right() {
    return board::read(board::PIN_SENSOR_RIGHT);
}

bool axis_raw_left() {
    return board::read(board::PIN_SENSOR_LEFT);
}

bool axis_sensor_right() {
    const bool level = g_right_filter.update(axis_raw_right());
    return level == g_right_active_high;
}

bool axis_sensor_left() {
    const bool level = g_left_filter.update(axis_raw_left());
    return level == g_left_active_high;
}

void axis_set_right_active_high(bool active_high) {
    g_right_active_high = active_high;
    std::printf("[lpc1769] Sensor derecho: activo %s\n",
                active_high ? "HIGH" : "LOW");
}

void axis_set_left_active_high(bool active_high) {
    g_left_active_high = active_high;
    std::printf("[lpc1769] Sensor izquierdo: activo %s\n",
                active_high ? "HIGH" : "LOW");
}

void axis_set_invert_direction(bool invert) {
    g_invert_dir = invert;
    std::printf("[lpc1769] Sentido de giro %s\n",
                invert ? "invertido (DIR al revés)" : "normal");
}

void axis_set_direction(bool towards_right) {
    const bool right = towards_right != g_invert_dir;
    const bool level_high = (right == DIR_RIGHT_LEVEL_HIGH);
    board::write(board::PIN_DIR, level_high);
    board::delay_us(DIR_SETUP_US);
}

void axis_step(int delay_us) {
    board::write(board::PIN_STEP, true);
    board::delay_us(STEP_PULSE_US);
    board::write(board::PIN_STEP, false);
    if (delay_us > STEP_PULSE_US) {
        board::delay_us(static_cast<uint32_t>(delay_us - STEP_PULSE_US));
    }
}

void axis_move(int steps, int delay_us) {
    if (steps == 0) {
        return;
    }
    axis_set_direction(steps > 0);
    for (int i = 0; i < std::abs(steps); ++i) {
        axis_step(delay_us);
    }
}

void axis_delay_ms(int ms) {
    if (ms > 0) {
        board::delay_ms(static_cast<uint32_t>(ms));
    }
}

namespace {

/**
 * @brief Avanza en un sentido hasta que el sensor se active.
 * @return true si el sensor se activó dentro del tope de pasos.
 */
bool advance_until(bool towards_right, bool (*sensor)(), int delay_us,
                   int max_steps, int* steps_out, const char* phase,
                   AxisStatusCallback status) {
    axis_set_direction(towards_right);
    int steps = 0;
    while (steps < max_steps) {
        axis_step(delay_us);
        ++steps;
        if (sensor()) {
            if (steps_out) {
                *steps_out = steps;
            }
            return true;
        }
        if (status && (steps % STATUS_EVERY_STEPS) == 0) {
            status(phase, steps);
        }
    }
    if (steps_out) {
        *steps_out = steps;
    }
    return false;
}

/**
 * @brief Retrocede hasta que el sensor quede libre.
 * @return true si el sensor quedó libre dentro del tope de pasos.
 */
bool release_sensor(bool towards_right, bool (*sensor)(), int delay_us,
                    int max_steps, int* steps_out) {
    axis_set_direction(towards_right);
    int steps = 0;
    while (steps < max_steps && sensor()) {
        axis_step(delay_us);
        ++steps;
    }
    if (steps_out) {
        *steps_out = steps;
    }
    return !sensor();
}

}  // namespace

AxisCalibration axis_calibrate(const AxisConfig& config,
                               AxisStatusCallback status) {
    AxisCalibration result;

    const int max_steps = config.max_steps > 0 ? config.max_steps : 25000;
    const int release_steps = config.release_steps > 0 ? config.release_steps : 40;
    const int max_release_steps = release_steps * 20;

    axis_set_invert_direction(config.invert_dir);
    axis_set_left_active_high(config.left_active_high);
    axis_set_right_active_high(config.right_active_high);

    std::printf("=== Calibración del eje ===\n");
    std::printf("Sensores: derecho P0.7 (activo %s), izquierdo P0.8 "
                "(activo %s)\n",
                config.right_active_high ? "HIGH" : "LOW",
                config.left_active_high ? "HIGH" : "LOW");

    if (!g_enabled) {
        axis_enable(true);
    }

    int steps = 0;
    int position = 0;

    std::printf("[1/7] Buscando el tope derecho (rápido)...\n");
    if (!advance_until(true, axis_sensor_right, config.fast_delay_us, max_steps,
                       &result.right_steps, "Derecho rápido", status)) {
        std::printf("Error: el tope derecho no se activó en %d pasos.\n",
                    max_steps);
        return result;
    }
    std::printf("      Tope derecho a %d pasos del arranque.\n",
                result.right_steps);

    std::printf("[2/7] Aproximando el borde derecho (lento)...\n");
    if (!release_sensor(false, axis_sensor_right, config.fast_delay_us,
                        max_release_steps, &steps)) {
        std::printf("Error: el sensor derecho no se libera; revisar el sensor.\n");
        return result;
    }
    if (!advance_until(true, axis_sensor_right, config.slow_delay_us, max_steps,
                       &steps, "Derecho lento", status)) {
        std::printf("Error: no se volvió a encontrar el tope derecho.\n");
        return result;
    }
    std::printf("      Límite derecho encontrado en el paso 0 (referencia).\n");

    std::printf("[3/7] Liberando el sensor derecho...\n");
    if (!release_sensor(false, axis_sensor_right, config.slow_delay_us,
                        max_release_steps, &steps)) {
        std::printf("Error: el sensor derecho no se libera; revisar el sensor.\n");
        return result;
    }
    position -= steps;

    std::printf("[4/7] Buscando el tope izquierdo (rápido)...\n");
    if (!advance_until(false, axis_sensor_left, config.fast_delay_us, max_steps,
                       &steps, "Izquierdo rápido", status)) {
        std::printf("Error: el tope izquierdo no se activó en %d pasos.\n",
                    max_steps);
        return result;
    }
    position -= steps;
    std::printf("      Límite izquierdo encontrado en el paso %d.\n", position);

    std::printf("[5/7] Aproximando el borde izquierdo (lento)...\n");
    if (!release_sensor(true, axis_sensor_left, config.slow_delay_us,
                        max_release_steps, &steps)) {
        std::printf("Error: el final de carrera izquierdo no se libera.\n");
        return result;
    }
    position += steps;
    if (!advance_until(false, axis_sensor_left, config.slow_delay_us, max_steps,
                       &steps, "Izquierdo lento", status)) {
        std::printf("Error: no se volvió a encontrar el tope izquierdo.\n");
        return result;
    }
    position -= steps;
    result.travel_steps = -position;
    std::printf("      Límite izquierdo confirmado en el paso %d.\n", position);

    std::printf("[6/7] Volviendo al origen (tope derecho)...\n");
    if (!advance_until(true, axis_sensor_right, config.fast_delay_us, max_steps,
                       &steps, "Home", status)) {
        std::printf("Error: no se pudo volver al tope derecho.\n");
        return result;
    }
    position += steps;

    std::printf("[7/7] Dejando el eje en el origen...\n");
    if (!release_sensor(false, axis_sensor_right, config.slow_delay_us,
                        max_release_steps, &steps)) {
        std::printf("Error: el sensor derecho no se libera al final.\n");
        return result;
    }
    position -= steps;

    axis_move(-release_steps, config.slow_delay_us);
    position -= release_steps;

    result.origin_steps = position;
    result.ok = true;

    std::printf("=== Calibración completada ===\n");
    std::printf("Tope derecho (P0.7): paso 0\n");
    std::printf("Tope izquierdo (P0.8): paso %d\n", -result.travel_steps);
    std::printf("Recorrido entre topes: %d pasos.\n", result.travel_steps);
    std::printf("Búsqueda: tope derecho a %d pasos del arranque.\n",
                result.right_steps);
    if (config.steps_per_mm > 0.0) {
        const double travel_mm = result.travel_steps / config.steps_per_mm;
        std::printf("Recorrido útil: %d pasos (%.2f mm a %.2f pasos/mm).\n",
                    result.travel_steps, travel_mm, config.steps_per_mm);
    } else {
        std::printf("Recorrido útil: %d pasos.\n", result.travel_steps);
    }
    const int origin_offset = -position;
    std::printf("Origen: el eje queda %d %s a la izquierda del tope derecho, "
                "con los dos sensores libres.\n",
                origin_offset, origin_offset == 1 ? "paso" : "pasos");
    return result;
}

}  // namespace cnc
