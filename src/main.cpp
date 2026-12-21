#include "lcd/lcd.hpp"
#include <iostream>
#include <chrono>
#include <thread>
#include <csignal>
#include <cmath>
#include <cstring>
#include "gpio_hal.h"
#include "config.h"

// Display LCD global (uso compartido)
LCD lcd("/dev/i2c-1", LCD_I2C_ADDR);
CncConfig cnf;

// Display OLED global (alternativa)
#if DISPLAY_TYPE == 1
#include "oled_driver.h"
OledDriver oled("/dev/i2c-1", OLED_I2C_ADDR);
#endif

// Display OLED con driver PCF8574
#if DISPLAY_TYPE == 2
#include "oled_driver.h"
OledDriver oled("/dev/i2c-1", OLED_I2C_ADDR, PCF8574_ADDR);
#endif

// Variables para el hilo de refresco display
// Hilo que refresca el LCD periodicamente para que la posicion se vea
static pthread_mutex_t g_lcd_mutex = PTHREAD_MUTEX_INITIALIZER;
static volatile bool g_display_running = false;
static bool g_display_available = false;
static bool g_display_thread_created = false;
static pthread_t g_display_thread;

// Funcion para refrescar LCD/OLED sin bloqueo
void app_refresh_display_unlocked(void);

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

    // Determinar tipo de display basado en configuracion
    bool use_oled = (DISPLAY_TYPE == 1);
    printf("Display type config: %s\n", DISPLAY_TYPE == 1 ? "OLED" : "LCD");
    printf("Initializing GPIO HAL...\n");

    // Inicializar GPIO HAL
    if (!gpio_hal_init()) {
        printf("Error: GPIO HAL initialization failed\n");
        return 1;
    }
    printf("GPIO HAL initialized\n");

    // Inicializar display segun tipo de configuracion
    g_display_available = false;

    if (use_oled) {
        printf("Initializing OLED display (SSD1306)...\n");
#if DISPLAY_TYPE == 1
        oled.init();
        if (oled.isInitialized()) {
            g_display_available = true;
            printf("OLED display initialized\n");
            oled.clear();
            oled.print("CNC Controller", 0, 0);
            oled.print("Initializing...", 0, 16);
            oled.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        } else {
            printf("Warning: OLED display not detected, falling back to LCD or console-only\n");
        }
#elif DISPLAY_TYPE == 2
        oled.init();
        if (oled.isInitialized()) {
            g_display_available = true;
            printf("OLED display initialized (PCF8574)\n");
            oled.clear();
            oled.print("CNC Controller", 0, 0);
            oled.print("Initializing...", 0, 16);
            oled.update();
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        } else {
            printf("Warning: OLED display not detected, falling back to LCD or console-only\n");
        }
#else
        printf("Warning: OLED requested but LCD module compiled, using LCD instead\n");
        use_oled = false;
#endif
    }

    if (!use_oled) {
        printf("Initializing LCD display (PCF8574 at 0x%02X)...\n", LCD_I2C_ADDR);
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

        g_display_available = true;
        printf("LCD display initialized\n");
    }

    // Hilo de refresco display
    g_display_running = true;
    pthread_create(&g_display_thread, NULL, [](void* arg) -> void* {
        while (g_display_running) {
            pthread_mutex_lock(&g_lcd_mutex);
            app_refresh_display_unlocked();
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

    // Apagar display al salir (según tipo configurado)
#if DISPLAY_TYPE == 1
    if (g_display_available) {
        oled.displayOff();
        oled.clear();
    }
#else
#if DISPLAY_TYPE == 2
    if (g_display_available) {
        oled.displayOff();
        oled.clear();
    }
#else
    lcd.backlightOff();
    lcd.displayOff();
#endif
#endif

    return 0;
}

// Refresca el display con la posicion actual de los 3 ejes.
// Alterna entre LCD (PCF8574) y OLED (SSD1306) segun la configuracion activa.
void app_refresh_display_unlocked(void) {
    if (!g_display_available) return;

    // Usar el display segun lo configurado
    bool use_oled = (DISPLAY_TYPE == 1 || DISPLAY_TYPE == 2);

    if (use_oled) {
#if DISPLAY_TYPE == 1
        // OLED: mostrar posiciones en linea simple
        float px = 0.0, py = 0.0, pz = 0.0; // Valores ejemplo - obtener de stepper
        char line[17];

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
        lcd.clear();

        // Linea 0: Nombre
        lcd.setCursor(0, 0);
        lcd.writeString("CNC Controller");

        // Linea 1: Posicion X
        lcd.setCursor(0, 1);
        char pos_buf[17];
        snprintf(pos_buf, sizeof(pos_buf), "X:%.1f   ", 0.0);
        lcd.writeString(pos_buf);

        // Linea 2: Posicion Y
        lcd.setCursor(0, 2);
        snprintf(pos_buf, sizeof(pos_buf), "Y:%.1f   ", 0.0);
        lcd.writeString(pos_buf);

        // Linea 3: Posicion Z
        lcd.setCursor(0, 3);
        snprintf(pos_buf, sizeof(pos_buf), "Z:%.1f   ", 0.0);
        lcd.writeString(pos_buf);
    }
}