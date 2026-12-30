#ifndef _CONFIG_H_
#define _CONFIG_H_

#include <stdbool.h>

// === PLATFORM SELECTION ===
// Define the target platform. Options: RPI or BBC.
// If undefined, defaults to RPI (backward compatible).
#ifndef GPIO_PLATFORM
#define GPIO_PLATFORM GPIO_PLATFORM_RPI
#endif

#if GPIO_PLATFORM == GPIO_PLATFORM_RPI
    // === Raspberry Pi Platform ===
    // Original RPi pin definitions and GPIO HAL (uses /dev/gpiochip with pinctrl-bcm*)
    
    // === PIN ASSIGNMENTS ===
    // Stepper motor drivers
    #define STEP_PIN_X    8   // GPIO8  
    #define DIR_PIN_X     25  // GPIO25
    #define EN_PIN_X      22  // GPIO22
    
    // Limit switches
    #define LIMIT_X_MIN   4   // GPIO4   - X init limit
    #define LIMIT_X_MAX   17  // GPIO17  - X end limit (changed from 27 to avoid UART conflict)
    
    // Default Y axis pins
    #define STEP_PIN_Y    13  // GPIO13 - PUL+ Y axis
    #define DIR_PIN_Y     6   // GPIO6  - DIR+ Y axis
    #define EN_PIN_Y      5   // GPIO5  - EN+ Y axis
    #define LIMIT_Y_MIN   23  // GPIO23 - Y init limit
    #define LIMIT_Y_MAX   24  // GPIO24 - Y end limit
    
    // Z axis pins (valid GPIO 0-27). GPIO28-32 do NOT exist on the 40-pin header.
    #define STEP_PIN_Z    21  // GPIO21 - PUL+ Z axis
    #define DIR_PIN_Z     26  // GPIO26 - DIR+ Z axis
    #define EN_PIN_Z      19  // GPIO19 - EN+ Z axis
    #define LIMIT_Z_MIN   16  // GPIO16 - Z init limit
    #define LIMIT_Z_MAX   20  // GPIO20 - Z end limit
    
    // Spindle and coolant outputs default pins (level configurable in cnc.conf)
    // No usar GPIO14 (TXD) ni GPIO15 (RXD): son el UART ttyAMA0 de ncSender.
    #define SPINDLE_PIN   17  // GPIO17 (pin 11) - Rele/SSR del husillo (M3/M4/M5)
    #define COOLANT_PIN   12  // GPIO12 (pin 32) - Rele/SSR del refrigerante (M7/M8/M9)
    
    // Beep/buzzer de avisos del menu (activo en alto por defecto)
    #define BEEP_PIN      0   // GPIO0 - Buzzer del menu
    
    // Encoder rotary (GPIO1 selecciona/entra, GPIO2=A, GPIO3=B / I2C desactivado)
    // Define los pines del encoder
    #define ENCODER_A_PIN   2  // GPIO2 - Canal A del encoder
    #define ENCODER_B_PIN   3  // GPIO3 - Canal B del encoder
    #define ENCODER_SW_PIN  1  // GPIO1 - Botón selector/Enter del encoder
    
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
    #
    #define X_STEPS_PER_MM   80.0
    #define Y_STEPS_PER_MM   80.0
    //
    // Z: 8mm lead screw
    //   - 1 revolution = 8mm
    //   - Steps per mm: 3200 steps / 8mm = 400 steps/mm
    #
    #define Z_STEPS_PER_MM   400.0
    
    // === DEFAULT FEED RATES (mm/min) ===
    #define DEFAULT_FEED_RATE 1000.0
    #define DEFAULT_TRAVERSE   200.0
    
    // === FILES / CONSOLE MENU ===
    #define GCODE_DIR "./nc_files/"
    #define GCODE_EXTENSIONS ".txt,.nc,.gcode,.ngc,.tap"
    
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
    
    // === RUNTIME CONFIGURATION (valores por defecto en config.cpp; se pueden
    //     sobrescribir sin recompilar con cnc.conf, clave = valor) ===
    typedef struct {
        float x_steps_per_mm;
        float y_steps_per_mm;
        float z_steps_per_mm;
        float x_max_travel;
        float y_max_travel;
        float z_max_travel;
        float default_feed;       // mm/min
        float arc_tolerance;      // mm (tolerancia de interpolacion de arcos)
        float start_speed;        // mm/min velocidad de arranque/parada (rampa)
        float x_accel;            // mm/s^2 aceleracion X
        float y_accel;            // mm/s^2 aceleracion Y
        float z_accel;            // mm/s^2 aceleracion Z
    
        // Seguridad / movimiento
        bool soft_limits;         // rechazar movimientos fuera de recorrido
        bool require_homing;      // exigir HOME antes de ejecutar archivos
        bool auto_home_on_start;  // homing automatico al arrancar
        bool zero_after_home;     // fijar origen de trabajo tras el homing
        bool limit_active_low;    // true: NO (activo en bajo); false: NC (activo en alto)
        // Polaridad por final de carrera: 1 = NO (activo en bajo),
        // 0 = NC (activo en alto), -1 = usar limit_active_low
        int  x_min_active_low;
        int  x_max_active_low;
        int  y_min_active_low;
        int  y_max_active_low;
        int  z_min_active_low;
        int  z_max_active_low;
    
        // Polaridad / sentido por eje (0=X, 1=Y, 2=Z)
        bool x_invert_dir;
        bool y_invert_dir;
        bool z_invert_dir;
        int  x_en_level;          // nivel GPIO que HABILITA el driver (0/1)
        int  y_en_level;
        int  z_en_level;
        int  x_home_dir;          // -1 = hacia MIN, +1 = hacia MAX
        int  y_home_dir;
        int  z_home_dir;
        float x_pulloff;          // mm de separacion del switch tras homing
        float y_pulloff;
        float z_pulloff;
    
        // Sonda (G38.2/G38.3). probe_pin = -1: sonda deshabilitada
        int  probe_pin;
        bool probe_active_low;    // true: sonda a GND con pull-up (activo en bajo)
        int  probe_timeout_ms;    // timeout maximo por palpado (0 = sin timeout)
    
        // Husillo / refrigerante (-1 = sin salida)
        int  spindle_pin;
        int  coolant_pin;
        int  spindle_level;       // nivel GPIO que ENCIENDE (0/1)
        int  coolant_level;
    
        // Beep / buzzer de avisos del menu (-1 = sin beep)
        int  beep_pin;
        int  beep_level;          // nivel GPIO que ACTIVA el beep (0/1)
    
        // Paro de emergencia (-1 = sin entrada)
        int  estop_pin;
        bool estop_active_low;
    
        // Archivos
        char gcode_dir[128];
    
        // Puerto serie para compatibilidad ncSender
        // Ejemplos: "ttyAMA0", "ttyS0", "-1" para deshabilitado
        char serial_port[32];
    
        // Servidor GRBL TCP para ncSender (-1 o 0 = deshabilitado)
        int  tcp_port;
    } CncConfig;
    
    // Runtime configuration (defined in main.cpp, editable from the console menu)
    extern CncConfig cnf;
    
    // Funciones de configuracion (config.cpp)
    void config_set_defaults(CncConfig* c);
    bool config_load(const char* path, CncConfig* c);
    bool config_save(const char* path, const CncConfig* c);
    // Revisa consistencia de la configuracion (pines 0-27, recorridos > 0,
    // pasos/mm > 0, pines duplicados). Imprime avisos. Devuelve true si es valida.
    bool config_validate(const CncConfig* c);
    
#elif GPIO_PLATFORM == GPIO_PLATFORM_BBC
    // === BeagleBone Black Platform ===
    // Pin mappings for BeagleBone Black P8/P9 headers.
    // GPIO offsets 0-45 correspond to specific header pins.
    // See: gpio_hal_bb.cpp for the GPIO HAL implementation.
    
    // === PIN ASSIGNMENTS (BeagleBone Black GPIO offsets) ===
    // Note: BBB GPIO numbers are different from RPi.
    // The following are the default GPIO offsets used:
    // 
    // Stepper X: GPIO8  (P9_10 or P8_depending on mux)
    // Stepper Y: GPIO13 
    // Stepper Z: GPIO21
    // etc.
    // 
    // The actual pin muxing must be configured via Device Tree or capemgr.
    // For default operation, the GPIO sysfs interface is used.
    
    // === DEFAULT BBB PIN OFFSETS (may be overridden in cnc.conf) ===
    // These are the GPIO offsets, not header pin numbers.
    // 
    // X axis stepper
    #define STEP_PIN_X    8
    #define DIR_PIN_X     25
    #define EN_PIN_X      22
    
    // Limit switches (min/max per axis)
    #define LIMIT_X_MIN   4   // GPIO4
    #define LIMIT_X_MAX   17  // GPIO17 (avoid UART14/15 conflict)
    
    // Y axis
    #define STEP_PIN_Y    13
    #define DIR_PIN_Y     6
    #define EN_PIN_Y      5
    #define LIMIT_Y_MIN   23
    #define LIMIT_Y_MAX   24
    
    // Z axis
    #define STEP_PIN_Z    21
    #define DIR_PIN_Z     26
    #define EN_PIN_Z      19
    #define LIMIT_Z_MIN   16
    #define LIMIT_Z_MAX   20
    
    // Spindle and coolant
    #define SPINDLE_PIN   17
    #define COOLANT_PIN   12
    
    // Beep/buzzer
    #define BEEP_PIN      0
    
    // Encoder
    #define ENCODER_A_PIN   2   // GPIO2 - Channel A
    #define ENCODER_B_PIN   3   // GPIO3 - Channel B
    #define ENCODER_SW_PIN  1   // GPIO1 - Button/Enter
    
    // === TRAVEL LIMITS (mm) ===
    #define X_MAX_TRAVEL  200.0
    #define Y_MAX_TRAVEL  200.0
    #define Z_MAX_TRAVEL  250.0
    
    // === STEPS PER MM CALCULATIONS ===
    // Same motor calculations as RPi (GT2 belt/lead screw):
    #define X_STEPS_PER_MM   80.0
    #define Y_STEPS_PER_MM   80.0
    #define Z_STEPS_PER_MM   400.0
    
    // === DEFAULT FEED RATES (mm/min) ===
    #define DEFAULT_FEED_RATE 1000.0
    #define DEFAULT_TRAVERSE   200.0
    
    // === FILES / CONSOLE MENU ===
    #define GCODE_DIR "./nc_files/"
    #define GCODE_EXTENSIONS ".txt,.nc,.gcode,.ngc,.tap"
    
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
    
    // === RUNTIME CONFIGURATION ===
    typedef struct {
        float x_steps_per_mm;
        float y_steps_per_mm;
        float z_steps_per_mm;
        float x_max_travel;
        float y_max_travel;
        float z_max_travel;
        float default_feed;       // mm/min
        float arc_tolerance;      // mm (tolerancia de interpolacion de arcos)
        float start_speed;        // mm/min velocidad de arranque/parada (rampa)
        float x_accel;            // mm/s^2 aceleracion X
        float y_accel;            // mm/s^2 aceleracion Y
        float z_accel;            // mm/s^2 aceleracion Z
    
        // Seguridad / movimiento
        bool soft_limits;         // rechazar movimientos fuera de recorrido
        bool require_homing;      // exigir HOME antes de ejecutar archivos
        bool auto_home_on_start;  // homing automatico al arrancar
        bool zero_after_home;     // fijar origen de trabajo tras el homing
        bool limit_active_low;    // true: NO (activo en bajo); false: NC (activo en alto)
        int  x_min_active_low;
        int  x_max_active_low;
        int  y_min_active_low;
        int  y_max_active_low;
        int  z_min_active_low;
        int  z_max_active_low;
    
        // Polaridad / sentido por eje (0=X, 1=Y, 2=Z)
        bool x_invert_dir;
        bool y_invert_dir;
        bool z_invert_dir;
        int  x_en_level;          // nivel GPIO que HABILITA el driver (0/1)
        int  y_en_level;
        int  z_en_level;
        int  x_home_dir;          // -1 = hacia MIN, +1 = hacia MAX
        int  y_home_dir;
        int  z_home_dir;
        float x_pulloff;          // mm de separacion del switch tras homing
        float y_pulloff;
        float z_pulloff;
    
        // Sonda (G38.2/G38.3). probe_pin = -1: sonda deshabilitada
        int  probe_pin;
        bool probe_active_low;    // true: sonda a GND con pull-up (activo en bajo)
        int  probe_timeout_ms;    // timeout maximo por palpado (0 = sin timeout)
    
        // Husillo / refrigerante (-1 = sin salida)
        int  spindle_pin;
        int  coolant_pin;
        int  spindle_level;       // nivel GPIO que ENCIENDE (0/1)
        int  coolant_level;
    
        // Beep / buzzer de avisos del menu (-1 = sin beep)
        int  beep_pin;
        int  beep_level;          // nivel GPIO que ACTIVA el beep (0/1)
    
        // Paro de emergencia (-1 = sin entrada)
        int  estop_pin;
        bool estop_active_low;
    
        // Archivos
        char gcode_dir[128];
    
        // Puerto serie para compatibilidad ncSender
        // Ejemplos: "ttyAMA0", "ttyS0", "-1" para deshabilitado
        // On BBB, typical serial port is ttyO0 (UART0) or ttyO1 (UART1)
        char serial_port[32];
    
        // Servidor GRBL TCP para ncSender (-1 o 0 = deshabilitado)
        int  tcp_port;
    } CncConfig;
    
    // Runtime configuration (defined in main.cpp, editable from the console menu)
    extern CncConfig cnf;
    
    // Funciones de configuracion (config_bbc.cpp - implementacion BBB)
    void config_set_defaults(CncConfig* c);
    bool config_load(const char* path, CncConfig* c);
    bool config_save(const char* path, const CncConfig* c);
    bool config_validate(const CncConfig* c);
    
#else
    #error "GPIO_PLATFORM must be defined as GPIO_PLATFORM_RPI or GPIO_PLATFORM_BBC"
#endif

#endif // _CONFIG_H_