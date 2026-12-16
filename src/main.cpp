/**
 * @file main.cpp
 * @brief Punto de entrada principal de la aplicación BASIC para Raspberry Pi.
 *
 * @details Punto de entrada que integra el funcionamiento de la pantalla OLED
 * SSD1306. Crea una instancia de Device::Device_t mediante un unique_ptr y
 * ejecuta su método run(), que inicializa el display (acceso I2C por /dev/i2c-N)
 * y dibuja la demostración básica en la pantalla.
 *
 * Si se pasa el argumento --version, solo se muestra la versión sin tocar el
 * hardware. La memoria se libera automáticamente al salir del main.
 *
 * Ejecución recomendada (necesita permisos de root para acceder a /dev/i2c-*):
 *     sudo ./bin/App
 *     sudo ./bin/App --version
 *
 * @author Proyecto BASIC (Raspberry Pi)
 * @version 1.0.0
 */

#include <memory>
#include <cstring>
#include <bcm2835.h>

#include "Device_t.hpp"

/**
 * @brief Punto de entrada de la aplicación.
 * @param argc Número de argumentos de la línea de comandos.
 * @param argv Vector de argumentos de la línea de comandos.
 * @return Código de retorno del proceso (0 = éxito).
 */
int main(int argc, char* argv[]) {
    // Soporte de argumentos:
    //   --version / -v : solo muestra la versión y termina.
    //   --fill         : enciende toda la pantalla (validación visual blanca).
    bool showVersion = false;
    bool fillMode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0 || std::strcmp(argv[i], "-v") == 0) {
            showVersion = true;
        } else if (std::strcmp(argv[i], "--fill") == 0) {
            fillMode = true;
        }
    }

    // Si solo se pide la versión, mostrála y termina sin inicializar hardware.
    // La versión se obtiene de la macro -DVERSION definida en el Makefile.
    if (showVersion) {
        std::printf("App v%s\n", VERSION);
        return 0;
    }

    // Crea el dispositivo (incluye la pantalla OLED) con memoria gestionada.
    // run() se encarga de: OLEDbegin() -> dibujar -> cerrar (acceso I2C vía /dev/i2c).
    auto device = std::make_unique<Device::Device_t>();
    if (fillMode) {
        return device->fillWhite();
    }

    // Bucle principal: ejecuta run() continuamente con delays de 600ms.
    // Como run() invierte direction_ al final (fase de movimiento opposite),
    // la dirección cambia automaticamente cada ciclo.
    // La velocidad disminuye gradualmente cada ciclo (step_delay_ reduce 30µs).
    while (true) {
        device->run(false);  // false = no mostrar versión, ejecutar secuencia completa

// Reducir velocidad gradualmente (aumentar delay = ir más lento)
        static int min_delay = 50;  // Delay mínimo en µs
        int current_delay = device->getStepDelay();
        if (current_delay > min_delay) {
            current_delay -= 30;  // Reducir 30µs cada ciclo
            if (current_delay < min_delay) current_delay = min_delay;
            device->setStepDelay(current_delay);  // Actualizar en el objeto
            std::printf("Velocidad actual: %dµs (mínimo: %dµs)\n", current_delay, min_delay);
        }

        // FORZAR cambio de dirección cada ciclo
        bool current_dir = device->getDirection();
        device->setDirection(!current_dir);  // Invertir dirección
        std::printf("Ciclo: Dirección forzada a %s (anterior: %s)\n", 
                    device->getDirection() ? "CW" : "CCW", 
                    current_dir ? "CW" : "CCW");
        delay(600);  // ~5 ciclos por 3 segundos
    }  // cierra while(true)
}  // cierra main()