#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <signal.h>
#include <pthread.h>
#include <fcntl.h>
#include <sys/file.h>

// GPIO HAL header (GPIO por /dev/gpiochip, sin bcm2835)
#include "gpio_hal.h"

// Project headers
#include "config.h"
#include "stepper.h"
#include "cnc_limits.h"
#include "oled_driver.h"
#include "beep.h"
#include "gcode.h"
#include "menu.h"

// Serial communication for ncSender compatibility
#include "serial_comm.h"
#include "grbl_server.h"

// Global instances
OledDriver oled;
SerialComm serial;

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

// Global configuration (declared extern in config.h, editable from the menu)
CncConfig cnf;

// Current positions
static CncPosition g_mpos = {0, 0, 0};  // Machine position (absolute)
static CncPosition g_wpos = {0, 0, 0};  // Work position (with offset)

// Hilo que refresca el OLED periodicamente para que la posicion se vea
// mientras los motores se mueven (menu o ejecucion de G-code bloquean el hilo principal).
static pthread_mutex_t g_oled_mutex = PTHREAD_MUTEX_INITIALIZER;
static volatile bool g_display_running = false;
static volatile bool g_display_available = false;
static bool g_display_started = false;
static pthread_t g_display_thread;
static void app_refresh_display_unlocked(void);

// Signal handler: solo marca banderas seguras en senal (sin I/O ni exit).
// La limpieza real se hace en main() al salir del menu.
static void handle_signal(int sig) {
    (void)sig;
    g_running = false;
    gcode_request_stop();        // Detiene movimiento y archivo en curso
    stepper_request_stop();
    menu_set_running(false);     // Sale del bucle del menu
}

// Initialize all hardware subsystems
// Order: GPIO -> OLED -> Stepper -> Limits -> G-code -> Menu
static bool app_init_hardware(void) {
    // Initialize GPIO HAL (/dev/gpiochip via uAPI v2, no bcm2835)
    printf("Initializing GPIO HAL...\n");
    if (!gpio_hal_init()) {
        printf("Error: GPIO HAL initialization failed\n");
        // Sin GPIO no hay control de motores ni finales: no continuar.
        return false;
    } else {
        printf("GPIO HAL initialized\n");
    }

    // El servidor GRBL (TCP 2323 y serie) se inicia en main() cuando el
    // resto de subsistemas ya estan listos.

    // Initialize OLED display (I2C via /dev/i2c-1)
    printf("Initializing OLED display...\n");
    oled = OledDriver();  // Default constructor
    if (oled.init()) {
        g_display_available = true;
        printf("OLED display initialized\n");
        oled.clear();
        oled.print("CNC Controller", 0, 0);
        oled.print("Initializing...", 0, 16);
        oled.update();
        gpio_hal_delay_ms(1000);
    } else {
        g_display_available = false;
        printf("Warning: OLED display not detected, continuing in console-only mode\n");
    }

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
    return true;
}

// Refresca el OLED con la posicion actual de los 3 ejes.
// Se usa desde main, el menu de consola y el hilo de pantalla.
static void app_refresh_display_unlocked(void) {
    if (!g_display_available) return;
    CncPosition p = stepper_get_position();
    float mp[3] = { p.x, p.y, p.z };
    float wp[3];
    gcode_mpos_to_wpos(mp, wp);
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

    GcodeProgress pr = gcode_parser_get_progress();
    float feed = stepper_any_moving() ? stepper_actual_feed_mm_min()
                                      : stepper_get_feed_rate();
    snprintf(line, sizeof(line), "F:%4.0f %d%%", feed, stepper_get_feed_override());
    oled.print_row(line, 5);

    const char* st = stepper_alarm_code() ? "ALARM"
                   : pr.paused ? "HOLD"
                   : (pr.running || stepper_any_moving()) ? "RUN" : "IDLE";
    if (pr.running)
        snprintf(line, sizeof(line), "%s L%d/%d", st, pr.line, pr.total_lines);
    else
        snprintf(line, sizeof(line), "Estado: %s", st);
    oled.print_row(line, 6);

    if (pr.running) {
        const char* base = strrchr(pr.file, '/');
        base = base ? base + 1 : pr.file;
        snprintf(line, sizeof(line), "%.12s ETA:%ds", base, (int)(pr.eta_s + 0.5));
    } else {
        snprintf(line, sizeof(line), "W:%.1f %.1f %.1f", wp[0], wp[1], wp[2]);
    }
    oled.print_row(line, 7);
    oled.update();
}

void app_refresh_display(void) {
    pthread_mutex_lock(&g_oled_mutex);
    app_refresh_display_unlocked();
    pthread_mutex_unlock(&g_oled_mutex);
}

static void* display_thread_fn(void* arg) {
    (void)arg;
    // Este hilo hereda la prioridad RT del hilo principal; I2C debe correr
    // en prioridad normal para no retrasar los pulsos STEP.
    gpio_hal_normal_thread();
    while (g_display_running) {
        gpio_hal_delay_ms(200);
        if (!g_display_running) break;
        app_refresh_display();
    }
    return NULL;
}

static void app_display_thread_start(void) {
    if (!g_display_available) return;
    g_display_running = true;
    if (pthread_create(&g_display_thread, NULL, display_thread_fn, NULL) != 0) {
        g_display_running = false;
        printf("Warning: display refresh thread could not start\n");
    } else {
        g_display_started = true;
    }
}

static void app_display_thread_stop(void) {
    g_display_running = false;
    if (g_display_started) {
        pthread_join(g_display_thread, NULL);
        g_display_started = false;
    }
}


// Show startup screen on OLED
static void app_show_startup_screen(void) {
    oled.clear();
    oled.print("CNC Controller", 0, 0);
    oled.print("Version: " VERSION, 0, 16);
    oled.print("Initializing HW...", 0, 32);
    oled.update();
}

// Handle auto-homing at startup
static void app_auto_home_start(void) {
    if (!cnf.auto_home_on_start) {
        printf("Auto-home disabled by config\n");
        return;
    }

    printf("Auto-homing axes on startup...\n");

    // Show homing status on OLED (solo si hay display)
    if (g_display_available) {
        pthread_mutex_lock(&g_oled_mutex);
        oled.clear();
        oled.print("Auto-homing...", 0, 20);
        oled.update();
        pthread_mutex_unlock(&g_oled_mutex);
    }

    // Homing de los ejes (Z, X, Y segun cnc_limits)
    bool ok = limits_home_all();

    // Tras el homing, fijar origen de trabajo en la posicion actual si aplica.
    if (ok && cnf.zero_after_home) gcode_set_origin_after_home();
    gcode_sync_position();

    printf(ok ? "Auto-homing complete\n" : "Auto-homing con errores\n");

    app_refresh_display();
    gpio_hal_delay_ms(300);
}

// Parse command line arguments
static bool app_parse_args(int argc, char* argv[], bool* loaded_cfg) {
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
                if (loaded_cfg) *loaded_cfg = true;
            } else {
                printf("Config: cannot read %s, using defaults\n", path);
            }
        }
    }
    return true;
}

// Evita dos instancias abriendo el mismo puerto serie y el mismo puerto TCP.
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
    signal(SIGPIPE, SIG_IGN);   // un cliente TCP que se corta no cierra la app

    if (app_single_instance_lock() != 0) {
        printf("Ya hay otra instancia de App en ejecucion. Saliendo.\n");
        return 1;
    }

    // Print version and build info
    printf("=== CNC Controller for Raspberry Pi ===\n");
    printf("Version: %s\n", VERSION);
    printf("Build: " __DATE__ " " __TIME__ "\n\n");

    // Initialize all hardware subsystems
    if (!app_init_hardware()) return 1;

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
    if (!g_running) printf("Signal received, shutting down...\n");

    // Cleanup on exit (una sola vez)
    printf("Cleaning up...\n");
    grbl_server_stop();          // Detener servidor GRBL (TCP/serie)
    app_display_thread_stop();   // Detener refresco del OLED
    gcode_parser_shutdown();     // Spindle and coolant off
    stepper_cleanup();           // Disable steppers and release outputs
    oled.clear();                // Clear OLED
    oled.update();               // Update display
    gpio_hal_close();            // Close GPIO subsystem

    printf("CNC Controller terminated\n");
    return 0;
}
