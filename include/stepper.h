#ifndef _STEPPER_H_
#define _STEPPER_H_

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

// Forward declarations
typedef struct {
    float x_position;
    float y_position;
    float z_position;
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

// Stepper motor initialization using BCM2835
void stepper_init(void);

// Set step and direction for an axis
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

// Get current position
CncPosition stepper_get_position(void);

// Wake stepper from sleep
void stepper_wake(void);

// Set enable state for all axes
void stepper_set_enable(bool enabled);

// Set speed (mm/min) for axis
void stepper_set_speed_mm_min(float speed_x, float speed_y, float speed_z);

// Check if any axis is moving
bool stepper_any_moving(void);

#endif // _STEPPER_H_