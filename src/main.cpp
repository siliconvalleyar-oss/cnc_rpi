#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <signal.h>
#include <pthread.h>

// GPIO HAL header (replaces bcm2835)
#include "gpio_hal.h"

// Project headers
#include "config.h"
#include "stepper.h"
#include "cnc_limits.h"
#include "oled_driver.h"
#include "gcode.h"
#include "menu.h"

// Global instances
OledDriver oled;

// System state enumeration
typedef enum {
    SYS_IDLE,
    SYS_RUN,
    SYS_HOLD,
    SYS_HOMING,
    SYS_ALARM
} SystemState;

// Global system state
static volatile SystemState g_system_state = SYS_IDLE;

// Flag for clean shutdown
static volatile bool g_running = true;

// Auto-home on start configuration
static bool g_auto_home_on_start = true;

// Global configuration (declared extern in config.h, editable from the menu)
CncConfig cnf = {
    X_STEPS_PER_MM, Y_STEPS_PER_MM, Z_STEPS_PER_MM,
    X_MAX_TRAVEL, Y_MAX_TRAVEL, Z_MAX_TRAVEL,
    DEFAULT_FEED_RATE
};

// Current positions
static CncPosition g_mpos = {0, 0, 0};  // Machine position (absolute)
static CncPosition g_wpos = {0, 0, 0};  // Work position (with offset)

// Signal handler for clean shutdown
static void handle_signal(int sig) {
    printf("Signal %d received, shutting down...\n", sig);
    g_running = false;

    // Safe shutdown sequence
    stepper_set_enable(false);     // Disable steppers
    oled.clear();                // Clear OLED
    oled.update();               // Update display
    gpio_hal_close();            // Close GPIO

    // Exit main loop
    if (menu_is_running()) {
        menu_set_running(false);
    }
    exit(0);
}

// Initialize all hardware subsystems
// Order: GPIO -> OLED -> Stepper -> Limits -> G-code -> Menu
static void app_init_hardware(void) {
    // Initialize GPIO HAL (using libgpiod / /dev/mem, no bcm2835)
    printf("Initializing GPIO HAL...\n");
    if (!gpio_hal_init()) {
        printf("Error: GPIO HAL initialization failed\n");
        // Continue with limited functionality
    } else {
        printf("GPIO HAL initialized\n");
    }

    // Initialize OLED display (I2C via /dev/i2c-1)
    printf("Initializing OLED display...\n");
    oled = OledDriver();  // Default constructor
    if (oled.init()) {
        printf("OLED display initialized\n");
        oled.clear();
        oled.print("CNC Controller", 0, 0);
        oled.print("Initializing...", 0, 16);
        oled.update();
        gpio_hal_delay_ms(1000);
    } else {
        printf("Warning: OLED display initialization failed\n");
        // Continue without OLED, errors will print to console
    }

    // Initialize stepper motors
    printf("Initializing stepper motors...\n");
    stepper_init();
    printf("Stepper motors initialized\n");

    // Initialize limit switches
    printf("Initializing limit switches...\n");
    limits_init();
    printf("Limit switches initialized\n");

    // Initialize G-code parser
    printf("Initializing G-code parser...\n");
    gcode_parser_init();
    printf("G-code parser initialized\n");

    // Set initial position
    gcode_parser_set_position(0, 0, 0);

    // Set machine zero after init
    g_mpos.x = 0;
    g_mpos.y = 0;
    g_mpos.z = 0;
    g_wpos.x = 0;
    g_wpos.y = 0;
    g_wpos.z = 0;
}

// Refresca el OLED con la posicion actual de los 3 ejes.
// Se usa desde main y desde el menu de consola.
void app_refresh_display(void) {
    CncPosition p = stepper_get_position();
    char line[24];

    oled.clear();
    oled.print_row("CNC Controller", 0);

    snprintf(line, sizeof(line), "X: %9.2f mm", p.x);
    oled.print_row(line, 1);
    snprintf(line, sizeof(line), "Y: %9.2f mm", p.y);
    oled.print_row(line, 2);
    snprintf(line, sizeof(line), "Z: %9.2f mm", p.z);
    oled.print_row(line, 3);

    oled.print_row("----------------", 4);

    snprintf(line, sizeof(line), "Feed: %d%%", stepper_get_feed_override());
    oled.print_row(line, 5);

    snprintf(line, sizeof(line), "Status: %s", stepper_any_moving() ? "MOVING" : "IDLE");
    oled.print_row(line, 6);

    oled.print_row("Console: menu", 7);
    oled.update();
}


// Show startup screen on OLED
static void app_show_startup_screen(void) {
    oled.clear();
    oled.print("CNC Controller", 0, 0);
    oled.print("Version: 1.0.1", 0, 16);
    oled.print("Initializing HW...", 0, 32);
    oled.update();
}

// Handle auto-homing at startup
static void app_auto_home_start(void) {
    if (!g_auto_home_on_start) {
        printf("Auto-home disabled by config\n");
        return;
    }

    printf("Auto-homing axes on startup...\n");

    // Show homing status on OLED
    oled.clear();
    oled.print("Auto-homing...", 0, 20);
    oled.update();

    // Homing de los ejes (Z, X, Y segun cnc_limits)
    limits_home_all();

    // Origen de maquina y de trabajo en cero
    stepper_set_position(0, 0, 0);
    gcode_parser_set_position(0, 0, 0);
    g_mpos.x = 0; g_mpos.y = 0; g_mpos.z = 0;
    g_wpos.x = 0; g_wpos.y = 0; g_wpos.z = 0;

    printf("Auto-homing complete\n");

    app_refresh_display();
    gpio_hal_delay_ms(300);
}

// Parse command line arguments
static bool app_parse_args(int argc, char* argv[]) {
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) {
            printf("CNC Controller Version: %s\n", VERSION);
            return false;  // Exit after version
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("CNC Controller help\n");
            printf("Usage: ./bin/App [options]\n");
            printf("Options:\n");
            printf("  --version    Show version and exit\n");
            printf("  --help       Show this help\n");
            printf("  --no-home    Skip auto-homing on startup\n");
            return false;
        } else if (strcmp(argv[i], "--no-home") == 0) {
            g_auto_home_on_start = false;
        }
    }
    return true;
}

// Main entry point
int main(int argc, char* argv[]) {
    // Parse command line arguments
    if (!app_parse_args(argc, argv)) {
        return 0;
    }

    // Register signal handlers for clean shutdown
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    // Print version and build info
    printf("=== CNC Controller for Raspberry Pi ===\n");
    printf("Version: %s\n", VERSION);
    printf("Build: " __DATE__ " " __TIME__ "\n\n");  // OK here, not in string

    // Initialize all hardware subsystems
    app_init_hardware();

    // Show startup screen
    app_show_startup_screen();

    // Auto-home all axes on startup (respecting config)
    app_auto_home_start();

    // Initialize menu system and show initial axis positions
    printf("Initializing menu system...\n");
    menu_init();
    app_refresh_display();

    // Main loop: menu de consola
    printf("Starting console menu...\n");
    menu_run();

    // Cleanup on exit (una sola vez)
    printf("Cleaning up...\n");
    stepper_cleanup();           // Disable steppers and release bcm2835
    oled.clear();                // Clear OLED
    oled.update();               // Update display
    gpio_hal_close();            // Close GPIO subsystem

    printf("CNC Controller terminated\n");
    return 0;
}