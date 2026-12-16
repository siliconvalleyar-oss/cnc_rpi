/**
 * @file Device_t.hpp
 * @brief Clase principal del dispositivo que controla el motor paso a paso TB6600
 *        y la pantalla OLED SSD1306.
 *
 * @details Define la clase Device::Device_t que encapsula el control del motor
 * paso a paso (usando bcm2835 para GPIO), la detección de límites y la pantalla
 * OLED. Permite mover el motor en ambos sentidos, detectar límites máximo/minimo
 * y mostrar el número de vueltas en el display.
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
 * @details La clase controla un motor paso a paso NEMA17 mediante un driver
 * TB6600 usando la librería bcm2835 para acceso a GPIO. El motor puede moverse
 * en ambos sentidos, detectar límites máximo/minimo y reportar el número de
 * vueltas realizadas. La información se muestra en una pantalla OLED SSD1306
 * por I2C.
 *
 * Pines de control (BCM numbering):
 *   - ENA (Enable) -> GPIO_26
 *   - DIR (Direction) -> GPIO_21
 *   - PUL (Step) -> GPIO_20
 *   - Límite mínimo -> GPIO_16
 *   - Límite máximo -> GPIO_17
 *
 * Microstepping: 8 pulses por paso, 1600 pulses por revolución.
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
     * @details El método:
     *   1. Inicializa el motor y el display OLED.
     *   2. Mueve el motor en un sentido hasta encontrar el límite mínimo.
     *   3. Cuenta las vueltas realizadas.
     *   4. Mueve el motor en el sentido inverso hasta encontrar el límite máximo.
     *   5. Muestra el número total de vueltas y el recorrido en el display OLED.
     *   6. Mantiene el motor detenido y la información en pantalla.
     */
    int run(bool showVersion = false);

    /**
     * @brief Ejecuta una sola secuencia de movimiento del motor.
     * @param direction Dirección: true = un sentido, false = sentido inverso.
     * @param steps Número de pasos a mover.
     * @return Código de salida (0 = éxito, -1 = límite alcanzado).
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
     * @brief Enciende todos los píxeles de la pantalla (vacía en blanco).
     * @details Útil para validar visualmente que el display muestra contenido
     * (patrón inconfundible de pantalla completa). Mantiene la imagen visible
     * unos segundos antes de salir.
     * @return Código de salida (0 = éxito).
     */
    int fillWhite();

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
};

} // namespace Device

#endif // DEVICE_T_HPP
