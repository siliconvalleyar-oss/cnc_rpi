/**
 * @file stepper_axis.hpp
 * @brief Control y calibración de un eje CNC con driver Pololu y dos sensores.
 *
 * @details Eje único (A4988/DRV8825) con sensor derecho en GPIO4 y final de
 * carrera izquierdo en GPIO19. La calibración busca ambos topes, aproxima cada
 * borde despacio y deja el eje en el origen (tope derecho) listo para trabajar.
 *
 * @author Proyecto CNC (Raspberry Pi)
 * @version 1.1.0
 */

#ifndef STEPPER_AXIS_HPP
#define STEPPER_AXIS_HPP

namespace cnc {

// ============================================================================
// Pines GPIO (numeración BCM)
// ============================================================================

/** @brief GPIO del pulso STEP del driver. */
static constexpr int PIN_STEP = 20;
/** @brief GPIO de dirección del driver. */
static constexpr int PIN_DIR = 21;
/** @brief GPIO de enable del driver (LOW = motor activado). */
static constexpr int PIN_EN = 26;
/** @brief GPIO del sensor derecho (IR). LOW = detectado (activo en bajo). */
static constexpr int PIN_IR = 4;
/** @brief GPIO del final de carrera izquierdo. LOW = pulsado (pull-up). */
static constexpr int PIN_LIMIT_LEFT = 19;

// ============================================================================
// Configuración
// ============================================================================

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
    /** @brief Máximo de pasos por sentido antes de dar la búsqueda por fallida.
     *  @details 60000 pasos cubren un eje de 750 mm a 80 pasos/mm. */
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

// ============================================================================
// Control del driver
// ============================================================================

/** @brief Inicializa bcm2835 y los pines del eje (driver desactivado).
 *  @return true si el hardware quedó listo. */
bool axis_init();

/** @brief Cierra bcm2835 y deja el driver desactivado. */
void axis_close();

/** @brief Activa o desactiva el driver (EN es activo bajo). */
void axis_enable(bool enabled);

/** @brief Estado del sensor derecho (GPIO4), activo en LOW. */
bool axis_sensor_right();

/** @brief Nivel crudo (sin interpretar) de GPIO4 y GPIO19. */
bool axis_raw_right();
bool axis_raw_left();

/** @brief Estado del final de carrera izquierdo (GPIO19), activo en LOW. */
bool axis_sensor_left();

/** @brief Invierte el nivel de DIR para corregir el sentido de giro. */
void axis_set_invert_direction(bool invert);

/** @brief Ajusta la polaridad del final de carrera izquierdo (GPIO19). */
void axis_set_left_active_high(bool active_high);

/** @brief Ajusta la polaridad del sensor derecho (GPIO4). */
void axis_set_right_active_high(bool active_high);

/**
 * @brief Fija el sentido de giro.
 * @param towards_right true para avanzar hacia el sensor derecho (GPIO4).
 */
void axis_set_direction(bool towards_right);

/** @brief Genera un pulso STEP y espera el resto del período. */
void axis_step(int delay_us);

/** @brief Pausa de milisegundos (no hace nada en simulación). */
void axis_delay_ms(int ms);

/**
 * @brief Barrido de entradas: reporta los flancos de todos los GPIO libres.
 * @details Configura los GPIO como entrada con pull-up (salvo STEP, DIR, EN,
 * I2C y UART) y avisa cada cambio de nivel con el tiempo y el pin. Sirve para
 * descubrir en qué GPIO está conectado cada sensor.
 * @param ms Duración del muestreo en milisegundos.
 */
void axis_scan_inputs(int ms);

/**
 * @brief Prueba eléctrica de los pines de sensores.
 * @details Lee GPIO4 y GPIO19 con pull-up y con pull-down: si el nivel sigue al
 * pull, el pin está flotando (no hay sensor conectado ahí); si queda fijo, algo
 * lo está manejando. Al terminar deja los pines como los configura axis_init().
 */
void axis_pin_test();

/** @brief Mueve un número de pasos (negativo = hacia la izquierda). */
void axis_move(int steps, int delay_us);

// ============================================================================
// Calibración
// ============================================================================

/**
 * @brief Calibra los topes derecho e izquierdo del eje.
 *
 * @details Secuencia:
 *   1. Búsqueda rápida del tope derecho (GPIO4).
 *   2. Retracción y aproximación lenta al borde derecho (referencia 0).
 *   3. Retracción y búsqueda rápida del tope izquierdo (GPIO19).
 *   4. Liberación y aproximación lenta al borde izquierdo.
 *   5. Vuelta al tope derecho: el eje queda en el origen, con ambos sensores
 *      libres.
 *
 * @param config Velocidades, retracción y tope de pasos.
 * @param status Callback opcional de avance.
 * @return Tope derecho, recorrido útil y estado final.
 */
AxisCalibration axis_calibrate(const AxisConfig& config = AxisConfig{},
                               AxisStatusCallback status = nullptr);

}  // namespace cnc

#endif  // STEPPER_AXIS_HPP
