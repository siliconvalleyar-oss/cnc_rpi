#ifndef _LIMITS_H_
#define _LIMITS_H_

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

// Limit switch states
typedef enum {
    LIMIT_OPEN,   // Not pressed (normally open)
    LIMIT_CLOSED, // Pressed (limit triggered)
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
} LimitConfig;

// Homing state machine
typedef enum {
    HOMING_IDLE,
    HOMING_MIN,
    HOMING_MAX,
    HOMING_SEEK,
    HOMING_LOCATE,
    HOMING_PULLOFF
} HomingState;

// Initialize limit switches
void limits_init(void);

// Read limit switch state for an axis
LimitState limits_read(int axis);

// Check if min limit triggered
bool limits_min_triggered(int axis);

// Check if max limit triggered
bool limits_max_triggered(int axis);

// Check if any limit triggered
bool limits_any_triggered(void);

// Homing cycle for an axis
void limits_homming_axis(int axis);

// Home all axes on startup
void limits_home_all(void);

// Get homing state
HomingState limits_get_homing_state(void);

// Set homing state
void limits_set_homing_state(HomingState state);

// Get limit config
LimitConfig limits_get_config(int axis);

#endif // _LIMITS_H_