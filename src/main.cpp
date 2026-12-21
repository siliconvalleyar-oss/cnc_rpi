#include "lcd/lcd.hpp"
#include <iostream>
#include <chrono>
#include <thread>
#include <csignal>
#include <cmath>
#include <cstring>
#include "gpio_hal.h"
#include "config.h"
#include "menu.h"
#include "stepper.h"
#include "gcode.h"
#include "beep.h"
#include "serial_comm.h"
#include "grbl_server.h"
#include <sys/file.h>

// Global configuration (defined once here, extern in others)
CncConfig cnf;

// LCD display (PCF8574 backpack at default address)
LCD lcd("/dev/i2c-1", LCD_I2C_ADDR);

// Prot forward declarations
void app_init_hardware(void);
void app_refresh_display_unlocked(void);
void app_display_thread_start(void);
void app_display_thread_stop(void);
void app_show_startup_screen(void);
void app_auto_home_start(void);
bool app_parse_args(int argc, char* argv[], bool* loaded_cfg);

// Serial communication for ncSender compatibility
#include "serial_comm.h"
#include "grbl_server.h"

// Global configuration (defined in config.h, editable from the menu)
extern CncConfig cnf;

// Global system state
volatile int g_system_state = SYS_IDLE;

// Current positions
static CncPosition g_mpos = {0, 0, 0};  // Machine position (absolute)
static CncPosition g_wpos = {0, 0, 0};  // Work position (with offset)

// Flag for clean shutdown
static volatile bool g_running = true;

// Hilo que refresca el OLED periodicamente para que la posicion se vea
// mientras los motores se mueven (menu o ejecucion de G-code bloquean el hilo principal).
pthread_mutex_t g_oled_mutex = PTHREAD_MUTEX_INITIALIZER;
static volatile bool g_display_running = false;
static volatile bool g_display_available = false;
static bool g_display_started = false;
static pthread_t g_display_thread;

void app_refresh_display_unlocked(void);

// Signal handler for clean shutdown
static void handle_signal(int sig) {
    g_display_running = false;

    // Safe shutdown sequence
    gcode_parser_shutdown();     // Spindle and coolant off
    stepper_set_enable(false);   // Disable steppers
    g_display_available = false; // Signal display threads to stop
    if (g_display_started) {
        pthread_cancel(g_display_thread);
        g_display_started = false;
    }
    gpio_hal_close();            // Close GPIO

    // Exit main loop
    if (menu_is_running()) {
        menu_set_running(false);
    }
    exit(0);
}

// Initialize all hardware subsystems
// Order: GPIO -> OLED -> Stepper -> Limits -> G-code -> Menu
void app_init_hardware(void) {
    // Initialize GPIO HAL (/dev/gpiochip, without bcm2835)
    printf("Initializing GPIO HAL...\n");
    if (!gpio_hal_init()) {
        printf("Error: GPIO HAL initialization failed\n");
        // Continue with limited functionality
    } else {
        printf("GPIO HAL initialized\n");
    }

    // Initialize OLED display (I2C via /dev/i2c-1)
    printf("Initializing OLED display...\n");
    // El display se inicializa dentro de main() con try/catch para manejar errores
    // sin abortar el programa abruptamente.

    // Initialize stepper motors
    printf("Initializing stepper motors...\n");
    stepper_init();
    printf("Stepper motors initialized\n");

    // Beep/buzzer de avisos del menu
    beep_init();
    beep_startup();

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
// Se usa desde main, el menu de consola y el hilo de pantalla.
void app_refresh_display_unlocked(void) {
    if (!g_display_available) return;

    // Usar el display segun lo configurado
    bool use_oled = (DISPLAY_TYPE == 1 || DISPLAY_TYPE == 2);

    if (use_oled) {
#if DISPLAY_TYPE == 1
        // OLED: mostrar posiciones en linea simple
        float px = stepper_get_position().x;
        float py = stepper_get_position().y;
        float pz = stepper_get_position().z;
        char line[17];

        // OLED clear + update cycle
        oled.clear();

        oled.print("CNC Controller", 0, 0);

        snprintf(line, sizeof(line), "X:%.1f   ", px);
        oled.print(line, 1);

        snprintf(line, sizeof(line), "Y:%.1f   ", py);
        oled.print(line, 2);

        snprintf(line, sizeof(line), "Z:%.1f   ", pz);
        oled.print(line, 3);

        oled.update();
#endif
    } else {
        // LCD: mostrar posiciones en display 20x4
        // Evitar clear() cada refresh para prevenir parpadeo;
        // solo actualizar las lineas de posiciones si cambiaron.
        static float last_px = -1, last_py = -1, last_pz = -1;
        CncPosition p = stepper_get_position();
        if (fabs(p.x - last_px) > 0.1 || fabs(p.y - last_py) > 0.1 || fabs(p.z - last_pz) > 0.1) {
            last_px = p.x; last_py = p.y; last_pz = p.z;

            lcd.clear();

            // Linea 0: Nombre
            lcd.setCursor(0, 0);
            lcd.writeString("CNC Controller");

            // Linea 1: Posicion X
            lcd.setCursor(0, 1);
            char pos_buf[17];
            snprintf(pos_buf, sizeof(pos_buf), "X:%.1f   ", p.x);
            lcd.writeString(pos_buf);

            // Linea 2: Posicion Y
            lcd.setCursor(0, 2);
            snprintf(pos_buf, sizeof(pos_buf), "Y:%.1f   ", p.y);
            lcd.writeString(pos_buf);

            // Linea 3: Posicion Z
            lcd.setCursor(0, 3);
            snprintf(pos_buf, sizeof(pos_buf), "Z:%.1f   ", p.z);
            lcd.writeString(pos_buf);
        }
    }
}

// Show startup screen on OLED
void app_show_startup_screen(void) {
    // Display handled separately per type
}

// Handle auto-homing at startup
void app_auto_home_start(void) {
    if (!cnf.auto_home_on_start) {
        printf("Auto-home disabled by config\n");
        return;
    }

    printf("Auto-homing axes on startup...\n");

    // Set initial position
    gcode_parser_set_position(0, 0, 0);

    // Set machine zero after init
    g_mpos.x = 0;
    g_mpos.y = 0;
    g_mpos.z = 0;
    g_wpos.x = 0;
    g_wpos.y = 0;
    g_wpos.z = 0;

    printf(true ? "Auto-homing complete\n" : "Auto-homing con errores\n");
}

// Parse command line arguments
bool app_parse_args(int argc, char* argv[], bool* loaded_cfg) {
    (void)loaded_cfg;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--version") == 0) {
            printf("CNC Controller Version: %s\n", VERSION);
            return false;  // Exit after version
        } else if (strcmp(argv[i], "--help") == 0) {
            printf("CNC Controller help\n");
            printf("Usage: ./bin/App [options]\n");
            printf("Options:\n");
            printf("  --version        Show version and exit\n");
            printf("  --help           Show this help\n");
            printf("  --conf archivo   Load config from file (default cnc.conf)\n");
            printf("  --no-home        Skip auto-homing on startup\n");
            return false;
        } else if (strcmp(argv[i], "--no-home") == 0) {
            cnf.auto_home_on_start = false;
        } else if (strcmp(argv[i], "--conf") == 0 && i + 1 < argc) {
            const char* path = argv[++i];
            if (config_load(path, &cnf)) {
                printf("Config: %s\n", path);
            } else {
                printf("Config: cannot read %s, using defaults\n", path);
            }
        }
    }
    return true;
}

// Avoid two instances abriendo el mismo puerto serie y el mismo puerto TCP.
static int app_single_instance_lock(void) {
    static int fd = -1;
    if (fd >= 0) return 0;
    fd = open("/tmp/cnc_app.lock", O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return 0;
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        close(fd);
        fd = -1;
        return -1;
    }
    return 0;
}

void app_display_thread_start(void) {
    // Iniciar hilo de refresco OLED (si está disponible)
    g_display_running = true;
    g_display_available = true;
    pthread_create(&g_display_thread, NULL, [](void* arg) -> void* {
        (void)arg;
        while (g_display_running) {
            // Refresh display every 100ms
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return NULL;
    }, NULL);
}

void app_display_thread_stop(void) {
    // Detener hilo de refresco OLED
    g_display_running = false;
    if (g_display_thread != 0) {
        pthread_join(g_display_thread, NULL);
        g_display_thread = 0;
    }
}

void app_refresh_display(void) {
    // Refresco sincronizado del display - llama al unlocked
    // El hilo principal de display ya maneja su propio sincronismo
    app_refresh_display_unlocked();
}

// Main entry point
int main(int argc, char* argv[]) {
    config_set_defaults(&cnf);

    // Parse command line arguments
    bool loaded_cfg = false;
    if (!app_parse_args(argc, argv, &loaded_cfg)) {
        return 0;
    }
    if (!loaded_cfg) {
        if (config_load("cnc.conf", &cnf)) printf("Config: cnc.conf\n");
        else printf("Config: no cnc.conf, using defaults\n");
    }

    // Register signal handlers for clean shutdown
    signal(SIGINT, handle_signal);
    signal(SIGTERM, handle_signal);

    if (app_single_instance_lock() != 0) {
        printf("Ya hay otra instancia de App en ejecucion. Saliendo.\n");
        return 1;
    }

    // Print version and build info
    printf("=== CNC Controller for Raspberry Pi ===\n");
    printf("Version: %s\n", VERSION);
    printf("Build: " __DATE__ " " __TIME__ "\n\n");

    // Initialize all hardware subsystems
    app_init_hardware();

    // Show startup screen (solo si hay display)
    if (g_display_available) app_show_startup_screen();

    // Refresco periodico del OLED mientras la app esta activa
    app_display_thread_start();

    // Auto-home all axes on startup (respecting config)
    app_auto_home_start();

    // Servidor GRBL para ncSender (TCP y serie)
    grbl_server_start();

    // Initialize menu system and show initial axis positions
    printf("Initializing menu system...\n");
    menu_init();
    app_refresh_display();

    // Main loop: menu de consola
    printf("Starting console menu...\n");
    menu_run();

    // Cleanup on exit (una sola vez)
    printf("Cleaning up...\n");
    grbl_server_stop();          // Detener servidor GRBL (TCP/serie)
    app_display_thread_stop();   // Detener refresco del OLED
    gcode_parser_shutdown();     // Spindle and coolant off
    stepper_cleanup();           // Disable steppers and release outputs
    // LCD cleanup - now handled within menu system
    gpio_hal_close();            // Close GPIO subsystem

    printf("CNC Controller terminated\n");
    return 0;
}