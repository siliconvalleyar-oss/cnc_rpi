#ifndef _STEPPER_H_
#define _STEPPER_H_

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

// Forward declarations
typedef struct {
    float x;
    float y;
    float z;
} CncPosition;

typedef struct {
    bool x_enabled;
    bool y_enabled;
    bool z_enabled;
    bool x_direction;     // true = positive, false = negative
    bool y_direction;
    bool z_direction;
    uint32_t x_step_count;
    uint32_t y_step_count;
    uint32_t z_step_count;
    uint32_t x_target_steps;
    uint32_t y_target_steps;
    uint32_t z_target_steps;
    bool x_busy;
    bool y_busy;
    bool z_busy;
} CncStepperState;

// Stepper motor initialization (GPIO via gpio_hal)
void stepper_init(void);

// Set step and direction levels directly for an axis
void stepper_set_axis(int axis, bool step_level, bool dir_level);
void stepper_step_x(void);
void stepper_step_y(void);
void stepper_step_z(void);

// Move to position in mm (absolute)
void stepper_move_x_mm(float mm);
void stepper_move_y_mm(float mm);
void stepper_move_z_mm(float mm);

// Set relative move
void stepper_relative_x_mm(float mm);
void stepper_relative_y_mm(float mm);
void stepper_relative_z_mm(float mm);

// Movimiento lineal coordinado (deltas en mm) a un avance dado (mm/min).
// Genera los pulsos STEP reales, respeta limites de recorrido y se detiene si
// se activa un final de carrera en la direccion de movimiento.
// Devuelve true si el movimiento termino completo, false si lo detuvo un limite.
bool stepper_move_linear_mm(float dx, float dy, float dz, float feed_mm_min);

// Movimiento relativo de un eje SIN limites de software. Revisa el estop y el
// final de carrera hacia el que avanza en cada paso; si se activa, se detiene
// y marca *error = true. Devuelve false si se detuvo por error.
bool stepper_move_raw_mm(int axis, float delta_mm, float feed_mm_min,
                         bool* error = nullptr);

// Movimiento relativo de un eje que revisa los finales en cada paso y se
// detiene en cuanto se activa el final del sentido de avance (para homing).
// Devuelve true si se detuvo por el limite esperado; moved_mm recibe lo
// recorrido. Si se activa el final opuesto o el estop, devuelve false y
// marca *error = true.
bool stepper_move_raw_until_limit(int axis, float delta_mm, float feed_mm_min,
                                  float* moved_mm, bool* error = nullptr);

// Sonda: true si la entrada de sonda (probe_pin) esta activa.
bool stepper_probe_triggered(void);

// Movimiento lineal de sonda: avanza hasta que la sonda se activa o termina.
// Devuelve 1 = sonda tocada, 0 = termino sin tocar, -1 = detenido por limite.
int stepper_probe_move_mm(float dx, float dy, float dz, float feed_mm_min);

// Sonda con condicion configurable:
// expect_triggered = true  -> se detiene cuando la sonda se activa (G38.2/G38.3).
// expect_triggered = false -> se detiene cuando la sonda se libera (G38.4/G38.5).
// Devuelve 1 = condicion cumplida, 0 = fin sin contacto/liberacion,
// -1 = limite, -2 = timeout, -3 = sonda no configurada u ocupada.
int stepper_probe_move_mm_ex(float dx, float dy, float dz, float feed_mm_min,
                            bool expect_triggered);

// Resultado detallado de un palpado.
typedef struct {
    int status;          // 1=ok, 0=sin contacto, -1=limite, -2=timeout, -3=error
    int axis;            // 0=X, 1=Y, 2=Z, -1=combinado/ninguno
    float pos[3];        // posicion de maquina alcanzada (mm)
    long steps[3];       // pasos de maquina alcanzados
    double elapsed_s;    // tiempo transcurrido
} ProbeResult;
ProbeResult stepper_probe_move_result(float dx, float dy, float dz,
                                      float feed_mm_min, bool expect_triggered);

// Modo simulado de sonda para pruebas sin hardware (GPIO real deshabilitado).
// enabled=false vuelve al GPIO configurado.
void stepper_probe_sim_enable(bool enabled);
// El contacto se activa despues de N pasos; -1 = nunca contacta.
void stepper_probe_sim_set_trigger_after_steps(long steps);

// Fija la posicion actual (pasos y mm) sin mover motores.
void stepper_set_position(float x, float y, float z);

// Get current position
CncPosition stepper_get_position(void);

// Wake stepper from sleep
void stepper_wake(void);

// Set enable state for all axes
void stepper_set_enable(bool enabled);

// Set speed (mm/min) for axis
void stepper_set_speed_mm_min(float speed_x, float speed_y, float speed_z);

// Avance por defecto y override (10..200 %)
void stepper_set_feed_rate(float mm_min);
float stepper_get_feed_rate(void);

// Avance real (mm/min) medido en el ultimo movimiento.
float stepper_actual_feed_mm_min(void);

// Paro de emergencia (estop_pin en cnc.conf; -1 = sin entrada).
bool stepper_estop_triggered(void);
// Solicitud de cancelacion (soft reset / stop desde serial o TCP).
void stepper_request_stop(void);
void stepper_clear_stop_request(void);
bool stepper_stop_requested(void);
// Pausa (feed hold): frena con rampa, espera y vuelve a acelerar.
void stepper_set_hold(bool hold);
// Funcion llamada periodicamente durante un movimiento (teclado). NULL = ninguna.
void stepper_set_poll_hook(void (*hook)(void));
// Simulacion para pruebas sin hardware.
void stepper_estop_sim_set(bool triggered);
void stepper_set_feed_override(int percent);
int stepper_get_feed_override(void);

// Check if any axis is moving
bool stepper_any_moving(void);

// --- Alarma enclavada (codigos GRBL/grblHAL) ---
// Con alarma activa se rechaza todo movimiento salvo el homing.
#define ALARM_NONE             0
#define ALARM_HARD_LIMIT       1
#define ALARM_ABORT_MOTION     3
#define ALARM_HOMING_FAIL      9
#define ALARM_ESTOP           10
#define ALARM_HOMING_REQUIRED 11
int  stepper_alarm_code(void);
void stepper_alarm_set(int code);     // conserva la primera causa
void stepper_alarm_clear(void);
// Motivo del ultimo movimiento rechazado (9 = alarma/ocupado, 15 = fuera de
// recorrido; 0 = ninguno). La lectura lo borra.
int  stepper_take_reject(void);
// Unica forma de soltar los motores (M18/M84, $SLP, paro, salida).
// stepper_set_enable(false) ya no los suelta.
void stepper_release(void);

// Libera GPIO y deshabilita motores
void stepper_cleanup(void);

#endif // _STEPPER_H_
