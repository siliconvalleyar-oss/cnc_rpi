#include "lcd/lcd.hpp"
#include <iostream>
#include "config.h"
#include <chrono>
#include <thread>
#include <csignal>
#include <cmath>
#include <cstring>
#include "gpio_hal.h"

// Display LCD global
LCD lcd("/dev/i2c-1", 0x27);
CncConfig cnf;

// Variables para el hilo de refresco display
// Hilo que refresca el LCD periodicamente para que la posicion se vea
static pthread_mutex_t g_lcd_mutex = PTHREAD_MUTEX_INITIALIZER;
static volatile bool g_display_running = false;
static bool g_display_available = false;
static bool g_display_thread_created = false;
static pthread_t g_display_thread;

// Funcion para refrescar LCD sin bloqueo
static void app_refresh_lcd_unlocked(void);

void signalHandler(int) {
    g_display_running = false;
}

// Inicializaciones declaradas en otros archivos
extern void stepper_init(void);
extern void beep_init(void);
extern void limits_init(void);
extern void gcode_parser_init(void);

int main() {
    std::signal(SIGINT, signalHandler);
    std::signal(SIGTERM, signalHandler);

    // Inicializar GPIO HAL
    printf("Initializing GPIO HAL...\n");
    if (!gpio_hal_init()) {
        printf("Error: GPIO HAL initialization failed\n");
        return 1;
    }
    printf("GPIO HAL initialized\n");

    // Inicializar LCD display (I2C via /dev/i2c-1)
    printf("Initializing LCD display...\n");
    lcd.init();
    lcd.backlightOn();
    lcd.clear();
    lcd.home();
    lcd.displayOn();
    lcd.cursorOff();
    lcd.blinkOff();

    lcd.writeString("CNC Controller");
    lcd.setCursor(0, 1);
    lcd.writeString("Initializing...");

    // Hilo de refresco display
    g_display_running = true;
    pthread_create(&g_display_thread, NULL, [](void* arg) -> void* {
        while (g_display_running) {
            pthread_mutex_lock(&g_lcd_mutex);
            app_refresh_lcd_unlocked();
            pthread_mutex_unlock(&g_lcd_mutex);
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        return NULL;
    }, NULL);
    g_display_thread_created = true;
    g_display_available = true;

    // Inicializar stepper motores
    printf("Initializing stepper motors...\n");
    stepper_init();
    printf("Stepper motors initialized\n");

    beep_init();
    printf("Beep initialized\n");

    printf("Initializing limit switches...\n");
    limits_init();
    printf("Limit switches initialized\n");

    printf("Initializing G-code parser...\n");
    gcode_parser_init();
    printf("G-code parser initialized\n");

    // Bucle principal
    while (g_display_running) {
        // Procesar comandos, leer G-code, mover ejes, etc.
        // El refrescado del display lo hace el hilo separado
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    // Cleanup
    g_display_running = false;
    if (g_display_thread_created) {
        void* thread_result;
        pthread_join(g_display_thread, &thread_result);
    }
    lcd.clear();
    lcd.home();
    lcd.writeString("Goodbye!");
    std::this_thread::sleep_for(std::chrono::seconds(2));
    lcd.backlightOff();
    lcd.displayOff();

    return 0;
}

// Refresca el LCD con la posicion actual de los 3 ejes.
static void app_refresh_lcd_unlocked(void) {
    if (!g_display_available) return;
    lcd.clear();

    // Línea 0: Nombre
    lcd.setCursor(0, 0);
    lcd.writeString("CNC Controller");

    // Línea 1: Posicion X
    lcd.setCursor(0, 1);
    char pos_buf[17];
    snprintf(pos_buf, sizeof(pos_buf), "X:%.1f   ", 0.0);  // Valor ejemplo
    lcd.writeString(pos_buf);

    // Línea 2: Posicion Y
    lcd.setCursor(0, 2);
    snprintf(pos_buf, sizeof(pos_buf), "Y:%.1f   ", 0.0);
    lcd.writeString(pos_buf);

    // Línea 3: Posicion Z
    lcd.setCursor(0, 3);
    snprintf(pos_buf, sizeof(pos_buf), "Z:%.1f   ", 0.0);
    lcd.writeString(pos_buf);
}