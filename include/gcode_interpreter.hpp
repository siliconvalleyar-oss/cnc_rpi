/**
 * @file gcode_interpreter.hpp
 * @brief Intérprete G-code mínimo para el eje calibrado.
 *
 * @details Coordenadas de máquina: X = 0 en el tope derecho y X crece hacia la
 * izquierda hasta el recorrido calibrado. G28 ejecuta la calibración de dos
 * topes y deja el eje en el origen; G0/G1 se limitan a ese recorrido (límites
 * suaves) aunque el G-code pida ir más lejos.
 */

#ifndef GCODE_INTERPRETER_HPP
#define GCODE_INTERPRETER_HPP

#include "machine_limits.hpp"
#include "stepper_axis.hpp"

namespace cnc {

/** @brief Intérprete de los comandos que usa esta máquina. */
class GcodeInterpreter {
public:
    /**
     * @brief Crea el intérprete con los límites cargados al arrancar.
     * @param limits Límites de la máquina; G28 los actualiza y los guarda.
     * @param config Velocidades y márgenes de la calibración.
     * @param status Aviso de avance de la calibración (puede ser nullptr).
     * @param save_limits false para que G28 no escriba limits.json (--no-save).
     */
    GcodeInterpreter(MachineLimits& limits, const AxisConfig& config,
                     AxisStatusCallback status, bool save_limits = true);

    /**
     * @brief Ejecuta una línea de G-code.
     * @return false si el comando no se pudo ejecutar.
     */
    bool execute(const char* line);

    /** @brief Posición lógica actual en pasos desde el tope derecho. */
    int position_steps() const {
        return position_steps_;
    }

private:
    /** @brief G28: calibra los dos topes y deja el eje en el origen. */
    bool home();

    /**
     * @brief G0/G1 X: mueve el eje, recortando el destino a los límites suaves.
     * @param target_steps Paso destino (negativo hacia la izquierda).
     */
    bool move_to(int target_steps, double feed_mm_min = 0.0);

    /** @brief M114: informa la posición actual. */
    void report_position() const;

    MachineLimits& limits_;
    AxisConfig config_;
    AxisStatusCallback status_;
    bool save_limits_ = true;
    int position_steps_ = 0;
    double feed_mm_min_ = 300.0;
    bool absolute_ = true;
};

}  // namespace cnc

#endif  // GCODE_INTERPRETER_HPP
