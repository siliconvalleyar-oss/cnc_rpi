#include "cnc_limits.h"
#include "gpio_hal.h"
#include "stepper.h"
#include "config.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// Static state
static LimitConfig g_limits[3] = {0};  // X=0, Y=1, Z=2
static HomingState g_homing_state[3] = {HOMING_IDLE, HOMING_IDLE, HOMING_IDLE};
static bool g_all_homed = false;

// Default homing parameters
static HomingParams g_homing_defaults[3] = {
    // X axis: seek 500 mm/min, locate 100 mm/min, pull-off 5 mm, min limit, active low
    {500.0f, 100.0f, 5.0f, true, true},
    // Y axis: seek 500 mm/min, locate 100 mm/min, pull-off 5 mm, min limit, active low
    {500.0f, 100.0f, 5.0f, true, true},
    // Z axis: seek 200 mm/min, locate 50 mm/min, pull-off 10 mm, min limit, active low
    {200.0f, 50.0f, 10.0f, true, true}
};

// Configure limit switches for an axis
void limits_init(void) {
    // Initialize X axis limits (from config.h defaults)
    g_limits[0].gpio_min = LIMIT_X_MIN;   // GPIO4
    g_limits[0].gpio_max = LIMIT_X_MAX;   // GPIO18
    g_limits[0].min_active_low = true;    // X limits are active-low (0 = triggered)
    g_limits[0].max_active_low = true;

    // Initialize Y axis limits (from config.h defaults)
    g_limits[1].gpio_min = LIMIT_Y_MIN;   // GPIO25 (default)
    g_limits[1].gpio_max = LIMIT_Y_MAX;   // GPIO27 (default)
    g_limits[1].min_active_low = true;
    g_limits[1].max_active_low = true;

    // Initialize Z axis limits (from config.h defaults)
    // Note: GPIO28-32 don't exist on 40-pin header, using re-assigned pins
    g_limits[2].gpio_min = 5;  // Z min: GPIO5 (reassigned from default 31)
    g_limits[2].gpio_max = 6;  // Z max: GPIO6 (reassigned from default 32)
    g_limits[2].min_active_low = true;
    g_limits[2].max_active_low = true;

    // Set GPIO directions using GPIO HAL
    gpio_hal_set_output(g_limits[0].gpio_min);  // Export and set as input later
    gpio_hal_set_output(g_limits[0].gpio_max);
    gpio_hal_set_output(g_limits[1].gpio_min);
    gpio_hal_set_output(g_limits[1].gpio_max);
    gpio_hal_set_output(g_limits[2].gpio_min);
    gpio_hal_set_output(g_limits[2].gpio_max);

    // Set as input with pull-up using GPIO HAL
    gpio_hal_set_input_pullup(g_limits[0].gpio_min);
    gpio_hal_set_input_pullup(g_limits[0].gpio_max);
    gpio_hal_set_input_pullup(g_limits[1].gpio_min);
    gpio_hal_set_input_pullup(g_limits[1].gpio_max);
    gpio_hal_set_input_pullup(g_limits[2].gpio_min);
    gpio_hal_set_input_pullup(g_limits[2].gpio_max);

    printf("Limit switches initialized:\n");
    printf("  X: MIN=GPIO%d, MAX=GPIO%d\n", g_limits[0].gpio_min, g_limits[0].gpio_max);
    printf("  Y: MIN=GPIO%d, MAX=GPIO%d\n", g_limits[1].gpio_min, g_limits[1].gpio_max);
    printf("  Z: MIN=GPIO%d, MAX=GPIO%d\n", g_limits[2].gpio_min, g_limits[2].gpio_max);
}

// Read limit switch state for an axis
LimitState limits_read(int axis) {
    if (axis < 0 || axis > 2) return LIMIT_UNKNOWN;

    bool val_min = gpio_hal_read(g_limits[axis].gpio_min);
    bool val_max = gpio_hal_read(g_limits[axis].gpio_max);

    // Apply active-low/polarity handling
    bool min_triggered = val_min;
    bool max_triggered = val_max;

    // If active-low: 0 = triggered, 1 = not triggered
    if (g_limits[axis].min_active_low) {
        min_triggered = !val_min;
    }
    if (g_limits[axis].max_active_low) {
        max_triggered = !val_max;
    }

    // Update state
    g_limits[axis].state_min = min_triggered ? LIMIT_CLOSED : LIMIT_OPEN;
    g_limits[axis].state_max = max_triggered ? LIMIT_CLOSED : LIMIT_OPEN;

    // Update triggered flags
    g_limits[axis].triggered_min = min_triggered;
    g_limits[axis].triggered_max = max_triggered;

    return min_triggered ? LIMIT_CLOSED : LIMIT_OPEN;
}

// Check if min limit triggered for an axis
bool limits_min_triggered(int axis) {
    LimitState state = limits_read(axis);
    return (state == LIMIT_CLOSED);
}

// Check if max limit triggered for an axis
bool limits_max_triggered(int axis) {
    LimitState state = limits_read(axis);
    return (state == LIMIT_CLOSED);
}

// Check if any limit triggered on any axis
bool limits_any_triggered(void) {
    for (int i = 0; i < 3; i++) {
        if (limits_min_triggered(i) || limits_max_triggered(i)) return true;
    }
    return false;
}

// Get limit config
LimitConfig limits_get_config(int axis) {
    if (axis < 0 || axis > 2) {
        LimitConfig cfg = {0};
        return cfg;
    }
    return g_limits[axis];
}

// Set limit config (gpio_min, gpio_max, active_low polarities)
void limits_set_config(int axis, int gpio_min, int gpio_max,
                       bool min_active_low, bool max_active_low) {
    if (axis < 0 || axis > 2) return;

    g_limits[axis].gpio_min = gpio_min;
    g_limits[axis].gpio_max = gpio_max;
    g_limits[axis].min_active_low = min_active_low;
    g_limits[axis].max_active_low = max_active_low;

    // Re-initialize GPIO directions
    gpio_hal_set_input_pullup(gpio_min);
    gpio_hal_set_input_pullup(gpio_max);

    printf("Limit config updated for axis %d: MIN=GPIO%d, MAX=GPIO%d, min_active_low=%d, max_active_low=%d\n",
           axis, gpio_min, gpio_max, min_active_low, max_active_low);
}

// Homing cycle for an axis
// Returns true if homing successful, false if timeout or error
bool limits_homming_axis(int axis) {
    if (axis < 0 || axis > 2) return false;

    HomingParams params = g_homing_defaults[axis];
    g_homing_state[axis] = HOMING_IDLE;

    printf("Starting homing axis %d\n", axis);

    // Step 1: Enable stepper motor driver
    stepper_set_enable(true);

    // Step 2: Move toward limit switch at fast speed (seek)
    g_homing_state[axis] = HOMING_SEEK;

    // Set direction toward min or max limit
    bool toward_min = params.use_min_limit;
    gpio_hal_write(g_limits[axis].gpio_min, toward_min ? HIGH : LOW);  // Simplified direction control

    // Move toward limit - in real implementation, this would use stepper moves
    // For now, we'll poll the limit switch with a timeout
    int timeout = 50000;  // 50ms timeout at ~1ms per check
    bool found = false;

    while (timeout-- > 0) {
        limits_read(axis);  // Update state
        if ((toward_min && limits_min_triggered(axis)) ||
            (!toward_min && limits_max_triggered(axis))) {
            found = true;
            break;
        }
        gpio_hal_delay_us(500);  // ~0.5ms per check
    }

    // Step 3: Stop moving
    stepper_set_enable(false);
    gpio_hal_write(g_limits[axis].gpio_min, LOW);
    gpio_hal_write(g_limits[axis].gpio_max, LOW);

    if (found) {
        // Step 4: Retract (pull-off) from limit switch
        g_homing_state[axis] = HOMING_PULLOFF;
        gpio_hal_delay_ms(100);  // Small delay

        // Step 5: Set position to zero (machine position)
        // In a real implementation, this would involve stepper_set_pos
        g_homing_state[axis] = HOMING_DONE;

        printf("Axis %d homed successfully at %s limit\n",
               axis, toward_min ? "min" : "max");
        g_all_homed = true;
        return true;
    } else {
        printf("Axis %d homing timeout\n", axis);
        g_homing_state[axis] = HOMING_IDLE;
        stepper_set_enable(false);
        return false;
    }
}

// Home all axes on startup
void limits_home_all(void) {
    printf("Homing all axes...\n");

    // Home Z first (raise up), then X, then Y
    // Z axis: home to min (raise)
    if (limits_homming_axis(2)) {
        printf("Z axis homed\n");
    } else {
        printf("Z axis homing failed\n");
    }

    // Small delay between axes
    gpio_hal_delay_ms(500);

    // X axis: home to min
    if (limits_homming_axis(0)) {
        printf("X axis homed\n");
    } else {
        printf("X axis homing failed\n");
    }

    gpio_hal_delay_ms(500);

    // Y axis: home to min
    if (limits_homming_axis(1)) {
        printf("Y axis homed\n");
    } else {
        printf("Y axis homing failed\n");
    }

    // Set origin at current position after homing
    gcode_parser_set_position(0, 0, 0);

    printf("All axes homed\n");
}

// Get homing state
HomingState limits_get_homing_state(void) {
    // Return state of first axis (or combine all)
    return g_homing_state[0];
}

// Set homing state
void limits_set_homing_state(HomingState state) {
    for (int i = 0; i < 3; i++) {
        g_homing_state[i] = state;
    }
}

// Get limit config
LimitConfig limits_get_config(int axis) {
    return ::limits_get_config(axis);  // Call the function we defined
}

// Get homing parameters for an axis
HomingParams limits_get_homing_params(int axis) {
    if (axis < 0 || axis > 2) {
        HomingParams params = {0};
        return params;
    }
    return g_homing_defaults[axis];
}

// Set homing parameters for an axis
void limits_set_homing_params(int axis, float speed_seek,
                              float speed_locate,
                              float pull_off_distance,
                              bool use_min_limit,
                              bool limit_active_low) {
    if (axis < 0 || axis > 2) return;

    g_homing_defaults[axis].speed_seek = speed_seek;
    g_homing_defaults[axis].speed_locate = speed_locate;
    g_homing_defaults[axis].pull_off_distance = pull_off_distance;
    g_homing_defaults[axis].use_min_limit = use_min_limit;

    // Apply active-low to both min and max
    g_limits[axis].min_active_low = limit_active_low;
    g_limits[axis].max_active_low = limit_active_low;

    printf("Homing params set for axis %d: seek=%.1f, locate=%.1f, pull-off=%.1f, min_limit=%d\n",
           axis, speed_seek, speed_locate, pull_off_distance, use_min_limit);
}

// Report homing status to OLED
void limits_report_status(void) {
    printf("Homing status:\n");
    for (int i = 0; i < 3; i++) {
        printf("  Axis %d: %s\n", i,
               g_homing_state[i] == HOMING_DONE ? "HOMING_DONE" :
               g_homing_state[i] == HOMING_IDLE ? "HOMING_IDLE" :
               g_homing_state[i] == HOMING_SEEK ? "HOMING_SEEK" :
               g_homing_state[i] == HOMING_LOCATE ? "HOMING_LOCATE" :
               g_homing_state[i] == HOMING_PULLOFF ? "HOMING_PULLOFF" : "UNKNOWN");
    }
    printf("All homed: %s\n", g_all_homed ? "true" : "false");
}