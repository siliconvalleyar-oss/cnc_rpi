/**
 * @file axis_display.hpp
 * @brief Pantalla OLED SSD1306 para la calibración del eje.
 *
 * @details Muestra el avance de la calibración (fase y pasos) y el resultado
 * final con la posición en pasos de cada tope y el recorrido útil. Si el
 * display no responde, todas las funciones son inocuas y la consola sigue
 * funcionando igual.
 */

#ifndef AXIS_DISPLAY_HPP
#define AXIS_DISPLAY_HPP

namespace cnc {

/** @brief Inicializa el I2C y el display. Devuelve false si no hay pantalla. */
bool display_init();

/** @brief true si el display quedó inicializado. */
bool display_available();

/** @brief Muestra la fase en curso y los pasos dados. */
void display_status(const char* phase, int steps);

/** @brief Muestra el resultado: topes, recorrido y origen. */
void display_limits(int right_step, int left_step, int travel_steps,
                    int origin_step, double steps_per_mm);

/** @brief Muestra dos líneas sueltas (avisos, errores, posición actual). */
void display_message(const char* line1, const char* line2);

/** @brief Cierra el I2C. La pantalla queda encendida con el último mensaje. */
void display_close();

}  // namespace cnc

#endif  // AXIS_DISPLAY_HPP
