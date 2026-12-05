/**
 * @file StepperAxis.cpp
 * @brief Control y calibración de un eje CNC (bcm2835) con dos sensores.
 *
 * @details Sensor derecho en GPIO4 (IR, activo en LOW) y final de carrera
 * izquierdo en GPIO19 (conmutador a GND con pull-up, activo en LOW). El pulso
 * STEP es corto y fijo (2 us) y el resto del período queda en bajo, igual que
 * el demo de referencia de la Pololu, para que cada paso ocupe exactamente el
 * retardo pedido.
 *
 * Compilado con -DBCM2835_SIMULATION no toca el hardware y simula un eje de
 * 600 pasos de recorrido, útil para probar la lógica en x86.
 */

#include "stepper_axis.hpp"

#include <cstdio>
#include <cstdlib>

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

bool g_enabled = false;

}  // namespace

// ============================================================================
// Modo simulación (x86, sin GPIO)
// ============================================================================
#ifdef BCM2835_SIMULATION

namespace {

/** @brief Recorrido simulado: tope derecho a +SIM_RIGHT_AT. */
constexpr int SIM_RIGHT_AT = 300;
/** @brief Recorrido simulado: tope izquierdo a SIM_LEFT_AT. */
constexpr int SIM_LEFT_AT = -300;

int g_position = 0;         ///< Posición simulada en pasos.
int g_direction = 1;        ///< +1 hacia la derecha, -1 hacia la izquierda.
bool g_invert_dir = false;  ///< Inversión del sentido de giro pedida por CLI.
bool g_left_active_high = false;  ///< Polaridad del sensor izquierdo.
bool g_right_active_high = true;  ///< Polaridad del sensor derecho.

}  // namespace

bool axis_init() {
    g_position = 0;
    g_direction = 1;
    g_enabled = false;
    std::printf("[sim] Eje inicializado - STEP=%d DIR=%d EN=%d IR=%d LIMIT=%d\n",
                PIN_STEP, PIN_DIR, PIN_EN, PIN_IR, PIN_LIMIT_LEFT);
    std::printf("[sim] Recorrido simulado: %d pasos\n",
                SIM_RIGHT_AT - SIM_LEFT_AT);
    return true;
}

void axis_close() {
    std::printf("[sim] bcm2835_close simulado\n");
}

void axis_enable(bool enabled) {
    g_enabled = enabled;
    std::printf("[sim] Driver %s\n", enabled ? "activado" : "desactivado");
}

bool axis_sensor_right() {
    return g_position >= SIM_RIGHT_AT;
}

bool axis_sensor_left() {
    return g_position <= SIM_LEFT_AT;
}

bool axis_raw_right() {
    return axis_sensor_right() == g_right_active_high;
}

bool axis_raw_left() {
    return axis_sensor_left() == g_left_active_high;
}

void axis_set_right_active_high(bool active_high) {
    g_right_active_high = active_high;
    std::printf("[sim] Sensor derecho: activo %s\n",
                active_high ? "HIGH" : "LOW");
}

void axis_set_direction(bool towards_right) {
    const bool dir = towards_right != g_invert_dir;
    g_direction = dir ? 1 : -1;
}

void axis_set_invert_direction(bool invert) {
    g_invert_dir = invert;
    std::printf("[sim] Sentido de giro %s\n",
                invert ? "invertido (DIR al revés)" : "normal");
}

void axis_set_left_active_high(bool active_high) {
    g_left_active_high = active_high;
    std::printf("[sim] Sensor izquierdo: activo %s\n",
                active_high ? "HIGH" : "LOW");
}

void axis_step(int delay_us) {
    // En simulación el retardo no se espera: solo se mueve la posición.
    (void)delay_us;
    g_position += g_direction;
}

void axis_delay_ms(int ms) {
    (void)ms;
}

void axis_scan_inputs(int ms) {
    (void)ms;
    std::printf("[sim] Barrido de entradas no disponible en simulación\n");
}

void axis_pin_test() {
    std::printf("[pins] Prueba no disponible en simulación\n");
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

// ============================================================================
// Modo real (Raspberry Pi, bcm2835)
// ============================================================================
#else

#include <bcm2835.h>

namespace {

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
            return samples_ * 2 > count_;   // mayoría de lo leído hasta ahora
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

/** @brief GPIO4 (IR): el módulo entrega LOW cuando detecta el tope derecho. */
constexpr bool RIGHT_ACTIVE_HIGH = false;
/**
 * @brief Nivel de DIR que acerca el eje al sensor derecho en este banco.
 * @details El cableado de la bobina deja DIR en alto girando hacia la
 * izquierda, así que para ir hacia GPIO4 hay que ponerlo en bajo.
 */
constexpr bool DIR_RIGHT_LEVEL_HIGH = false;

/** @brief GPIO19: conmutador a GND con pull-up, LOW cuando está pulsado. */
constexpr bool LEFT_ACTIVE_HIGH = false;

/** @brief Polaridad efectiva del izquierdo; se puede cambiar desde el CLI. */
bool g_left_active_high = LEFT_ACTIVE_HIGH;
/** @brief true para invertir el nivel de DIR (eje que gira al revés). */
bool g_invert_dir = false;
/** @brief Polaridad efectiva del derecho; se puede cambiar desde el CLI. */
bool g_right_active_high = RIGHT_ACTIVE_HIGH;

}  // namespace

bool axis_init() {
    if (!bcm2835_init()) {
        std::printf("Error: no se pudo inicializar bcm2835 (¿falta sudo?)\n");
        return false;
    }

    // Driver desactivado mientras se configuran los pines.
    bcm2835_gpio_fsel(PIN_EN, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_write(PIN_EN, HIGH);

    bcm2835_gpio_fsel(PIN_STEP, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_write(PIN_STEP, LOW);

    bcm2835_gpio_fsel(PIN_DIR, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_write(PIN_DIR, LOW);

    // GPIO4 lo maneja el módulo IR; con pull-down el pin no queda flotando si
    // el sensor está desconectado o su salida es de colector abierto.
    bcm2835_gpio_fsel(PIN_IR, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_set_pud(PIN_IR, BCM2835_GPIO_PUD_DOWN);

    // GPIO19: conmutador a GND, se necesita pull-up.
    bcm2835_gpio_fsel(PIN_LIMIT_LEFT, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_set_pud(PIN_LIMIT_LEFT, BCM2835_GPIO_PUD_UP);

    g_enabled = false;
    std::printf("[bcm2835] Eje inicializado - STEP=%d DIR=%d EN=%d IR=%d LIMIT=%d\n",
                PIN_STEP, PIN_DIR, PIN_EN, PIN_IR, PIN_LIMIT_LEFT);
    return true;
}

void axis_close() {
    axis_enable(false);
    bcm2835_close();
}

void axis_enable(bool enabled) {
    bcm2835_gpio_write(PIN_EN, enabled ? LOW : HIGH);
    g_enabled = enabled;
}

bool axis_sensor_right() {
    const bool level = g_right_filter.update(axis_raw_right());
    return level == g_right_active_high;
}

bool axis_raw_right() {
    return bcm2835_gpio_lev(PIN_IR) == HIGH;
}

bool axis_raw_left() {
    return bcm2835_gpio_lev(PIN_LIMIT_LEFT) == HIGH;
}

void axis_set_right_active_high(bool active_high) {
    g_right_active_high = active_high;
    std::printf("[bcm2835] Sensor derecho: activo %s\n",
                active_high ? "HIGH" : "LOW");
}

bool axis_sensor_left() {
    const bool level = g_left_filter.update(axis_raw_left());
    return level == g_left_active_high;
}

void axis_set_direction(bool towards_right) {
    // El nivel real de DIR se invierte si el eje gira al revés.
    const bool right = towards_right != g_invert_dir;
    const bool level_high = (right == DIR_RIGHT_LEVEL_HIGH);
    bcm2835_gpio_write(PIN_DIR, level_high ? HIGH : LOW);
    delayMicroseconds(DIR_SETUP_US);
}

void axis_set_invert_direction(bool invert) {
    g_invert_dir = invert;
    std::printf("[bcm2835] Sentido de giro %s\n",
                invert ? "invertido (DIR al revés)" : "normal");
}

void axis_set_left_active_high(bool active_high) {
    g_left_active_high = active_high;
    std::printf("[bcm2835] Sensor izquierdo: activo %s\n",
                active_high ? "HIGH" : "LOW");
}

void axis_step(int delay_us) {
    bcm2835_gpio_write(PIN_STEP, HIGH);
    delayMicroseconds(STEP_PULSE_US);
    bcm2835_gpio_write(PIN_STEP, LOW);
    if (delay_us > STEP_PULSE_US) {
        delayMicroseconds(delay_us - STEP_PULSE_US);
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
    bcm2835_delay(ms);
}

void axis_pin_test() {
    const int pins[2] = {PIN_IR, PIN_LIMIT_LEFT};
    for (int i = 0; i < 2; ++i) {
        const int pin = pins[i];
        bcm2835_gpio_fsel(pin, BCM2835_GPIO_FSEL_INPT);
        bcm2835_gpio_set_pud(pin, BCM2835_GPIO_PUD_UP);
        bcm2835_delay(2);
        const bool up = bcm2835_gpio_lev(pin) == HIGH;
        bcm2835_gpio_set_pud(pin, BCM2835_GPIO_PUD_DOWN);
        bcm2835_delay(2);
        const bool down = bcm2835_gpio_lev(pin) == HIGH;
        std::printf("[pins] GPIO%-2d pull-up=%s pull-down=%s -> %s\n", pin,
                    up ? "HIGH" : "LOW", down ? "HIGH" : "LOW",
                    (up && !down) ? "flotando (sin sensor)"
                                  : "manejado externo");
    }
    // Se restauran las configuraciones de axis_init().
    bcm2835_gpio_set_pud(PIN_IR, BCM2835_GPIO_PUD_DOWN);
    bcm2835_gpio_set_pud(PIN_LIMIT_LEFT, BCM2835_GPIO_PUD_UP);
}

void axis_scan_inputs(int ms) {
    // Pines que no se tocan: STEP/DIR/EN (salidas del driver) y el I2C de la
    // OLED. El resto (incluidos 14/15) se leen como entrada.
    auto skipped = [](int pin) {
        return pin == PIN_STEP || pin == PIN_DIR || pin == PIN_EN ||
               pin == 2 || pin == 3;
    };

    bool prev[28] = {};
    for (int pin = 0; pin <= 27; ++pin) {
        if (skipped(pin)) {
            continue;
        }
        bcm2835_gpio_fsel(pin, BCM2835_GPIO_FSEL_INPT);
        bcm2835_gpio_set_pud(pin, BCM2835_GPIO_PUD_UP);
        prev[pin] = bcm2835_gpio_lev(pin) == HIGH;
    }

    std::printf("[scan] pines en LOW con pull-up:");
    for (int pin = 0; pin <= 27; ++pin) {
        if (!skipped(pin) && !prev[pin]) {
            std::printf(" %d", pin);
        }
    }
    std::printf("\n");
    std::printf("[scan] %d ms con pull-up; mueve cada sensor para ver su pin\n",
                ms);
    for (int t = 0; t < ms; ++t) {
        bcm2835_delay(1);
        for (int pin = 0; pin <= 27; ++pin) {
            if (skipped(pin)) {
                continue;
            }
            const bool level = bcm2835_gpio_lev(pin) == HIGH;
            if (level != prev[pin]) {
                std::printf("[scan] %6d ms  GPIO%-2d -> %s\n", t, pin,
                            level ? "HIGH" : "LOW");
                std::fflush(stdout);
                prev[pin] = level;
            }
        }
    }
    std::printf("[scan] fin\n");
}

#endif  // BCM2835_SIMULATION

// ============================================================================
// Calibración
// ============================================================================

namespace {

/**
 * @brief Avanza en un sentido hasta que el sensor se active.
 * @param towards_right Sentido del avance.
 * @param sensor Función que lee el sensor del tope buscado.
 * @param delay_us Retardo entre pasos.
 * @param max_steps Tope de pasos (para no forzar el eje si no hay sensor).
 * @param[out] steps_out Pasos dados hasta la activación.
 * @param phase Nombre de la fase, para el aviso de progreso.
 * @param status Callback opcional de avance.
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
    // Si un sensor no se libera en 20 retracciones, hay un problema real
    // (sensor pegado, cable, eje trabado): se corta la calibración.
    const int max_release_steps = release_steps * 20;

    axis_set_invert_direction(config.invert_dir);
    axis_set_left_active_high(config.left_active_high);
    axis_set_right_active_high(config.right_active_high);

    std::printf("=== Calibración del eje ===\n");
    std::printf("Sensores: derecho GPIO%d (activo %s), izquierdo GPIO%d "
                "(activo %s)\n",
                PIN_IR, config.right_active_high ? "HIGH" : "LOW",
                PIN_LIMIT_LEFT, config.left_active_high ? "HIGH" : "LOW");

    if (!g_enabled) {
        axis_enable(true);
    }

    int steps = 0;
    // Posición relativa al borde derecho calibrado (negativa hacia la
    // izquierda). Permite calcular el recorrido exacto entre los dos bordes.
    int position = 0;

    // 1. Búsqueda rápida del tope derecho.
    std::printf("[1/7] Buscando el tope derecho (rápido)...\n");
    if (!advance_until(true, axis_sensor_right, config.fast_delay_us, max_steps,
                       &result.right_steps, "Derecho rápido", status)) {
        std::printf("Error: el tope derecho no se activó en %d pasos.\n",
                    max_steps);
        return result;
    }
    std::printf("      Tope derecho a %d pasos del arranque.\n",
                result.right_steps);

    // 2. Retracción y aproximación lenta al borde derecho (referencia 0).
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

    // 3. Se sale del tope derecho para poder viajar al extremo opuesto.
    std::printf("[3/7] Liberando el sensor derecho...\n");
    if (!release_sensor(false, axis_sensor_right, config.slow_delay_us,
                        max_release_steps, &steps)) {
        std::printf("Error: el sensor derecho no se libera; revisar el sensor.\n");
        return result;
    }
    position -= steps;

    // 4. Búsqueda rápida del tope izquierdo.
    std::printf("[4/7] Buscando el tope izquierdo (rápido)...\n");
    if (!advance_until(false, axis_sensor_left, config.fast_delay_us, max_steps,
                       &steps, "Izquierdo rápido", status)) {
        std::printf("Error: el tope izquierdo no se activó en %d pasos.\n",
                    max_steps);
        return result;
    }
    position -= steps;
    std::printf("      Límite izquierdo encontrado en el paso %d.\n", position);

    // 5. Retracción y aproximación lenta al borde izquierdo.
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

    // 6. Vuelta al origen derecho.
    std::printf("[6/7] Volviendo al origen (tope derecho)...\n");
    if (!advance_until(true, axis_sensor_right, config.fast_delay_us, max_steps,
                       &steps, "Home", status)) {
        std::printf("Error: no se pudo volver al tope derecho.\n");
        return result;
    }
    position += steps;

    // 7. Retracción final: el eje queda en el origen con los sensores libres.
    std::printf("[7/7] Dejando el eje en el origen...\n");
    if (!release_sensor(false, axis_sensor_right, config.slow_delay_us,
                        max_release_steps, &steps)) {
        std::printf("Error: el sensor derecho no se libera al final.\n");
        return result;
    }
    position -= steps;

    // Margen extra para que el eje no quede apoyado en el sensor: así el
    // origen es repetible y el siguiente homing encuentra el tope desde lejos.
    axis_move(-release_steps, config.slow_delay_us);
    position -= release_steps;

    result.origin_steps = position;
    result.ok = true;

    std::printf("=== Calibración completada ===\n");
    std::printf("Tope derecho (GPIO%d): paso 0\n", PIN_IR);
    std::printf("Tope izquierdo (GPIO%d): paso %d\n", PIN_LIMIT_LEFT,
                -result.travel_steps);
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
