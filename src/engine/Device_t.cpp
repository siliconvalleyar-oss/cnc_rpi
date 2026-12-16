/**
 * @file Device_t.cpp
 * @brief Implementación de la clase Device::Device_t para el control del motor
 * paso a paso TB6600 y la pantalla OLED SSD1306.
 *
 * @details Esta implementación controla un motor paso a paso NEMA17 mediante
 * un driver TB6600 usando la librería bcm2835 para acceso a GPIO. El motor
 * puede moverse en ambos sentidos, detectar límites máximo/minimo y reportar
 * el número de vueltas realizadas. La información se muestra en una pantalla
 * OLED SSD1306 por I2C.
 *
 * Conexión con el driver TB6600:
 *   - ENA (Enable) -> GPIO_26 (BCM26)
 *   - DIR (Direction) -> GPIO_21 (BCM21)
 *   - PUL (Step) -> GPIO_20 (BCM20)
 *   - Límite mínimo -> GPIO_16 (BCM16)
 *   - Límite máximo -> GPIO_17 (BCM17)
 *
 * Microstepping: 8 pulses por paso, 1600 pulses por revolución (NEMA17).
 *
 * @author Proyecto BASIC (Raspberry Pi)
 * @version 1.0.0
 */

#include "Device_t.hpp"

#include <bcm2835.h>
#include <cstdio>
#include <cstring>
#include <unistd.h>

// Versión por defecto en caso de que el Makefile no la defina.
#ifndef VERSION
#define VERSION "dev"
#endif

#define STEP_DELAY_US 500   // Retardo entre pulsos (microsegundos)
#define STEP_PIN 20   // GPIO_20 - Step pulse (BCM number)
#define DIR_PIN 21    // GPIO_21 - Direction (BCM number)
#define ENA_PIN 26    // GPIO_26 - Enable (BCM number)
#define LIMIT_MIN_PIN 16   // GPIO_16 - Límite mínimo (BCM number)
#define LIMIT_MAX_PIN 17   // GPIO_17 - Límite máximo (BCM number)

#define PULSES_PER_REV 1600   // Pulsos por revolución (NEMA17 con microstepping 1/8)
#define MICROSTEPS 8

namespace Device {

Device_t::Device_t()
    : oled_(std::make_unique<SSD1306>(OLED_WIDTH, OLED_HEIGHT)),
      stepsTaken_(0),
      direction_(true),
      totalRevolutions_(0),
      foundMinLimit_(false),
      foundMaxLimit_(false)
{
    // Inicializar la librería bcm2835
    if (!bcm2835_init()) {
        printf("Error: No se pudo inicializar bcm2835. Ejecute con sudo.\n");
        return;
    }

    // Configurar pines del motor como salidas
    bcm2835_gpio_fsel(STEP_PIN, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(DIR_PIN, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(ENA_PIN, BCM2835_GPIO_FSEL_OUTP);

    // Configurar pines de límite como entradas con pull-up
    bcm2835_gpio_fsel(LIMIT_MIN_PIN, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_fsel(LIMIT_MAX_PIN, BCM2835_GPIO_FSEL_INPT);

    // Poner ENA en alto para desactivar el motor al iniciar (activo-bajo en la mayoría de drivers)
    // Pero el TB6600 es activo-bajo en ENA, así que ponemos bajo para habilitar
    bcm2835_gpio_write(ENA_PIN, HIGH);  // Motor deshabilitado inicialmente

    // Inicializar estado de límites
    foundMinLimit_ = false;
    foundMaxLimit_ = false;
}

Device_t::~Device_t() {
    // Apagar el motor y limpiar GPIO
    bcm2835_gpio_write(ENA_PIN, HIGH);  // Deshabilitar motor
    bcm2835_close();
}

// Mover un número determinado de pasos en la dirección especificada
int Device_t::moveMotor(bool direction, int steps) {
    // Establecer dirección
    direction_ = direction;
    bcm2835_gpio_write(DIR_PIN, direction ? HIGH : LOW);

    // Habilitar motor (ENA activo-bajo en TB6600, así que LOW = habilitado)
    bcm2835_gpio_write(ENA_PIN, LOW);
    // Pequeño delay para estabilidad
    delay(1);

    for (int i = 0; i < steps; i++) {
        // Verificar límite mínimo (solo al mover en dirección negativa)
        if (!direction && readLimitMin()) {
            // Límites alcanzado, detener motor
            bcm2835_gpio_write(ENA_PIN, HIGH);  // Deshabilitar motor
            return -1;  // Código de error: límite alcanzado
        }

        // Verificar límite máximo (solo al mover en dirección positiva)
        if (direction && readLimitMax()) {
            // Límites alcanzado, detener motor
            bcm2835_gpio_write(ENA_PIN, HIGH);  // Deshabilitar motor
            return -1;  // Código de error: límite alcanzado
        }

        // Generar pulso de paso
        bcm2835_gpio_write(STEP_PIN, HIGH);
        delayMicroseconds(STEP_DELAY_US);
        bcm2835_gpio_write(STEP_PIN, LOW);
        delayMicroseconds(STEP_DELAY_US);

        stepsTaken_++;
    }

    // Deshabilitar motor después de la movimiento
    bcm2835_gpio_write(ENA_PIN, HIGH);

    return 0;
}

// Leer estado del límite mínimo
bool Device_t::readLimitMin() {
    // El switch S2/S4 configurado: LOW cuando se activa (normally open a GND)
    return bcm2835_gpio_lev(LIMIT_MIN_PIN) == LOW;
}

// Leer estado del límite máximo
bool Device_t::readLimitMax() {
    // El switch S2/S4 configurado: LOW cuando se activa (normally open a GND)
    return bcm2835_gpio_lev(LIMIT_MAX_PIN) == LOW;
}

// Habilitar el motor
void Device_t::enableMotor() {
    bcm2835_gpio_write(ENA_PIN, LOW);  // LOW = habilitado (activo-bajo)
}

// Deshabilitar el motor
void Device_t::disableMotor() {
    bcm2835_gpio_write(ENA_PIN, HIGH);  // HIGH = deshabilitado
}

// Ejecuta la lógica principal del dispositivo
int Device_t::run(bool showVersion) {
    // Si solo se pide la versión, la muestra y termina (sin tocar el hardware)
    if (showVersion) {
        printVersion();
        return 0;
    }

    // Imprimir versión al iniciar
    printVersion();

    // Inicializar la pantalla OLED
    oled_->OLEDbegin();

    // Limpiar buffer
    oled_->OLEDclearBuffer();

    // Mover motor en un sentido hasta encontrar el límite mínimo
    std::printf("\nMoviendo motor hacia el límite MÍNIMO...\n");

    // Cada revolución son PULSES_PER_REV pulsos (1600 con microstepping 1/8)
    int stepsPerRev = PULSES_PER_REV * MICROSTEPS;  // 1600 * 8 = 12800 pasos por revolución
    bool movedMin = false;

    // Mover hasta encontrar límite mínimo
    while (!foundMinLimit_) {
        int result = moveMotor(false, stepsPerRev);  // false = sentido antihorario
        if (result == -1) {
            // Límite alcanzado
            foundMinLimit_ = true;
            movedMin = true;
            std::printf("Límite mínimo encontrado después de %d pasos.\n", stepsTaken_);
            break;
        }
        // Pequeña pausa para evitar sobrecalentamiento
        delay(10);
    }

    if (!movedMin) {
        std::printf("No se encontró el límite mínimo. Verifique la conexión.\n");
    }

    // Ahora mover en sentido contrario hasta encontrar el límite máximo
    std::printf("\nMoviendo motor hacia el límite MÁXIMO...\n");

    bool movedMax = false;

    while (!foundMaxLimit_) {
        int result = moveMotor(true, stepsPerRev);  // true = sentido horario
        if (result == -1) {
            // Límite alcanzado
            foundMaxLimit_ = true;
            movedMax = true;
            std::printf("Límite máximo encontrado después de %d pasos total.\n", stepsTaken_);
            break;
        }
        delay(10);
    }

    if (!movedMax) {
        std::printf("No se encontró el límite máximo. Verifique la conexión.\n");
    }

    // Calcular total de vueltas entre los límites
    if (foundMinLimit_ && foundMaxLimit_) {
        // Pasos totales para un ciclo completo (mínimo -> máximo -> mínimo)
        // Approximado: stepsTaken_ pasos de mínimo a máximo
        // Vueltas totales = stepsTaken_ / stepsPerRev
        totalRevolutions_ = stepsTaken_ / stepsPerRev;
        int remainingSteps = stepsTaken_ % stepsPerRev;
        std::printf("Recorrido completado: %d vueltas completas + %d pasos parciales.\n",
                    totalRevolutions_, remainingSteps);
    }

    // Mostrar información en la pantalla OLED
    drawMotorInfo(stepsTaken_, direction_, totalRevolutions_);

    std::printf("Pantalla OLED actualizada con la información del motor.\n");
    std::printf("Vueltas totales: %d\n", totalRevolutions_);

    return 0;
}

// Dibuja la información del motor en la pantalla OLED
void Device_t::drawMotorInfo(int steps, bool dir, int totalSteps) {
    // Inicializar display si no está listo
    if (!hwReady_) {
        oled_->OLEDbegin();
        oled_->OLEDclearBuffer();
        hwReady_ = true;
    }

    // Determinar dirección texto
    const char* dirStr = dir ? "CW" : "CCW";

    // Limpiar buffer
    oled_->OLEDclearBuffer();

    // Título
    oled_->setTextColor(WHITE);
    oled_->setTextSize(1);
    oled_->setCursor(0, 0);
    oled_->print("TB6600 Stepper Motor");

    // Dirección
    oled_->setCursor(0, 15);
    oled_->print("Dir: ");
    oled_->print(dirStr);

    // Vueltas dadas
    oled_->setCursor(0, 30);
    oled_->print("Vueltas: ");
    oled_->print(totalSteps);

    // Pasos totales
    oled_->setCursor(0, 45);
    oled_->print("Pasos: ");
    oled_->print(steps);

    // Actualizar display
    oled_->OLEDupdate();
}

// Lee la versión de la aplicación
std::string Device_t::version() const {
    return VERSION;
}

// Muestra la versión por consola
void Device_t::printVersion() const {
    std::printf("App v%s\n", VERSION);
    std::printf("Compilado para: %s\n",
#ifdef __aarch64__
                "ARM64 (aarch64)"
#elif defined(__arm__)
                "ARM (32 bits)"
#else
                "x86-64"
#endif
    );
}

// Implementación de fillWhite: enciende toda la pantalla de blanco
int Device_t::fillWhite() {
    // Mostrar versión
    printVersion();

    // Inicializar display
    oled_->OLEDbegin();

    // Llenar pantalla de blanco
    std::memset(oled_->buffer, 0xFF, OLED_WIDTH * (OLED_HEIGHT / 8));
    oled_->OLEDupdate();
    hwReady_ = true;

    // Mantener visible unos segundos
    usleep(5000 * 1000);

    return 0;
}

} // namespace Device
