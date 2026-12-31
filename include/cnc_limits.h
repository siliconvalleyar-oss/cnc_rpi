#ifndef _CNC_LIMITS_H_
#define _CNC_LIMITS_H_

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

// Limit switch states
typedef enum {
    LIMIT_OPEN,       // Not pressed (normally open, not triggered)
    LIMIT_CLOSED,     // Pressed (limit triggered)
    LIMIT_UNKNOWN
} LimitState;

// Limit switch configuration per axis
typedef struct {
    int gpio_min;
    int gpio_max;
    LimitState state_min;
    LimitState state_max;
    bool triggered_min;
    bool triggered_max;
    bool min_active_low;  // true = limit triggers when GPIO reads 0
    bool max_active_low;  // true = limit triggers when GPIO reads 0
} LimitConfig;

// Homing state machine
typedef enum {
    HOMING_IDLE,
    HOMING_MIN,
    HOMING_MAX,
    HOMING_SEEK,      // Moving toward limit switch
    HOMING_LOCATE,    // Slow approach after trigger
    HOMING_PULLOFF,   // Retract from limit switch
    HOMING_DONE       // Homing complete
} HomingState;

// Homing parameters per axis
typedef struct {
    float speed_seek;      // Fast approach speed (mm/min)
    float speed_locate;    // Slow approach speed (mm/min)
    float pull_off_distance;  // Retraction distance after trigger (mm)
    bool use_min_limit;    // true = home to min, false = home to max
    bool limit_active_low; // true = limit triggers on LOW (0)
} HomingParams;

// Initialize limit switches
void limits_init(void);

// Read limit switch state for an axis
// axis: 0=X, 1=Y, 2=Z
LimitState limits_read(int axis);

// Check if min limit triggered for an axis
bool limits_min_triggered(int axis);

// Check if max limit triggered for an axis
bool limits_max_triggered(int axis);

// Check if any limit triggered on any axis
bool limits_any_triggered(void);

// Lee una vez los dos finales de un eje. Devuelve true si cualquiera esta
// activo; min_t/max_t reciben el estado de cada uno.
bool limits_axis_triggered(int axis, bool* min_t, bool* max_t);

// Get limit config
LimitConfig limits_get_config(int axis);

// Set limit config (gpio_min, gpio_max, active_low polarities)
void limits_set_config(int axis, int gpio_min, int gpio_max,
                       bool min_active_low = true, bool max_active_low = true);

// Homing cycle for an axis
// Returns true if homing successful, false if timeout or error
bool limits_homming_axis(int axis);

// Home all axes on startup (respects AUTO_HOME_ON_START config)
// Devuelve true si los tres ejes terminaron el homing sin error.
bool limits_home_all(void);

// Get homing state
HomingState limits_get_homing_state(void);

// Set homing state
void limits_set_homing_state(HomingState state);

// Check if all axes are homed
bool limits_are_all_homed(void);

// Referenciado por eje y anulacion (al soltar motores o cambiar ajustes).
bool limits_axis_homed(int axis);
void limits_invalidate_homing(void);

// Get homing parameters for an axis
HomingParams limits_get_homing_params(int axis);

// Set homing parameters for an axis
void limits_set_homing_params(int axis, float speed_seek,
                              float speed_locate,
                              float pull_off_distance,
                              bool use_min_limit,
                              bool limit_active_low);

// Report homing status to OLED
void limits_report_status(void);

#endif // _CNC_LIMITS_H_