/**
 * @file machine_limits.hpp
 * @brief Límites del eje guardados en limits.json.
 *
 * @details El archivo lo escribe la calibración y se lee al arrancar para
 * conocer el recorrido útil y limitar los movimientos (límites suaves).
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
 * @brief Lee limits.json.
 * @param[out] out Datos leídos (se dejan por defecto si falta una clave).
 * @param path Ruta del archivo.
 * @return true si el archivo existe y se pudo leer.
 */
bool limits_load(MachineLimits& out, const char* path = "limits.json");

/**
 * @brief Escribe limits.json.
 * @return true si el archivo quedó guardado.
 */
bool limits_save(const MachineLimits& limits, const char* path = "limits.json");

}  // namespace cnc

#endif  // MACHINE_LIMITS_HPP
