#ifndef _CONFIG_H_
#define _CONFIG_H_

// === PIN ASSIGNMENTS ===
// Stepper motor drivers
#define STEP_PIN_X    20  // GPIO20 - Step TB6600 X axis
#define DIR_PIN_X     21  // GPIO21 - Dir TB6600 X axis
#define EN_PIN_X      26  // GPIO26 - Enable + TB6600 X axis

// Limit switches
#define LIMIT_X_MIN   4   // GPIO4 - X min limit
#define LIMIT_X_MAX   18  // GPIO18 - X max limit

// Configurable Y axis pins (default - user can redefine)
#define STEP_PIN_Y    22  // Default GPIO22 - Step Y axis
#define DIR_PIN_Y     23  // Default GPIO23 - Dir Y axis
#define EN_PIN_Y      24  // Default GPIO24 - Enable Y axis
#define LIMIT_Y_MIN   25  // Default GPIO25 - Y min limit
#define LIMIT_Y_MAX   27  // Default GPIO27 - Y max limit

// Z axis pins (valid GPIO 0-27). GPIO28-32 do NOT exist on the 40-pin header.
#define STEP_PIN_Z    5   // GPIO5  - Step Z axis
#define DIR_PIN_Z     6   // GPIO6  - Dir Z axis
#define EN_PIN_Z      12  // GPIO12 - Enable Z axis
#define LIMIT_Z_MIN   13  // GPIO13 - Z min limit
#define LIMIT_Z_MAX   16  // GPIO16 - Z max limit

// === TRAVEL LIMITS (mm) ===
#define X_MAX_TRAVEL  200.0  // X axis maximum travel in mm
#define Y_MAX_TRAVEL  200.0  // Y axis maximum travel in mm (configurable)
#define Z_MAX_TRAVEL  250.0  // Z axis maximum travel in mm

// === STEPS PER MM CALCULATIONS ===
// Motor: 200 steps/rev (1.8°)
// Microstepping: 1/16 = 3200 steps/rev
// 
// X and Y: GT2 belt with 20-tooth pulley
//   - Pulley circumference: 20 teeth × 2mm pitch = 40mm per rev
//   - Steps per mm: 3200 steps / 40mm = 80 steps/mm
//
#define X_STEPS_PER_MM   80.0
#define Y_STEPS_PER_MM   80.0
//
// Z: 8mm lead screw
//   - 1 revolution = 8mm
//   - Steps per mm: 3200 steps / 8mm = 400 steps/mm
//
#define Z_STEPS_PER_MM   400.0

// === DEFAULT FEED RATES (mm/min) ===
#define DEFAULT_FEED_RATE 1000.0
#define DEFAULT_TRAVERSE   200.0

// === FILES / CONSOLE MENU ===
#define GCODE_DIR "./nc_files/"
#define GCODE_EXTENSIONS ".txt,.nc,.gcode,.ngc,.tap"

// === DISPLAY SETTINGS ===
#define OLED_WIDTH  128
#define OLED_HEIGHT 64
#define OLED_I2C_ADDR 0x3C

// === MENU CONFIGURATION ===
#define MENU_SHOW_STATUS       true
#define MENU_SHOW_ORIGIN       true
#define MENU_SHOW_LIMITS       true
#define MENU_SHOW_FILES        true
#define MENU_SHOW_AXES         true
#define MENU_SHOW_FEEDRATE     true
#define MENU_AUTOSCROLL_ENABLE true
#define MENU_AUTOSCROLL_DELAY  2000  // ms

// === G-CODE CONFIGURATION ===
#define G90_ABSOLUTE  1
#define G91_INCREMENTAL 0

// === STATUS ENUMS ===
typedef enum {
    CNC_IDLE,
    CNC_MOVING,
    CNC_HOMING,
    CNC_ALARM,
    CNC_PAUSED
} CncStatus;

// === CONFIGURABLE STRUCTURES ===
typedef struct {
    float x_steps_per_mm;
    float y_steps_per_mm;
    float z_steps_per_mm;
    float x_max_travel;
    float y_max_travel;
    float z_max_travel;
    float default_feed;   // mm/min
} CncConfig;

// Runtime configuration (defined in main.cpp, editable from the console menu)
extern CncConfig cnf;

#endif // _CONFIG_H_


// End of guard header