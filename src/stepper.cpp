#include "stepper.h"
#include <bcm2835.h>
#include <stdio.h>

// Static state
static CncPosition g_position = {0, 0, 0};
static CncStepperState g_stepper = {
    true, true, true,      // axes enabled
    true, true, true,      // directions (positive start)
    0, 0, 0,               // step counts
    0, 0, 0,               // target steps
    false, false, false    // busy flags
};

// BCM2835 GPIO setup for stepper pins
static void stepper_gpio_setup(void) {
    // Initialize BCM2835
    if (!bcm2835_init()) {
        printf("Error: BCM2835 init failed\n");
        return;
    }
    
    // Set step/dir/enable pins as output
    // X axis
    bcm2835_gpio_fsel(STEP_PIN_X, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(DIR_PIN_X, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(EN_PIN_X, BCM2835_GPIO_FSEL_OUTP);
    
    // Y axis (configurable defaults)
    bcm2835_gpio_fsel(STEP_PIN_Y, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(DIR_PIN_Y, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(EN_PIN_Y, BCM2835_GPIO_FSEL_OUTP);
    
    // Z axis (configurable defaults)
    bcm2835_gpio_fsel(STEP_PIN_Z, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(DIR_PIN_Z, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(EN_PIN_Z, BCM2835_GPIO_FSEL_OUTP);
    
    // Set all pins to initial state (disabled)
    bcm2835_gpio_write(STEP_PIN_X, LOW);
    bcm2835_gpio_write(DIR_PIN_X, HIGH);  // default direction
    bcm2835_gpio_write(EN_PIN_X, HIGH);   // enabled (active-low for TB6600)
    
    bcm2835_gpio_write(STEP_PIN_Y, LOW);
    bcm2835_gpio_write(DIR_PIN_Y, HIGH);
    bcm2835_gpio_write(EN_PIN_Y, HIGH);
    
    bcm2835_gpio_write(STEP_PIN_Z, LOW);
    bcm2835_gpio_write(DIR_PIN_Z, HIGH);
    bcm2835_gpio_write(EN_PIN_Z, HIGH);
}

// Initialize stepper motors
void stepper_init(void) {
    stepper_gpio_setup();
    // Set initial enable state (disabled = HIGH for TB6600)
    stepper_set_enable(false);
    printf("Stepper motors initialized\n");
}

// Set step and direction for an axis
void stepper_set_axis(int axis, bool step_level, bool dir_level) {
    switch (axis) {
        case 0: // X axis
            bcm2835_gpio_write(STEP_PIN_X, step_level);
            bcm2835_gpio_write(DIR_PIN_X, dir_level);
            g_stepper.x_direction = dir_level;
            break;
        case 1: // Y axis
            bcm2835_gpio_write(STEP_PIN_Y, step_level);
            bcm2835_gpio_write(DIR_PIN_Y, dir_level);
            g_stepper.y_direction = dir_level;
            break;
        case 2: // Z axis
            bcm2835_gpio_write(STEP_PIN_Z, step_level);
            bcm2835_gpio_write(DIR_PIN_Z, dir_level);
            g_stepper.z_direction = dir_level;
            break;
    }
}

// Step pulse for X axis
void stepper_step_x(void) {
    bcm2835_gpio_write(STEP_PIN_X, HIGH);
    bcm2835_delayMicroseconds(1);  // Pulse width
    bcm2835_gpio_write(STEP_PIN_X, LOW);
    g_stepper.x_step_count++;
    g_stepper.x_busy = (g_stepper.x_step_count < g_stepper.x_target_steps);
}

// Step pulse for Y axis
void stepper_step_y(void) {
    bcm2835_gpio_write(STEP_PIN_Y, HIGH);
    bcm2835_delayMicroseconds(1);  // Pulse width
    bcm2835_gpio_write(STEP_PIN_Y, LOW);
    g_stepper.y_step_count++;
    g_stepper.y_busy = (g_stepper.y_step_count < g_stepper.y_target_steps);
}

// Step pulse for Z axis
void stepper_step_z(void) {
    bcm2835_gpio_write(STEP_PIN_Z, HIGH);
    bcm2835_delayMicroseconds(1);  // Pulse width
    bcm2835_gpio_write(STEP_PIN_Z, LOW);
    g_stepper.z_step_count++;
    g_stepper.z_busy = (g_stepper.z_step_count < g_stepper.z_target_steps);
}

// Move to position in mm (absolute)
void stepper_move_x_mm(float mm) {
    if (mm < 0) mm = 0;
    if (mm > cnf.x_max_travel) mm = cnf.x_max_travel;
    
    long target_steps = (long)(mm * cnf.x_steps_per_mm);
    g_stepper.x_target_steps = (target_steps > 0) ? target_steps : 0;
    g_stepper.x_step_count = 0;
    g_stepper.x_busy = (g_stepper.x_step_count < g_stepper.x_target_steps);
    
    // Set direction based on current vs target position
    CncPosition pos = stepper_get_position();
    if (mm > pos.x_position) {
        stepper_set_axis(0, HIGH, true);  // Positive direction
    } else {
        stepper_set_axis(0, HIGH, false); // Negative direction
    }
}

void stepper_move_y_mm(float mm) {
    if (mm < 0) mm = 0;
    if (mm > cnf.y_max_travel) mm = cnf.y_max_travel;
    
    long target_steps = (long)(mm * cnf.y_steps_per_mm);
    g_stepper.y_target_steps = (target_steps > 0) ? target_steps : 0;
    g_stepper.y_step_count = 0;
    g_stepper.y_busy = (g_stepper.y_step_count < g_stepper.y_target_steps);
    
    // Set direction based on current vs target position
    CncPosition pos = stepper_get_position();
    if (mm > pos.y_position) {
        stepper_set_axis(1, HIGH, true);  // Positive direction
    } else {
        stepper_set_axis(1, HIGH, false); // Negative direction
    }
}

void stepper_move_z_mm(float mm) {
    if (mm < 0) mm = 0;
    if (mm > cnf.z_max_travel) mm = cnf.z_max_travel;
    
    long target_steps = (long)(mm * cnf.z_steps_per_mm);
    g_stepper.z_target_steps = (target_steps > 0) ? target_steps : 0;
    g_stepper.z_step_count = 0;
    g_stepper.z_busy = (g_stepper.z_step_count < g_stepper.z_target_steps);
    
    // Set direction based on current vs target position
    CncPosition pos = stepper_get_position();
    if (mm > pos.z_position) {
        stepper_set_axis(2, HIGH, true);  // Positive direction
    } else {
        stepper_set_axis(2, HIGH, false); // Negative direction
    }
}

// Set relative move
void stepper_relative_x_mm(float mm) {
    // Get current position and add relative move
    CncPosition pos = stepper_get_position();
    stepper_move_x_mm(pos.x_position + mm);
}

void stepper_relative_y_mm(float mm) {
    CncPosition pos = stepper_get_position();
    stepper_move_y_mm(pos.y_position + mm);
}

void stepper_relative_z_mm(float mm) {
    CncPosition pos = stepper_get_position();
    stepper_move_z_mm(pos.z_position + mm);
}

// Get current position
CncPosition stepper_get_position(void) {
    return g_position;
}

// Wake stepper from sleep
void stepper_wake(void) {
    stepper_set_enable(true);
}

// Set enable state for all axes
void stepper_set_enable(bool enabled) {
    // TB6600 enable is active-low: LOW = enabled, HIGH = disabled
    bool level = !enabled;  // Invert for active-low
    bcm2835_gpio_write(EN_PIN_X, level);
    bcm2835_gpio_write(EN_PIN_Y, level);
    bcm2835_gpio_write(EN_PIN_Z, level);
    
    g_stepper.x_enabled = enabled;
    g_stepper.y_enabled = enabled;
    g_stepper.z_enabled = enabled;
}

// Set speed (mm/min) for axis
void stepper_set_speed_mm_min(float speed_x, float speed_y, float speed_z) {
    // Calculate delay per step based on speed
    // speed_mm_min = mm/min
    // steps_per_rev = 3200 (1/16 microstepping)
    // steps_per_mm = configured value
    // delay_us per step = 60,000,000 / (speed_mm_min * steps_per_mm)
    
    // For now, store speeds for use in the planner
    (void)speed_x;
    (void)speed_y;
    (void)speed_z;
}

// Check if any axis is moving
bool stepper_any_moving(void) {
    return g_stepper.x_busy || g_stepper.y_busy || g_stepper.z_busy;
}

// Cleanup GPIO on exit
void stepper_cleanup(void) {
    stepper_set_enable(false);
    bcm2835_gpio_write(STEP_PIN_X, LOW);
    bcm2835_gpio_write(DIR_PIN_X, LOW);
    bcm2835_gpio_write(EN_PIN_X, HIGH);
    
    bcm2835_gpio_write(STEP_PIN_Y, LOW);
    bcm2835_gpio_write(DIR_PIN_Y, LOW);
    bcm2835_gpio_write(EN_PIN_Y, HIGH);
    
    bcm2835_gpio_write(STEP_PIN_Z, LOW);
    bcm2835_gpio_write(DIR_PIN_Z, LOW);
    bcm2835_gpio_write(EN_PIN_Z, HIGH);
    
    bcm2835_close();
}