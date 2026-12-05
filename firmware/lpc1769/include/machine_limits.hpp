/**
 * @file machine_limits.hpp
 * @brief Límites del eje guardados en el sector 29 de la flash del LPC1769.
 *
 * @details Sustituye a limits.json de la versión Raspberry Pi: el LPC1769 no
 * tiene sistema de archivos, así que la calibración se guarda con IAP en el
 * último sector de flash (0x78000), fuera de la imagen del firmware.
 */

#ifndef MACHINE_LIMITS_HPP
#define MACHINE_LIMITS_HPP

namespace cnc {

/** @brief Datos de la última calibración del eje. */
struct MachineLimits {
    /** @brief true si la última calibración terminó con ambos topes. */
    bool calibrated = false;
    /** @brief Recorrido útil entre el tope derecho y el izquierdo, en pasos. */
    int travel_steps = 0;
    /** @brief Posición del tope izquierdo respecto del derecho (negativa). */
    int left_step = 0;
    /** @brief Posición donde la calibración dejó el eje (pasos desde la derecha). */
    int origin_step = 0;
    /** @brief Pasos por milímetro del eje; 0 si no se configuró. */
    double steps_per_mm = 0.0;
};

/**
 * @brief Lee la calibración guardada en flash.
 * @return true si hay una calibración válida (magic y checksum correctos).
 */
bool limits_load(MachineLimits& out);

/**
 * @brief Guarda la calibración en flash (borra y reescribe el sector 29).
 * @return true si la escritura terminó sin error.
 */
bool limits_save(const MachineLimits& limits);

}  // namespace cnc

#endif  // MACHINE_LIMITS_HPP
