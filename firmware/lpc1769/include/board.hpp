/**
 * @file board.hpp
 * @brief HAL del LPC1769: pines del eje, retardos y consola UART0.
 *
 * @details Mapa de pines (todos en el puerto 0, configurables aquí):
 *   STEP = P0.4, DIR = P0.5, ENABLE = P0.6,
 *   sensor derecho = P0.7, final de carrera izquierdo = P0.8.
 * La consola usa UART0 en P0.2 (TX) y P0.3 (RX) a 115200 8N1.
 */

#ifndef BOARD_HPP
#define BOARD_HPP

#include <cstddef>
#include <cstdint>

namespace board {

/** @brief Pin GPIO identificado por puerto y bit. */
struct Pin {
    uint8_t port;
    uint8_t bit;
};

constexpr Pin PIN_STEP{0, 4};
constexpr Pin PIN_DIR{0, 5};
constexpr Pin PIN_EN{0, 6};
constexpr Pin PIN_SENSOR_RIGHT{0, 7};
constexpr Pin PIN_SENSOR_LEFT{0, 8};

/** @brief Configura relojes, GPIO, Timer0 y UART0. */
void init();

/** @brief Escribe un pin configurado como salida. */
void write(Pin pin, bool high);

/** @brief Lee un pin configurado como entrada. */
bool read(Pin pin);

/** @brief Retardo en microsegundos con Timer0. */
void delay_us(uint32_t us);

/** @brief Retardo en milisegundos. */
void delay_ms(uint32_t ms);

/** @brief Escribe un carácter por UART0 (bloqueante). */
void console_putc(char c);

/** @brief Escribe una cadena por UART0. */
void console_write(const char* text, size_t len);

/** @brief true si hay un carácter recibido por UART0. */
bool console_read_char(char* out);

/**
 * @brief Caracteres recibidos y descartados por estar lleno el buffer.
 * @details Se incrementa en la interrupción de UART0; el bucle principal solo
 * lo lee (lectura de 32 bits alineada, atómica en el Cortex-M3).
 */
uint32_t console_dropped_count();

}  // namespace board

#endif  // BOARD_HPP
