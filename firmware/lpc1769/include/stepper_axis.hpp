/**
 * @file stepper_axis.hpp
 * @brief Control y calibración de un eje CNC en el LPC1769.
 *
 * @details Eje único (A4988/DRV8825) con sensor derecho en P0.7 y final de
 * carrera izquierdo en P0.8. La calibración busca ambos topes, aproxima cada
 * borde despacio y deja el eje en el origen (tope derecho) listo para trabajar.
 */

#ifndef STEPPER_AXIS_HPP
#define STEPPER_AXIS_HPP

namespace cnc {

/**
 * @brief Parámetros de la calibración del eje.
 */
struct AxisConfig {
    /** @brief Retardo entre pasos en la búsqueda rápida, en microsegundos. */
    int fast_delay_us = 400;
    /** @brief Retardo entre pasos en la aproximación fina, en microsegundos. */
    int slow_delay_us = 1500;
    /** @brief Retracción para liberar un sensor, en pasos. */
    int release_steps = 40;
    /** @brief Máximo de pasos por sentido antes de dar la búsqueda por fallida. */
    int max_steps = 60000;
    /** @brief Pasos por milímetro del eje; 0 = no informar medidas en mm. */
    double steps_per_mm = 0.0;
    /** @brief Invierte el nivel de DIR si el eje gira al revés. */
    bool invert_dir = false;
    /** @brief true si el final de carrera izquierdo entrega HIGH al pulsarse. */
    bool left_active_high = false;
    /** @brief true si el sensor derecho entrega HIGH al detectar; por defecto
     *  false (el módulo IR tipo FC-51 entrega LOW al detectar). */
    bool right_active_high = false;
};

/**
 * @brief Notificación del avance de la calibración.
 * @param phase Nombre de la fase en curso ("Derecho rápido", "Home", ...).
 * @param steps Pasos dados en la fase actual.
 */
using AxisStatusCallback = void (*)(const char* phase, int steps);

/**
 * @brief Resultado de la calibración del eje.
 */
struct AxisCalibration {
    /** @brief Pasos desde el arranque hasta el tope derecho. */
    int right_steps = 0;
    /** @brief Recorrido útil entre el tope derecho y el izquierdo, en pasos. */
    int travel_steps = 0;
    /** @brief Posición final del eje respecto del tope derecho (negativa). */
    int origin_steps = 0;
    /** @brief true si se encontraron ambos topes y el eje quedó en el origen. */
    bool ok = false;
};

/** @brief Inicializa los pines del eje (driver desactivado).
 *  @return true si el hardware quedó listo. */
bool axis_init();

/** @brief Deja el driver desactivado. */
void axis_close();

/** @brief Activa o desactiva el driver (EN es activo bajo). */
void axis_enable(bool enabled);

/** @brief Estado del sensor derecho (P0.7), activo en LOW. */
bool axis_sensor_right();

/** @brief Nivel crudo (sin interpretar) de P0.7 y P0.8. */
bool axis_raw_right();
bool axis_raw_left();

/** @brief Estado del final de carrera izquierdo (P0.8), activo en LOW. */
bool axis_sensor_left();

/** @brief Invierte el nivel de DIR para corregir el sentido de giro. */
void axis_set_invert_direction(bool invert);

/** @brief Ajusta la polaridad del final de carrera izquierdo (P0.8). */
void axis_set_left_active_high(bool active_high);

/** @brief Ajusta la polaridad del sensor derecho (P0.7). */
void axis_set_right_active_high(bool active_high);

/**
 * @brief Fija el sentido de giro.
 * @param towards_right true para avanzar hacia el sensor derecho (P0.7).
 */
void axis_set_direction(bool towards_right);

/** @brief Genera un pulso STEP y espera el resto del período. */
void axis_step(int delay_us);

/** @brief Pausa de milisegundos. */
void axis_delay_ms(int ms);

/** @brief Mueve un número de pasos (negativo = hacia la izquierda). */
void axis_move(int steps, int delay_us);

/**
 * @brief Calibra los topes derecho e izquierdo del eje.
 *
 * @details Secuencia:
 *   1. Búsqueda rápida del tope derecho (P0.7).
 *   2. Retracción y aproximación lenta al borde derecho (referencia 0).
 *   3. Retracción y búsqueda rápida del tope izquierdo (P0.8).
 *   4. Liberación y aproximación lenta al borde izquierdo.
 *   5. Vuelta al tope derecho: el eje queda en el origen.
 *
 * @param config Velocidades, retracción y tope de pasos.
 * @param status Callback opcional de avance.
 * @return Tope derecho, recorrido útil y estado final.
 */
AxisCalibration axis_calibrate(const AxisConfig& config = AxisConfig{},
                               AxisStatusCallback status = nullptr);

}  // namespace cnc

#endif  // STEPPER_AXIS_HPP
