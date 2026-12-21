#ifndef CONFIG_H
#define CONFIG_H

// === BOARD SETTINGS ===
#define BOARD_NAME   "CNC Controller Pi"
#define HW_VERSION   "2.0"
#define FW_VERSION   "1.1.0"

// === SERIAL SETTINGS ===
#define BAUD_RATE    115200
#define SERIAL_PORT  "/dev/ttyS0"   // ttyAMA0 (RPi 3/4), ttyS0 (RPi 5), -1 = disabled
#define TCP_PORT     2323           // GRBL TCP server port (-1 = disabled)

// === AXIS SETTINGS ===
#define N_AXES       3
#define AXIS_X_NAME  "X"
#define AXIS_Y_NAME  "Y"
#define AXIS_Z_NAME  "Z"

// === DEFAULT FEED RATES (mm/min) ===
#define DEFAULT_FEED_RATE 1000.0
#define DEFAULT_TRAVERSE   200.0

// === FILES / CONSOLE MENU ===
#define GCODE_DIR "./nc_files/"
#define GCODE_EXTENSIONS ".txt,.nc,.gcode,.ngc,.tap"

// === DISPLAY SETTINGS ===
#define DISPLAY_TYPE   "LCD"      // "OLED" or "LCD"
#define OLED_WIDTH     128
#define OLED_HEIGHT    64
#define OLED_I2C_ADDR  0x3C
#define LCD_I2C_ADDR   0x27
#define LCD_ROWS       4
#define LCD_COLS       20

// === MENU CONFIGURATION ===
#define MENU_SHOW_STATUS       true
#define MENU_SHOW_ORIGIN       true
#define MENU_SHOW_LIMITS       true
#define MENU_SHOW_FILES        true
#define MENU_SHOW_AXES         true
#define MENU_SHOW_FEEDRATE     true
#define MENU_AUTOSCROLL_ENABLE true

// === SAFETY SETTINGS ===
#define SAFE_Z_HEIGHT          10.0
#define SAFE_XY_SPEED          1000.0
#define HOME_Z_SPEED           5.0
#define HOMING_FEED_RATE       20.0

// === LIMIT SWITCH SETTINGS ===
#define X_MIN_ENDSTOP          1
#define Y_MIN_ENDSTOP          2
#define Z_MIN_ENDSTOP          3
#define X_MAX_ENDSTOP          4
#define Y_MAX_ENDSTOP          5
#define Z_MAX_ENDSTOP          6

// === CONFIGURATION (do not change unless you know what you're doing) ===
#define CONFIG_SECTION_START   "// === CONFIGURATION SETTINGS ==="
#define CONFIG_SECTION_END     "// === END CONFIGURATION ==="

#endif // CONFIG_H