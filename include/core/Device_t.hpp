/**
 * @file Device_t.hpp
 * @brief Clase principal del dispositivo que controla el motor paso a paso TB6600
 *        y la pantalla OLED SSD1306.
 *
 * @details Define la clase Device::Device_t que encapsula el control del motor
 * paso a paso (usando bcm2835 para GPIO), la detección de límites y la pantalla
 * OLED. Permite mover el motor en ambos sentidos, detectar límites máximo/minimo
 * con búsqueda inteligente y mostrar el número de vueltas en el display. Incluye
 * búsqueda inteligente de límites con desaceleración suave y guardado de
 * configuración en JSON.
 *
 * Configuración de pines para Pick & Place 3 ejes:
 * - Beep: GPIO12
 * - Eje X: EN=GPIO17, DIR=GPIO27, PUL=GPIO22
 * - Eje Y: EN=GPIO5, DIR=GPIO6, PUL=GPIO13
 * - Eje Z: EN=GPIO19, DIR=GPIO26, PUL=GPIO21
 * - Límites X: init=GPIO4, end=GPIO18
 * - Límites Y: init=GPIO23, end=GPIO24
 * - Límites Z: init=GPIO16, end=GPIO20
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
 * @class Device_t
 * @brief Encapsula el control del motor paso a paso TB6600 y la pantalla OLED.
 *
 * @details La clase controla motores paso a paso NEMA17 mediante un driver
 * TB6600 usando la librería bcm2835 para acceso a GPIO. El motor puede moverse
 * en ambos sentidos, detectar límites máximo/minimo con búsqueda inteligente,
 * reportar el número de vueltas realizadas y guardar la configuración en archivo JSON.
 * Configuración de pines para Pick & Place 3 ejes:
 * - Beep: GPIO12
 * - Eje X: EN=GPIO17, DIR=GPIO27, PUL=GPIO22
 * - Eje Y: EN=GPIO5, DIR=GPIO6, PUL=GPIO13
 * - Eje Z: EN=GPIO19, DIR=GPIO26, PUL=GPIO21
 * - Límites X: init=GPIO4, end=GPIO18
 * - Límites Y: init=GPIO23, end=GPIO24
 * - Límites Z: init=GPIO16, end=GPIO20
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
     * @brief Estructura con la configuración de pines para un eje.
     */
    struct AxisPins {
        int en;     // Enable pin
        int dir;    // Direction pin
        int pul;    // Step pin
    };

    /**
     * @brief Estructura con la configuración de límites para un eje.
     */
    struct LimitPins {
        int init;   // Interruptor de límite inicial
        int end;    // Interruptor de límite final
    };

    /**
     * @brief Constructor de la clase.
     * @details Inicializa los pines GPIO para el control del motor y el display OLED.
     * Configura los pines para 3 ejes (X, Y, Z) y beep.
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
     * @details El método ejecuta la secuencia completa para todos los ejes:
     *   1. Inicializa el motor y el display OLED.
     *   2. Mueve cada motor en un sentido hasta encontrar el límite.
     *   3. Cuenta las vueltas realizadas.
     *   4. Si encontró límite, hace una búsqueda suave de retroceso (10 pasos
     *      con velocidad decreciente) para detenerse suavemente.
     *   5. Mueve los motores al lado opuesto.
     *   6. Guarda la configuración del motor en archivo JSON.
     *   7. Muestra el número total de vueltas y el recorrido en el display OLED.
     *   8. Mantiene los motores detenidos y la información en pantalla.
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
     * @brief Ejecuta una sola secuencia de movimiento del motor para un eje.
     * @param axis Eje: 'x', 'y', 'z'.
     * @param direction Dirección: true = un sentido, false = sentido inverso.
     * @param steps Número de pasos a mover.
     * @return Código de salida (0 = éxito, -1 = límite alcanzado).
     *
     * @details Mueve el motor un número determinado de pasos en la dirección
     * especificada, verificando los límites si es necesario.
     */
    int moveMotor(char axis, bool direction, int steps);

    /**
     * @brief Lee el estado del interruptor de límite para un eje.
     * @param axis Eje: 'x', 'y', 'z'.
     * @return true si se alcanzó el límite, false en caso contrario.
     */
    bool readLimit(char axis);

    /**
     * @brief Devuelve la versión de la aplicación compilada.
     * @return Cadena con el número de versión.
     */
    std::string version() const;

    /**
     * @brief Enciende el motor paso a paso para un eje.
     * @param axis Eje: 'x', 'y', 'z'.
     * @details Habilita el driver del motor (ENA pin activo-alto).
     */
    void enableMotor(char axis);

    /**
     * @brief Apaga el motor paso a paso para un eje.
     * @param axis Eje: 'x', 'y', 'z'.
     * @details Deshabilita el driver del motor para consumir menos energía.
     */
    void disableMotor(char axis);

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
     * @param axis Eje: 'x', 'y', 'z'.
     */
    void drawMotorInfo(int steps, bool dir, int totalSteps, char axis);

    /** @brief Instancia de la pantalla OLED (memoria gestionada automáticamente). */
    std::unique_ptr<SSD1306> oled_;

    /** @brief Indica si el display se inicializó (para apagado seguro en destructor). */
    bool hwReady_ = false;

/** @brief Indica si se mostró la presentación inicial. */
    bool presented_ = false;

/** @brief Modo continuo: cambia dirección cada 10 segundos. */
    bool continuous_ = false;

/** @brief Tipo de límite: 0=Normal Abierto (NO), 1=Normal Cerrado (NC). */
    int limit_type_;

/** @brief Delay entre pasos (velocidad): 100-2000 µs, default 500 */
    int step_delay_;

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

/** @brief Pines GPIO del eje X. */
    AxisPins axisX_pins;

/** @brief Pines GPIO del eje Y. */
    AxisPins axisY_pins;

/** @brief Pines GPIO del eje Z. */
    AxisPins axisZ_pins;

/** @brief Pines de límite para el eje X. */
    LimitPins limitX_pins;

/** @brief Pines de límite para el eje Y. */
    LimitPins limitY_pins;

/** @brief Pines de límite para el eje Z. */
    LimitPins limitZ_pins;

/** @brief Pin de beep (GPIO12). */
    int beepPin_;

/** @brief Estado del beep. */
    bool beepEnabled_ = false;
};

/** @brief Definiciones de pines por defecto para Pick & Place 3 ejes. */
#define STEP_PIN_X 22   // GPIO22 - Paso eje X
#define DIR_PIN_X 27    // GPIO27 - Dirección eje X
#define ENA_PIN_X 17    // GPIO17 - Enable eje X

#define STEP_PIN_Y 13   // GPIO13 - Paso eje Y
#define DIR_PIN_Y 6     // GPIO6 - Dirección eje Y
#define ENA_PIN_Y 5     // GPIO5 - Enable eje Y

#define STEP_PIN_Z 21   // GPIO21 - Paso eje Z
#define DIR_PIN_Z 26    // GPIO26 - Dirección eje Z
#define ENA_PIN_Z 19    // GPIO19 - Enable eje Z

#define LIMIT_X_INIT 4  // GPIO4 - Límite inicial eje X
#define LIMIT_X_END 18  // GPIO18 - Límite final eje X

#define LIMIT_Y_INIT 23 // GPIO23 - Límite inicial eje Y
#define LIMIT_Y_END 24  // GPIO24 - Límite final eje Y

#define LIMIT_Z_INIT 16 // GPIO16 - Límite inicial eje Z
#define LIMIT_Z_END 20  // GPIO20 - Límite final eje Z

#define BEEP_PIN 12     // GPIO12 - Beep

#endif // DEVICE_T_HPP