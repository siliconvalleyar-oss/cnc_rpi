#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <bcm2835.h>

#include "config.h"
#include "stepper.h"
#include "limits.h"
#include "oled_driver.h"
#include "gcode.h"
#include "menu.h"

// Define the configuration (must be exactly one translation unit)
const CncConfig cnf = {
    X_STEPS_PER_MM,   // x_steps_per_mm
    Y_STEPS_PER_MM,   // y_steps_per_mm
    Z_STEPS_PER_MM,   // z_steps_per_mm
    X_MAX_TRAVEL,     // x_max_travel
    Y_MAX_TRAVEL,     // y_max_travel
    Z_MAX_TRAVEL      // z_max_travel
};

// Global instances
static OledDriver* g_oled = nullptr;
static bool g_running = false;

// Menu configuration flags (configurable from config.h)
bool g_menu_show_status       = MENU_SHOW_STATUS;
bool g_menu_show_origin       = MENU_SHOW_ORIGIN;
bool g_menu_show_limits       = MENU_SHOW_LIMITS;
bool g_menu_show_files        = MENU_SHOW_FILES;
bool g_menu_show_axes         = MENU_SHOW_AXES;
bool g_menu_show_feedrate     = MENU_SHOW_FEEDRATE;
bool g_menu_autoscroll_enable = MENU_AUTOSCROLL_ENABLE;
int   g_menu_autoscroll_delay = MENU_AUTOSCROLL_DELAY;

// OLED driver instance (accessible from other modules)
OledDriver oled;

// Forward declarations
void app_init_hardware(void);
void app_process_main_loop(void);
void app_cleanup(void);

// Main entry point
int main(int argc, char* argv[]) {
    printf("=== CNC Controller for Raspberry Pi ===\n");
    printf("Version: %s\n", VERSION);
    printf("Compiled: __DATE__ __TIME__\n\n");
    
    // Initialize BCM2835
    if (!bcm2835_init()) {
        printf("Error: BCM2835 initialization failed\n");
        printf("Run with sudo: sudo %s\n", argv[0]);
        return 1;
    }
    
    printf("BCM2835 initialized\n");
    
    // Initialize hardware
    app_init_hardware();
    
    // Initialize menu system
    menu_init();
    
    // Show startup screen
    oled.clear();
    oled.print("CNC Controller", 0, 0);
    oled.print("Initializing...", 0, 16);
    oled.update();
    bcm2835_delay(1000);
    
    // Auto-home all axes on startup
    printf("Auto-homing axes on startup...\n");
    limits_home_all();
    oled.show_cnc_status(0);  // IDLE
    bcm2835_delay(1000);
    
    // Set origin at current position (after homing)
    printf("Setting origin...\n");
    gcode_parser_set_position(0, 0, 0);
    oled.clear();
    oled.print("Origin set at 0,0,0", 0, 20);
    oled.update();
    bcm2835_delay(1000);
    
    // Main menu loop
    menu_run();
    
    // Cleanup
    app_cleanup();
    
    printf("CNC Controller terminated\n");
    bcm2835_close();
    
    return 0;
}

// Initialize all hardware subsystems
void app_init_hardware(void) {
    // Initialize stepper motors
    stepper_init();
    printf("Stepper motors initialized\n");
    
    // Initialize limit switches
    limits_init();
    printf("Limit switches initialized\n");
    
    // Initialize OLED display
    g_oled = new OledDriver();
    if (g_oled && g_oled->init()) {
        printf("OLED display initialized\n");
    } else {
        printf("Warning: OLED display initialization failed\n");
        delete g_oled;
        g_oled = nullptr;
    }
    
    // Initialize G-code parser
    gcode_parser_init();
    printf("G-code parser initialized\n");
    
    // Set initial position
    gcode_parser_set_position(0, 0, 0);
}

// Main application loop
void app_process_main_loop(void) {
    // Main loop - handle real-time operations
    // In this implementation, the menu system is the primary loop
    // Real-time stepping would go here
}

// Cleanup on exit
void app_cleanup(void) {
    if (g_oled) {
        delete g_oled;
        g_oled = nullptr;
    }
    
    // Disable steppers
    stepper_set_enable(false);
    
    // Clear OLED
    if (g_oled) {
        g_oled->clear();
        g_oled->update();
    }
    
    printf("Application cleaned up\n");
}