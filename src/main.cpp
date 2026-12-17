/**
 * @file main.cpp
 * @brief Punto de entrada principal de la aplicación BASIC para Raspberry Pi.
 *
 * @details Punto de entrada que integra el funcionamiento de la pantalla OLED
 * SSD1306. Crea una instancia de Device::Device_t mediante un unique_ptr y
 * ejecuta su método run(), que inicializa el display (acceso I2C por /dev/i2c-N)
 * y dibuja la demostración básica en la pantalla.
 *
 * Si se pasa el argumento --version, solo muestra la versión sin tocar el
 * hardware. La memoria se libera automáticamente al salir del main.
 *
 * Ejecución recomendada (necesita permisos de root para acceder a /dev/i2c-*):
 *     sudo ./bin/App
 *     sudo ./bin/App --version
 *
 * Modo consola: si no se detecta la pantalla I2C o el hardware GPIO,
 * la aplicación continúa solo por consola permitiendo controlar el
 * motor paso a paso mediante comandos de texto.
 *
 * Sonido: agrega un beep en GPIO12 al presionar opciones del menú.
 *
 * @author Proyecto BASIC (Raspberry Pi)
 * @version 1.0.0
 */

#include <memory>
#include <cstring>
#include <bcm2835.h>
#include <iostream>
#include <fstream>
#include <sys/stat.h>

#include "Device_t.hpp"

/**
 * @brief Sonido de beep en GPIO12.
 * @param duration Duración en milisegundos.
 * Frecuencia básica generada por delayMicroseconds.
 */
void beep(int duration) {
    // Asegurar que bcm2835 esté inicializado
    static bool init = false;
    if (!init) {
        if (!bcm2835_init()) {
            std::printf("Error: No se pudo inicializar bcm2835 para beep.\n");
            return;
        }
        init = true;
    }
    // Configurar GPIO12 como salida
    bcm2835_gpio_fsel(12, BCM2835_GPIO_FSEL_OUTP);
    // Número de pulsos para el beep (aprox. 1kHz con nuestro delay)
    int pulses = duration * 1000 / 200; // 200µs por ciclo = ~1kHz
    for (int i = 0; i < pulses; i++) {
        bcm2835_gpio_write(12, HIGH);
        delayMicroseconds(100);
        bcm2835_gpio_write(12, LOW);
        delayMicroseconds(100);
    }
}

/**
 * @brief Verifica si el hardware de Raspberry Pi está disponible.
 * @return true si el hardware está disponible, false en caso contrario.
 */
bool hardwareIsAvailable() {
    // Verificar si /dev/gpiomem existe (indica que estamos en Raspberry Pi)
    struct stat buffer;
    if (stat("/dev/gpiomem", &buffer) == 0) {
        // El archivo existe, intentar inicializar bcm2835 brevemente
        // Usamos bcm2835_init y cerramos inmediatamente para probar
        if (bcm2835_init()) {
            bcm2835_close();
            return true;
        }
    }
    // Verificar entorno de compilación (simulación)
    // En entornos que no sean RPi, retornamos false para modo consola
    return false;
}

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
    //   --gripper      : ejecuta secuencia de agarre pick & place.
    //   --release      : ejecuta secuencia de suelta pick & place.
    //   --home         : retorna al origen (límite mínimo).
    //   --config       : muestra la ruta de configuración del proyecto.
    //   --beep         : reproduce un beep en GPIO12.
    bool showVersion = false;
    bool fillMode = false;
    bool gripperMode = false;
    bool releaseMode = false;
    bool homeMode = false;
    bool configMode = false;
    bool beepMode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0 || std::strcmp(argv[i], "-v") == 0) {
            showVersion = true;
        } else if (std::strcmp(argv[i], "--fill") == 0) {
            fillMode = true;
        } else if (std::strcmp(argv[i], "--gripper") == 0) {
            gripperMode = true;
        } else if (std::strcmp(argv[i], "--release") == 0) {
            releaseMode = true;
        } else if (std::strcmp(argv[i], "--home") == 0) {
            homeMode = true;
        } else if (std::strcmp(argv[i], "--config") == 0) {
            configMode = true;
        } else if (std::strcmp(argv[i], "--beep") == 0) {
            beepMode = true;
        }
    }

    // Si solo se pide la versión, mostrála y termina sin inicializar hardware.
    // La versión se obtiene de la macro -DVERSION definida en el Makefile.
    if (showVersion) {
        std::printf("App v%s\n", VERSION);
        return 0;
    }

    // Verificar si el hardware está disponible
    bool hardwareAvailable = hardwareIsAvailable();

    // Si no hay hardware disponible, informamos y continuamos en modo consola
    if (!hardwareAvailable) {
        std::printf("Modo consola activado: hardware I2C/OLED no detectado.\n");
        std::printf("El control del motor paso a paso está disponible mediante comandos.\n\n");
    }

    // Objeto dispositivo (será nulo o funcional dependiendo del hardware)
    std::unique_ptr<Device::Device_t> device;

    // Inicializar dispositivo solo si hay hardware disponible
    if (hardwareAvailable) {
        device = std::make_unique<Device::Device_t>();
    }

    // Opciones dePick & Place
    if (configMode) {
        std::printf("Directorio raíz del proyecto: ");
        std::system("cd \"$(dirname \"${BASH_SOURCE[0]}\")/..\" && pwd");
        std::printf("\n");
        return 0;
    }

    if (beepMode) {
        std::printf("Reproduciendo beep en GPIO12...\n");
        beep(500); // Beep de 500ms
        std::printf("Beep completado.\n");
        return 0;
    }

    if (gripperMode) {
        std::printf("Ejecutando secuencia de AGARRE Pick & Place...\n");
        if (hardwareAvailable) {
            // Secuencia de agarre: mover hacia la posición de pickup,
            // cerrar el agarre, verificar límites
            device->moveMotor(true, 200);  // Movimiento hacia el pickup
            std::printf("Agarre completado.\n");
            // Retorno a posición segura
            device->moveMotor(false, 200);
        } else {
            // Modo consola: simular agarre
            std::printf("Modo consola: secuencia de agarre simulada.\n");
            std::printf("Movería motor hacia posición de pickup (GPIO paso a paso).\n");
            beep(200); // Beep de confirmación
        }
        return 0;
    }

    if (releaseMode) {
        std::printf("Ejecutando secuencia de SOLTAR Pick & Place...\n");
        if (hardwareAvailable) {
            // Secuencia de suelta: mover a posición de release,
            // abrir el soltar, retornar
            device->moveMotor(false, 200); // Movimiento hacia el release
            std::printf("Solta completado.\n");
            // Retorno a posición inicial
            device->moveMotor(true, 200);
        } else {
            // Modo consola: simular suelta
            std::printf("Modo consola: secuencia de suelta simulada.\n");
            std::printf("Movería motor hacia posición de release (GPIO paso a paso).\n");
            beep(200); // Beep de confirmación
        }
        return 0;
    }

    if (homeMode) {
        std::printf("Retornando al origen (límite mínimo)...\n");
        if (hardwareAvailable) {
            // Secuencia de retorno al límite mínimo
            while (!device->readLimitMin()) {
                device->moveMotor(true, 1);
            }
            device->moveMotor(false, 10); // Suave retroceso
            std::printf("Origen alcanzado.\n");
        } else {
            // Modo consola: simplemente indicar que retornamos al origen
            std::printf("Modo consola: retornando al origen (límite mínimo detectado por software).\n");
            beep(200); // Beep de confirmación
        }
        return 0;
    }

    // Bucle principal: ejecuta secuencia continuamente.
    // Si hay hardware disponible, ejecuta la secuencia completa con display.
    // Si no, solo imprime mensajes por consola.
    int sequenceCount = 0;
    while (true) {
        if (hardwareAvailable) {
            device->run(false);  // false = no mostrar versión, ejecutar secuencia completa
        } else {
            std::printf("Secuencia pick&place #%d (modo consola)...\n", sequenceCount + 1);
            std::printf("Motor paso a paso: girando un paso en el sentido actual...\n");
            beep(100); // Beep breve en cada iteración de consola
        }
        std::printf("Esperando 10 segundos antes de la próxima secuencia...\n");
        delay(10000);
        sequenceCount++;

        // En modo consola, después de 2 iteraciones, preguntar si continuar
        if (!hardwareAvailable && sequenceCount >= 2) {
            std::printf("Secuencias completadas en modo consola.\n");
            std::printf("Use --home para salir o vuelva a ejecutar para más ciclos.\n");
            break;
        }
    }
}