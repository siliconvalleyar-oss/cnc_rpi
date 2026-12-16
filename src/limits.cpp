#include "limits.h"
#include "stepper.h"
#include <bcm2835.h>
#include <stdio.h>

// Static state
static LimitConfig g_limits = {
    LIMIT_X_MIN,   // gpio_min
    LIMIT_X_MAX,   // gpio_max
    LIMIT_OPEN,    // state_min
    LIMIT_OPEN,    // state_max
    false,         // triggered_min
    false          // triggered_max
};

// Homing state
static HomingState g_homing_state = HOMING_IDLE;

// Initialize limit switches using BCM2835
void limits_init(void) {
    if (!bcm2835_init()) {
        printf("Error: BCM2835 init failed\n");
        return;
    }
    
    // Set limit switch GPIO pins as input with pull-ups
    // X min: GPIO4, X max: GPIO18
    bcm2835_gpio_fsel(4, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_set_pud(4, BCM2835_GPIO_PUD_UP);
    
    bcm2835_gpio_fsel(18, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_set_pud(18, BCM2835_GPIO_PUD_UP);
    
    // Set default configurable Y and Z pins as input
    bcm2835_gpio_fsel(25, BCM2835_GPIO_FSEL_INPT); // Y min
    bcm2835_gpio_set_pud(25, BCM2835_GPIO_PUD_UP);
    
    bcm2835_gpio_fsel(27, BCM2835_GPIO_FSEL_INPT); // Y max
    bcm2835_gpio_set_pud(27, BCM2835_GPIO_PUD_UP);
    
    bcm2835_gpio_fsel(31, BCM2835_GPIO_FSEL_INPT); // Z min
    bcm2835_gpio_set_pud(31, BCM2835_GPIO_PUD_UP);
    
    bcm2835_gpio_fsel(32, BCM2835_GPIO_FSEL_INPT); // Z max
    bcm2835_gpio_set_pud(32, BCM2835_GPIO_PUD_UP);
    
    printf("Limit switches initialized\n");
}

// Read limit switch state for an axis
LimitState limits_read(int axis) {
    bool val;
    switch (axis) {
        case 0: // X axis
            val = bcm2835_gpio_lev(4);
            break;
        case 1: // Y axis
            val = bcm2835_gpio_lev(25);
            break;
        case 2: // Z axis
            val = bcm2835_gpio_lev(31);
            break;
        default:
            return LIMIT_UNKNOWN;
    }
    // Active-low: 0 = pressed, 1 = not pressed
    return val ? LIMIT_OPEN : LIMIT_CLOSED;
}

// Check if min limit triggered
bool limits_min_triggered(int axis) {
    LimitState state = limits_read(axis);
    return (state == LIMIT_CLOSED);
}

// Check if max limit triggered
bool limits_max_triggered(int axis) {
    LimitState state = limits_read(axis);
    return (state == LIMIT_CLOSED);
}

// Check if any limit triggered
bool limits_any_triggered(void) {
    // Check X axis
    if (limits_min_triggered(0) || limits_max_triggered(0)) return true;
    // Check Y axis
    if (limits_min_triggered(1) || limits_max_triggered(1)) return true;
    // Check Z axis
    if (limits_min_triggered(2) || limits_max_triggered(2)) return true;
    return false;
}

// Homing cycle for an axis
void limits_homming_axis(int axis) {
    // Simple homing: move toward min limit, trigger, then set zero
    g_homing_state = HOMING_SEEK;
    
    printf("Homing axis %d\n", axis);
    
    // In a real implementation, this would be non-blocking
    // For now, do a simple blocking homing
    bool found = false;
    
    // Enable motor driver before moving (active-low enable)
    stepper_set_enable(true);
    
    // Move toward min limit at slow speed
    stepper_set_axis(axis, HIGH, false); // Negative direction
    
    // Wait for limit to trigger (with timeout)
    int timeout = 10000; // 10 second timeout
    while (timeout-- > 0) {
        if (limits_min_triggered(axis)) {
            found = true;
            break;
        }
        bcm2835_delay(1);
    }
    
    if (found) {
        // Stop at limit
        stepper_set_axis(axis, LOW, false);
        
        // Set position to zero
        // This depends on the axis - need to call appropriate move function
        printf("Axis %d homed at min limit\n", axis);
    } else {
        printf("Axis %d homing timeout\n", axis);
    }
    
    g_homing_state = HOMING_IDLE;
    stepper_set_enable(false);
}

// Home all axes on startup
void limits_home_all(void) {
    printf("Homing all axes...\n");
    limits_homming_axis(0); // X
    limits_homming_axis(1); // Y
    limits_homming_axis(2); // Z
    printf("All axes homed\n");
}

// Get homing state
HomingState limits_get_homing_state(void) {
    return g_homing_state;
}

// Set homing state
void limits_set_homing_state(HomingState state) {
    g_homing_state = state;
}

// Get limit config
LimitConfig limits_get_config(int axis) {
    LimitConfig cfg;
    switch (axis) {
        case 0:
            cfg.gpio_min = LIMIT_X_MIN;
            cfg.gpio_max = LIMIT_X_MAX;
            break;
        case 1:
            cfg.gpio_min = LIMIT_Y_MIN;
            cfg.gpio_max = LIMIT_Y_MAX;
            break;
        case 2:
            cfg.gpio_min = LIMIT_Z_MIN;
            cfg.gpio_max = LIMIT_Z_MAX;
            break;
        default:
            cfg.gpio_min = 0;
            cfg.gpio_max = 0;
            break;
    }
    return cfg;
}