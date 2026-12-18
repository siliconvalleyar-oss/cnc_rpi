/**
 * @file Device_t.hpp
 * @brief Clase principal del dispositivo que controla el motor paso a paso TB6600
 *        y la pantalla OLED SSD1306.
 *
 * @details Define la clase Device::Device_t que encapsula el control del motor
 * paso a paso (usando bcm2835 para GPIO), la detección de límites y la pantalla
 * OLED. Permite mover el motor en ambos sentidos, detectar límites máximo/minimo
 * y mostrar el número de vueltas en el display. Incluye búsqueda inteligente de
 * límites con desaceleración suave y guardado de configuración en JSON.
 *
 * @author Proyecto BASIC (Raspberry Pi)
 * @version 1.0.0
 */

#ifndef DEVICE_T_HPP
#define DEVICE_T_HPP

// La biblioteca OLED define una macro global "swap(a,b)" (en
// SSD1306_OLED_graphics.hpp) que interfiere con std::swap de la STL. Para
// evitarlo incluimos primero las cabeceras de la STL y, tras los includes de
// la librería OLED, anulamos dicha macro con #undef swap.
#include <memory>
#include <cstdint>
#include <string>
#include <fstream>

// Incluye la cabecera de la pantalla OLED (SSD1306), que usa la capa I2C Linux.
#include "SSD1306_OLED.hpp"

// Anula la macro swap definida por la librería OLED para no romper std::swap.
#ifdef swap
#undef swap
#endif

/**
 * @namespace Device
 * @brief Espacio de nombres que agrupa los componentes de alto nivel del dispositivo.
 */
namespace Device {

/**
 * @enum Axis
 * @brief Ejes disponibles para el control de motores paso a paso.
 */
enum Axis {
    X,
    Y,
    Z
};

/**
 * @class Device_t

/**
 * @class Device_t
 * @brief Encapsula el control del motor paso a paso TB6600 y la pantalla OLED.
 *
 * @details La clase controla un motor paso a paso NEMA17 mediante un driver
 * TB6600 usando la librería bcm2835 para acceso a GPIO. El motor puede moverse
 * en ambos sentidos, detectar límites máximo/minimo con búsqueda inteligente,
 * reportar el número de vueltas realizadas y guardar la configuración en archivo JSON.
 * Características nuevas:
 * - Si el motor da más de 40 vueltas, retorna sin necesidad de encontrar el límite.
 * - Al encontrar el límite, vuelve atrás buscando de forma suave (10 pasos con
 *   velocidad decreciente) hasta detenerse suavemente.
 * - Una vez terminado, se mueve al lado opuesto.
 * - La configuración del motor se guarda en un archivo JSON al final de la secuencia.
 */
class Device_t {
public:
    /** @brief Ancho del display en píxeles. */
    static constexpr int16_t OLED_WIDTH = 128;
    /** @brief Alto del display en píxeles. */
    static constexpr int16_t OLED_HEIGHT = 64;

    /**
     * @brief Constructor de la clase.
     * @details Inicializa los pines GPIO para el control del motor y el display OLED.
     */
    Device_t();

    /**
     * @brief Destructor de la clase.
     * @details Apaga el motor y el display, liberando todos los recursos.
     */
    ~Device_t();

    // Elimina copia y asignación para evitar dobles liberaciones del display.
    Device_t(const Device_t&) = delete;
    Device_t& operator=(const Device_t&) = delete;

    /**
     * @brief Ejecuta la lógica principal del dispositivo.
     * @param showVersion Si es true, solo muestra la versión y termina.
     * @return Código de salida (0 = éxito).
     *
     * @details El método ejecuta la secuencia completa:
     *   1. Inicializa el motor y el display OLED.
     *   2. Mueve el motor en un sentido hasta encontrar el límite (o si ya dio
     *      más de 40 vueltas, salta la búsqueda de límite).
     *   3. Cuenta las vueltas realizadas.
     *   4. Si encontró límite, hace una búsqueda suave de retroceso (10 pasos
     *      con velocidad decreciente) para detenerse suavemente.
     *   5. Mueve el motor al lado opuesto.
     *   6. Guarda la configuración del motor en archivo JSON.
     *   7. Muestra el número total de vueltas y el recorrido en el display OLED.
     *   8. Mantiene el motor detenido y la información en pantalla.
     */
    int run(bool showVersion = false);

    /**
     * @brief Enciende todos los píxeles de la pantalla (vacía en blanco).
     * @details Útil para validar visualmente que el display muestra contenido
     * (patrón inconfundible de pantalla completa). Mantiene la imagen visible
     * unos segundos antes de salir.
     * @return Código de salida (0 = éxito).
     */
    int fillWhite();

    /**
     * @brief Ejecuta una sola secuencia de movimiento del motor.
     * @param direction Dirección: true = un sentido, false = sentido inverso.
     * @param steps Número de pasos a mover.
     * @return Código de salida (0 = éxito, -1 = límite alcanzado).
     *
     * @details Mueve el motor un número determinado de pasos en la dirección
     * especificada, verificando los límites si es necesario.
     */
    int moveMotor(bool direction, int steps);

    /**
     * @brief Lee el estado del interruptor de límite mínimo.
     * @return true si se alcanzó el límite mínimo, false en caso contrario.
     */
    bool readLimitMin();

    /**
     * @brief Lee el estado del interruptor de límite máximo.
     * @return true si se alcanzó el límite máximo, false en caso contrario.
     */
    bool readLimitMax();

    /**
     * @brief Ejecuta una rotación continua back-and-forth del motor cada 3 segundos.
     * @details El motor cambia de dirección cada 3 segundos de forma indefinida.
     * Se puede detener con Ctrl+C.
     */
    void runBackAndForth();

    /**
     * @brief Devuelve la versión de la aplicación compilada.
     * @return Cadena con el número de versión.
     */
    std::string version() const;

    /**
     * @brief Enciende el motor paso a paso.
     * @details Habilita el driver del motor (ENA pin activo-alto).
     */
    void enableMotor();

    /**
     * @brief Apaga el motor paso a paso.
     * @details Deshabilita el driver del motor para consumir menos energía.
     */
    void disableMotor();

    /**
     * @brief Guarda la configuración del motor en un archivo JSON.
     * @param filename Nombre del archivo JSON donde guardar la configuración.
     * @details Guarda los parámetros del motor actual (pulsos por revolución,
     * microstepping, pins de GPIO, etc.) en formato JSON legible.
     */
    void saveConfigJson(const std::string& filename = "motor_config.json");

    /**
     * @brief Carga la configuración del motor desde un archivo JSON.
     * @param filename Nombre del archivo JSON de donde cargar la configuración.
     * @return true si la configuración se cargó correctamente, false en caso contrario.
     *
     * @details Intenta cargar los parámetros del motor desde un archivo JSON
     * previamente guardado. Si el archivo no existe o está vacío, usa valores
     * por defecto y continúa normalmente.
     */
    bool loadConfigJson(const std::string& filename = "motor_config.json");

private:
    /**
     * @brief Muestra la versión por consola.
     */
    void printVersion() const;

    /**
     * @brief Dibuja la información del motor en la pantalla OLED.
     * @param steps Steps taken.
     * @param dir Direction (true/false).
     * @param totalSteps Total steps in full round-trip.
     */
    void drawMotorInfo(int steps, bool dir, int totalSteps);

    /** @brief Instancia de la pantalla OLED (memoria gestionada automáticamente). */
    std::unique_ptr<SSD1306> oled_;

    /** @brief Indica si el display se inicializó (para apagado seguro en destructor). */
    bool hwReady_ = false;

/** @brief Indica si se mostró la presentación inicial. */
    bool presented_ = false;

/** @brief Modo continuo: cambia dirección cada 10 segundos. */
    bool continuous_ = false;

/** @brief Tipo de límite: 0=Normal Abierto (NO), 1=Normal Cerrado (NC). */
    int limit_type_ = 1;  // Default 1=NC por comportamiento observado en GPIO4

/** @brief Delay entre pasos (velocidad): 100-2000 µs, default 500 */
    public: int step_delay_;

/** @brief Obtiene el delay actual entre pasos */
    public: int getStepDelay() const { return step_delay_; }

    /** @brief Establece el delay entre pasos */
    public: void setStepDelay(int delay) { step_delay_ = delay; }

    /** @brief Obtiene la dirección actual */
    public: bool getDirection() const { return direction_; }

    /** @brief Establece la dirección */
    public: void setDirection(bool dir) { direction_ = dir; }

/** @brief Contador de pasos realizados en la secuencia actual. */
    int stepsTaken_;

    /** @brief Bandera de dirección: true = un sentido, false = inverso. */
    bool direction_;

    /** @brief Contador total de vueltas completas (ida y vuelta). */
    int totalRevolutions_;

    /** @brief Bandera si ya se encontró el límite mínimo. */
    bool foundMinLimit_;

    /** @brief Bandera si ya se encontró el límite máximo. */
    bool foundMaxLimit_;

    /** @brief Bandera si se excedieron 40 vueltas sin encontrar límite. */
    bool exceeded40Revs_;

    /** @brief Pulsos por revolución (configurable). */
    int pulsesPerRev_;

    /** @brief Microstepping configurado (1, 2, 4, 8, etc.). */
    int microsteps_;

    /** @brief Milímetros por revolución (8 para tornillo de 8mm, 40 para correa GT2 con polea de 20 dientes). */
    int mm_per_rev_;

    /** @brief Pasos por milímetro (calculado automáticamente o configurado). */
    int steps_per_mm_;

    /** @brief Pines GPIO configurados. */
    int stepPin_;
    int dirPin_;
    int enaPin_;
    int limitMinPin_;
    int limitMaxPin_;

    /** @brief Posición actual en pasos para cada eje [X, Y, Z]. */
    int position_steps_[3];  // Index: 0=X, 1=Y, 2=Z

    /** @brief Tasa de avance actual (mm/min) para movimientos G01 */
    int feed_rate_;

    /** @brief Código M activo actual (0 si ninguno) */
    int active_m_code_;

    /** @brief Modo de posición absoluto (G90) o incremental (G91) */
    bool absolute_;

    /**
     * @brief Procesa un comando G code.
     * @param command Comando G code completo (ej. "G0 X10 Y5 Z0 F500")
     * @return true si fue procesado exitosamente.
     */
    bool processGCode(const std::string& command);

    /**
     * @brief Mueve un eje específico a una posición.
     * @param axis Eje a mover (X, Y, Z)
     * @param position Posición destino en pasos
     * @param feed_rate Tasa de avance opcional (mm/min)
     * @return true si el movimiento inició exitosamente.
     */
    bool moveAxisTo(Axis axis, int position, int feed_rate);

    /**
     * @brief Mueve todos los ejes a home (G28).
     * @param feed_rate Tasa de avance para el retorno a home
     * @return true si el movimiento a home inició exitosamente.
     */
    bool goHome(int feed_rate);

    /**
     * @brief Maneja comandos M code.
     * @param code Número M code (M00, M03, M04, M05, M08, M09, etc.)
     * @return true si fue procesado exitosamente.
     */
    bool handleMCode(int code);
};

} // namespace Device

#endif // DEVICE_T_HPP
