/**
 * @file Device_t.cpp
 * @brief Implementación de la clase Device::Device_t para el control del motor
 * paso a paso TB6600 y la pantalla OLED SSD1306.
 *
 * @details Esta implementación controla un motor paso a paso NEMA17 mediante
 * un driver TB6600 usando la librería bcm2835 para acceso a GPIO. El motor
 * puede moverse en ambos sentidos, detectar límites máximo/minimo con búsqueda
 * inteligente, reportar el número de vueltas realizadas y guardar la
 * configuración en archivo JSON.
 *
 * Características nuevas:
 * - Si el motor da más de 40 vueltas, retorna sin necesidad de encontrar el límite.
 * - Al encontrar el límite, vuelve atrás buscando de forma suave (10 pasos con
 *   velocidad decreciente) hasta detenerse suavemente.
 * - Una vez terminado, se mueve al lado opuesto.
 * - La configuración del motor se guarda en un archivo JSON al final de la secuencia.
 *
 * Conexión con el driver TB6600:
 *   - ENA (Enable) -> GPIO_17 (BCM17)
 *   - DIR (Direction) -> GPIO_27 (BCM27)
 *   - PUL (Step) -> GPIO_22 (BCM22)
 *   - Límite mínimo -> GPIO_4 (BCM4)
 *   - Límite máximo -> GPIO_18 (BCM18)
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
#include <chrono>
#include <thread>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <nlohmann/json.hpp>

// Definiciones de pines y configuración
#define STEP_PIN 22   // GPIO_22 - PUL+ X (BCM number)
#define DIR_PIN 27    // GPIO_27 - DIR+ X (BCM number)
#define ENA_PIN 17    // GPIO_17 - EN+ X (BCM number)
#define LIMIT_MIN_PIN 4    // GPIO_4 - Límite mínimo (BCM number)
#define LIMIT_MAX_PIN 18   // GPIO_18 - Límite máximo (BCM number)

// Factor de decremento de velocidad para la búsqueda suave
#define VELOCITY_DECREMENT_FACTOR 200   // Cuánto reducir el delay cada paso

#define PULSES_PER_REV 1600   // Pulsos por revolución (NEMA17 con microstepping 1/8)
#define MICROSTEPS 8

namespace Device {

Device_t::Device_t()
    : oled_(std::make_unique<SSD1306>(OLED_WIDTH, OLED_HEIGHT)),
      stepsTaken_(0),
      direction_(true),
      totalRevolutions_(0),
      foundMinLimit_(false),
      foundMaxLimit_(false),
      exceeded40Revs_(false),
      pulsesPerRev_(PULSES_PER_REV * MICROSTEPS),  // 1600 * 8 = 12800 pasos por revolución
      microsteps_(MICROSTEPS),
      stepPin_(STEP_PIN),
      dirPin_(DIR_PIN),
      enaPin_(ENA_PIN),
      limitMinPin_(LIMIT_MIN_PIN),
      limitMaxPin_(LIMIT_MAX_PIN),
      presented_(false),        // Presentación no mostrada aún
      limit_type_(1),           // 1=Normal Cerrado (NC) por defecto
      step_delay_(500),         // Delay entre pasos por defecto (500µs)
      // Configuración de tornillo/correa
      mm_per_rev_(8),        // Por defecto: tornillo de 8mm
      steps_per_mm_(1600),   // 12800 pasos / 8mm = 1600 pasos/mm
      // Inicialización de posicionamiento G code
      position_steps_{0, 0, 0},  // Posiciones actuales en pasos [X, Y, Z]
      feed_rate_(0),            // Tasa de avance actual
      active_m_code_(0),        // No hay M code activo
      absolute_(true)          // G90: modo absoluto por defecto
{
    // Inicializar la librería bcm2835
    if (!bcm2835_init()) {
        printf("Error: No se pudo inicializar bcm2835. Ejecute con sudo.\n");
        return;
    }

    // Configurar pines del motor como salidas
    bcm2835_gpio_fsel(stepPin_, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(dirPin_, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(enaPin_, BCM2835_GPIO_FSEL_OUTP);

    // Configurar pines de límite como entradas con pull-up
    bcm2835_gpio_fsel(limitMinPin_, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_fsel(limitMaxPin_, BCM2835_GPIO_FSEL_INPT);

    // Poner ENA en alto para desactivar el motor al iniciar (activo-bajo en la mayoría de drivers)
    bcm2835_gpio_write(enaPin_, HIGH);  // Motor deshabilitado inicialmente

    // Inicializar estado de límites
    foundMinLimit_ = false;
    foundMaxLimit_ = false;
}

Device_t::~Device_t() {
    // Apagar el motor y limpiar GPIO
    bcm2835_gpio_write(enaPin_, HIGH);  // Deshabilitar motor
    bcm2835_close();
}

// Mover un número determinado de pasos en la dirección especificada
int Device_t::moveMotor(bool direction, int steps) {
    // Establecer dirección
    direction_ = direction;
    bcm2835_gpio_write(dirPin_, direction ? HIGH : LOW);

    // Habilitar motor (ENA activo-bajo en TB6600, así que LOW = habilitado)
    bcm2835_gpio_write(enaPin_, LOW);
    // Pequeño delay para estabilidad
    delay(1);

    for (int i = 0; i < steps; i++) {
        // Verificar límite mínimo (solo al mover en dirección negativa)
        if (!direction && readLimitMin()) {
            // Límites alcanzado, detener motor
            bcm2835_gpio_write(enaPin_, HIGH);  // Deshabilitar motor
            return -1;  // Código de error: límite alcanzado
        }

        // Verificar límite máximo (solo al mover en dirección positiva)
        if (direction && readLimitMax()) {
            // Límites alcanzado, detener motor
            bcm2835_gpio_write(enaPin_, HIGH);  // Deshabilitar motor
            return -1;  // Código de error: límite alcanzado
        }

        // Generar pulso de paso
        bcm2835_gpio_write(stepPin_, HIGH);
        delayMicroseconds(step_delay_);
        bcm2835_gpio_write(stepPin_, LOW);
        delayMicroseconds(step_delay_);

        stepsTaken_++;
    }

    // Deshabilitar motor después de la movimiento
    bcm2835_gpio_write(enaPin_, HIGH);

    return 0;
}

// Leer estado del límite mínimo
bool Device_t::readLimitMin() {
    // Límite activado depende del tipo:
    // 0=Normal Abierto (NO): activado cuando GPIO es LOW (pin conectado a GND)
    // 1=Normal Cerrado (NC): activado cuando GPIO es HIGH (pin desconectado de GND)
    return (bcm2835_gpio_lev(limitMinPin_) == LOW) != limit_type_;
}

// Leer estado del límite máximo
bool Device_t::readLimitMax() {
    // 0=Normal Abierto (NO): activado cuando GPIO es LOW (pin conectado a GND)
    // 1=Normal Cerrado (NC): activado cuando GPIO es HIGH (pin desconectado de GND)
    return (bcm2835_gpio_lev(limitMaxPin_) == LOW) != limit_type_;
}

// Habilitar el motor
void Device_t::enableMotor() {
    bcm2835_gpio_write(enaPin_, LOW);  // LOW = habilitado (activo-bajo)
}

// Deshabilitar el motor
void Device_t::disableMotor() {
    bcm2835_gpio_write(enaPin_, HIGH);  // HIGH = deshabilitado
}

// Ejecuta la lógica principal del dispositivo
// Nueva lógica con búsqueda inteligente de límites:
// - Si el motor da más de 40 vueltas, retorna sin necesidad de encontrar el límite.
// - Al encontrar el límite, vuelve atrás buscando de forma suave (10 pasos con
//   velocidad decreciente) hasta detenerse suavemente.
// - Una vez terminado, se mueve al lado opuesto.
// - La configuración del motor se guarda en un archivo JSON al final de la secuencia.
int Device_t::run(bool showVersion) {
    // Si solo se pide la versión, la muestra y termina (sin tocar el hardware)
    if (showVersion) {
        printVersion();
        return 0;
    }

    // Imprimir versión al iniciar
    printVersion();

    // Mostrar configuración inicial en consola
    std::printf("\n--- INICIO SECUENCIA COMPLETA ---\n");
    std::printf("Fase 1: Buscando límite MÍNIMO (sentido antihorario)...\n");
    std::printf("Fase 2: Buscando límite MÁXIMO (sentido horario)...\n");
    std::printf("Fase 3: Búsqueda suave de retroceso (10 pasos con velocidad decreciente)...\n");
    std::printf("Fase 4: Moviendo motor al lado opuesto (50 vueltas)...\n");
    std::printf("========================================\n\n");

    // Inicializar la pantalla OLED con velocidad I2C y dirección 0x3C
    oled_->OLEDbegin(626, 0x3C);

    // Limpiar buffer
    oled_->OLEDclearBuffer();

    // Contador de revoluciones totales
    std::printf("\n=== Secuencia de movimiento del motor TB6600 ===\n");

    // Calcular pasos por revolución para este microstepping
    int stepsPerRev = pulsesPerRev_;  // 12800 pasos por revolución con microstepping 1/8

    // Información de configuración mostrada en consola
    std::printf("\n=== Configuración de la secuencia ===\n");
    std::printf("  - Velocidad (delay): %d µs\n", step_delay_);
    std::printf("  - Límite máximo de búsqueda: 40 vueltas\n");
    std::printf("  - Tipo de límite: %s (NO=Normal Abierto, NC=Normal Cerrado)\n", 
                limit_type_ == 0 ? "NO" : "NC");
    std::printf("  - Tornillo: %dm (steps/mm: %d)\n", mm_per_rev_, steps_per_mm_);
    std::printf("  - Microstepping: %d (pulsos/rev: %d)\n", microsteps_, pulsesPerRev_);
    std::printf("  - Pines: STEP=%d, DIR=%d, ENA=%d, LIM_MIN=%d, LIM_MAX=%d\n", 
                stepPin_, dirPin_, enaPin_, limitMinPin_, limitMaxPin_);
    std::printf("========================================\n\n");

    // Mover hasta encontrar límite mínimo o exceder 40 vueltas
    int maxStepsForSearch = stepsPerRev * 40;  // 40 vueltas = máximo de pasos antes de dar por sentado

    // Mover en bloques verificando límites
    int stepsMoved = 0;
    bool foundMin = false;
    bool exceeded40Revs_ = false;

    std::printf("Moviendo hacia límite MÍNIMO (máx %d vueltas)...\n", 40);

    while (!foundMin && stepsMoved < maxStepsForSearch) {
        // Mover un bloque de una revolución
        int blockSteps = stepsPerRev;
        if ((stepsMoved + blockSteps) > maxStepsForSearch) {
            blockSteps = maxStepsForSearch - stepsMoved;
        }
        if (blockSteps <= 0) break;

        int result = moveMotor(false, blockSteps);  // false = sentido antihorario
        stepsMoved += blockSteps;

        if (result == -1) {
            // Límite alcanzado
            foundMin = true;
            std::printf("Límite MÍNIMO encontrado después de %d pasos (%d vueltas).\n",
                        stepsMoved, stepsMoved / stepsPerRev);
            break;
        }

        // Verificar si excedimos 40 vueltas sin encontrar límite
        if ((stepsMoved / stepsPerRev) >= 40 && !foundMin) {
            exceeded40Revs_ = true;
            std::printf("El motor dio más de 40 vueltas sin encontrar límite MÍNIMO.\n");
            std::printf("Saltando búsqueda de límite y continuando directamente.\n");
            break;
        }

        // Pequeña pausa
        delay(10);
    }

    // Si excedimos 40 vueltas, reiniciamos foundMin para la lógica posterior
    if (exceeded40Revs_) {
        foundMin = false;  // Ya no buscamos el límite, continuamos la secuencia
    }

    // Ahora mover hacia el límite máximo (solo si no excedimos 40 vueltas)
    if (!exceeded40Revs_) {
        std::printf("\nMoviendo hacia límite MÁXIMO...\n");

        int stepsMovedMax = 0;
        

        while (!foundMaxLimit_ && stepsMovedMax < maxStepsForSearch) {
            int blockSteps = stepsPerRev;
            if ((stepsMovedMax + blockSteps) > maxStepsForSearch) {
                blockSteps = maxStepsForSearch - stepsMovedMax;
            }
            if (blockSteps <= 0) break;

            int result = moveMotor(true, blockSteps);  // true = sentido horario
            stepsMovedMax += blockSteps;

            if (result == -1) {
                // Límite alcanzado
                foundMaxLimit_ = true;
                std::printf("Límite MÁXIMO encontrado después de %d pasos total (%d vueltas).\n",
                            stepsMovedMax, stepsMovedMax / stepsPerRev);
                break;
            }

            delay(10);
        }

        if (!foundMaxLimit_) {
            std::printf("No se encontró el límite MÁXIMO dentro de los 40 vueltas.\n");
        }
    }

    // --- Búsqueda suave de retroceso (10 pasos con velocidad decreciente) ---
    std::printf("\n=== Búsqueda suave de retroceso ===\n");

    if (foundMin || foundMaxLimit_) {
        std::printf("Realizando %d pasos de búsqueda suave con velocidad decreciente...\n", 10);

        for (int i = 0; i < 10; i++) {
            // Determinar dirección opposite
            bool reverseDir = !direction_;

            // Mover un solo paso con delay actual
            bcm2835_gpio_write(dirPin_, reverseDir ? HIGH : LOW);
            bcm2835_gpio_write(enaPin_, LOW);  // Habilitar motor
            bcm2835_gpio_write(stepPin_, HIGH);
            // Usar delay base que se va incrementando
            static int currentDelay = 500;
            delayMicroseconds(currentDelay);
            bcm2835_gpio_write(stepPin_, LOW);
            delayMicroseconds(currentDelay);

            // Reducir la velocidad (aumentar delay) para el próximo paso
            currentDelay += VELOCITY_DECREMENT_FACTOR;
            if (currentDelay > 2000) {
                currentDelay = 2000;
            }

            // Pequeño delay adicional para estabilidad
            delay(1);

            // Deshabilitar motor brevemente entre pasos
            bcm2835_gpio_write(enaPin_, HIGH);
            delay(1);
        }

        std::printf("Búsqueda suave completada. El motor se detuvo gradualmente.\n");
    }

    // --- Mover motor al lado opuesto ---
    std::printf("\n=== Moviendo motor al lado opuesto ===\n");

    // Determinar dirección opposite
    bool oppositeDirection = !direction_;

    // Mover 50 vueltas en dirección opposite
    int stepsOpposite = pulsesPerRev_ * 50;

    int result = moveMotor(oppositeDirection, stepsOpposite);

    if (result == 0) {
        std::printf("Motor movido %d pasos en dirección opposite.\n", stepsOpposite);
    } else {
        std::printf("Movimiento opposite completado o interrumpido.\n");
    }

    // Guardar estado actual de revoluciones antes de limpiar

    // --- LIMPIEZA FINAL: Deshabilitar motor y cerrar GPIO ---
    std::printf("Limpiando pines GPIO y deshabilitando motor...\n");

    // Asegurar que el motor esté deshabilitado (ENA HIGH = desactivado)
    bcm2835_gpio_write(enaPin_, HIGH);

    // Cerrar librería bcm2835 y liberar recursos
    bcm2835_close();

    // Guardar configuración en archivo JSON al final de la secuencia
    saveConfigJson("motor_config.json");

    std::printf("Secuencia finalizada y pines liberados.\n");

    return 0;
}

// Implementación de fillWhite: enciende todos los píxeles de la pantalla para validar Display

// Dibuja la información del motor en la pantalla OLED con diseño banner/Variable
void Device_t::drawMotorInfo(int steps, bool dir, int totalSteps) {
    // Inicializar display si no está listo
    if (!hwReady_) {
        oled_->OLEDbegin(626, 0x3C);  // Mismo parámetro que en run()
        oled_->OLEDclearBuffer();
        // Ajustar contraste para mejor visibilidad (0xCF es el valor correcto para 128x64)
        oled_->OLEDContrast(0xCF);  // Contraste correcto para pantalla 128x64
        hwReady_ = true;
    }

    // Determinar dirección texto
    const char* dirStr = dir ? "CW" : "CCW";

    // --- BANNER FIXO (siempre visible en la línea superior) ---
    // Línea 0: Título CNC (siempre visible)
    oled_->setTextColor(WHITE);
    oled_->setTextSize(1);  // Tamaño 1 para el banner fijo (más estrecho)
    oled_->setCursor(0, 0);
    oled_->print("CNC v1.0.0 BANNER FIXO");

    // --- ZONA VARIABLE (información que cambia cada actualización) ---
    // Limpiar las líneas variables (líneas 2, 4, 6)
    oled_->setTextSize(1);
    oled_->setCursor(0, 12);
    oled_->print("                 ");  // Borra línea

    oled_->setCursor(0, 24);
    oled_->print("                 ");  // Borra línea

    oled_->setCursor(0, 36);
    oled_->print("                 ");  // Borra línea

    oled_->setCursor(0, 48);
    oled_->print("                 ");  // Borra línea

    // Mostrar información variable con tamaño 1 para caber más texto
    oled_->setTextColor(WHITE);
    oled_->setTextSize(1);

    // Línea 12: Dirección
    oled_->setCursor(0, 12);
    oled_->print("Dir: ");
    oled_->print(dirStr);

    // Línea 24: Velocidad (delay entre pasos)
    oled_->setCursor(0, 24);
    oled_->print("Vel: ");
    oled_->print(step_delay_);
    oled_->print("us");

    // Línea 36: Vueltas dadas
    oled_->setCursor(0, 36);
    oled_->print("Vueltas: ");
    oled_->print(totalSteps);

    // Línea 48: Pasos totales
    oled_->setCursor(0, 48);
    oled_->print("Pasos: ");
    oled_->print(steps);

    // Actualizar display
    oled_->OLEDupdate();

// --- RESUMEN EN CONSOLA ---
    std::printf("\n=== Resumen de la secuencia ===\n");
    std::printf("  - Velocidad (delay): %d µs\n", step_delay_);
    std::printf("  - Tipo de límite: %s\n", limit_type_ == 0 ? "NO (Normal Abierto)" : "NC (Normal Cerrado)");
    std::printf("  - Tornillo: %dm (%d steps/mm)\n", mm_per_rev_, steps_per_mm_);
    std::printf("  - Direccion: %s (CW/CCW)\n", dirStr ? "CW" : "CCW");
    std::printf("  - Vueltas totales: %d\n", totalSteps);
    std::printf("  - Pasos totales: %d\n", steps);
    std::printf("  - Límite MÍNIMO encontrado: %s\n", foundMinLimit_ ? "Sí" : "No (excedido 40 vueltas)");
    std::printf("  - Límite MÁXIMO encontrado: %s\n", foundMaxLimit_ ? "Sí" : "No");
    std::printf("  - Búsqueda suave completada: %s\n", (foundMinLimit_ || foundMaxLimit_) ? "Sí" : "No");
    std::printf("  - Motor movido al lado opuesto: Sí\n");
    std::printf("========================================\n");
    std::printf("Secuencia completada. Configuración guardada en motor_config.json\n\n");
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

// Implementación de saveConfigJson: guarda la configuración del motor en JSON
void Device_t::saveConfigJson(const std::string& filename) {
    // Crear objeto JSON con la configuración actual
    nlohmann::json config;

    // Parámetros del motor
    config["pulses_per_rev"] = pulsesPerRev_;
    config["microsteps"] = microsteps_;
    config["mm_per_rev"] = mm_per_rev_;  // 8 para tornillo de 8mm, 40 para correa GT2
    config["steps_per_mm"] = steps_per_mm_;  // Pasos por milímetro
    config["step_pin"] = stepPin_;
    config["dir_pin"] = dirPin_;
    config["ena_pin"] = enaPin_;
    config["limit_min_pin"] = limitMinPin_;
    config["limit_max_pin"] = limitMaxPin_;

    // Configuración de búsqueda
    config["max_steps_before_smart_return"] = 40;  // 40 vueltas umbral
    config["smooth_search_steps"] = 10;  // 10 pasos de búsqueda suave
    config["velocity_decrement_factor"] = VELOCITY_DECREMENT_FACTOR;

    // Estado actual de la última secuencia
    config["total_revolutions_last_sequence"] = totalRevolutions_;
    config["steps_taken_last_sequence"] = stepsTaken_;
    config["found_min_limit"] = foundMinLimit_;
    config["found_max_limit"] = foundMaxLimit_;
    config["exceeded_40_revolutions"] = exceeded40Revs_;

    // Escribir JSON al archivo
    std::ofstream outFile(filename);
    if (outFile.is_open()) {
        outFile << std::setw(4) << config << std::endl;
        outFile.close();
        std::printf("Configuración guardada en %s\n", filename.c_str());
    } else {
        std::printf("Advertencia: No se pudo guardar la configuración en %s\n", filename.c_str());
    }
}

// Implementación de fillWhite: enciende todos los píxeles de la pantalla para validar Display
int Device_t::fillWhite() {
    // Encender todos los píxeles (texto blanco sobre fondo)
    oled_->setTextColor(WHITE);
    oled_->setTextSize(2);
    oled_->setCursor(0, 0);
    oled_->print("PANTALLA OK");
    oled_->OLEDupdate();
    // Mantener visible 3 segundos
    delay(3000);
    return 0;
}

// Motor continuo: gira back-and-forth cada 3 segundos
void Device_t::runBackAndForth() {
    std::printf("Iniciando rotaci\\u00f3n continua back-and-forth cada 3 segundos...\\n");

    bool currentDirection = true;  // empezar en un sentido

    while (true) {
        // Mover en el sentido actual
        std::printf("Girando %s...\\n", currentDirection ? "sentido horario" : "sentido antihorario");
        moveMotor(currentDirection, pulsesPerRev_ / 4);  // 1/4 revoluci\\u00f3n
        std::printf("Vueltas: %d\\n", stepsTaken_);

        // Esperar 3 segundos
        std::this_thread::sleep_for(std::chrono::seconds(3));

        // Cambiar de direcci\\u00f3n para la pr\\u00f3xima iteraci\\u00f3n
        currentDirection = !currentDirection;

        // Mover en el nuevo sentido
        std::printf("Girando %s...\\n", currentDirection ? "sentido horario" : "sentido antihorario");
        moveMotor(currentDirection, pulsesPerRev_ / 4);  // 1/4 revoluci\\u00f3n
        std::printf("Vueltas: %d\\n", stepsTaken_);

        // Esperar 3 segundos
        std::this_thread::sleep_for(std::chrono::seconds(3));
    }
}

// Implementación de loadConfigJson: carga la configuración del motor desde un archivo JSON
bool Device_t::loadConfigJson(const std::string& filename) {
    // Verificar si el archivo existe
    std::ifstream inFile(filename);
    if (!inFile.good()) {
        std::printf("Advertencia: Archivo de configuración %s no encontrado, usando valores por defecto.\n",
                    filename.c_str());
        return false;
    }

    // Leer contenido del archivo
    std::stringstream buffer;
    buffer << inFile.rdbuf();
    inFile.close();

    try {
        // Parsear JSON
        nlohmann::json config = nlohmann::json::parse(buffer.str());

        // Cargar parámetros si están presentes
        if (config.contains("pulses_per_rev")) {
            pulsesPerRev_ = config["pulses_per_rev"].get<int>();
            std::printf("Cargado pulses_per_rev: %d\n", pulsesPerRev_);
        }

        if (config.contains("microsteps")) {
            microsteps_ = config["microsteps"].get<int>();
            std::printf("Cargado microsteps: %d\n", microsteps_);
            // Actualizar pulsesPerRev_ basado en el nuevo microstepping
            pulsesPerRev_ = PULSES_PER_REV * microsteps_;
        }

        if (config.contains("step_pin")) {
            stepPin_ = config["step_pin"].get<int>();
            std::printf("Cargado step_pin: %d\n", stepPin_);
        }

        if (config.contains("dir_pin")) {
            dirPin_ = config["dir_pin"].get<int>();
            std::printf("Cargado dir_pin: %d\n", dirPin_);
        }

        if (config.contains("ena_pin")) {
            enaPin_ = config["ena_pin"].get<int>();
            std::printf("Cargado ena_pin: %d\n", enaPin_);
        }

        if (config.contains("mm_per_rev")) {
            mm_per_rev_ = config["mm_per_rev"].get<int>();
            std::printf("Cargado mm_per_rev: %d\n", mm_per_rev_);
            // Actualizar steps_per_mm_ basado en el nuevo mm_per_rev
            steps_per_mm_ = pulsesPerRev_ / mm_per_rev_;
        }

        if (config.contains("steps_per_mm")) {
            steps_per_mm_ = config["steps_per_mm"].get<int>();
            std::printf("Cargado steps_per_mm: %d\n", steps_per_mm_);
        }

        if (config.contains("limit_min_pin")) {
            limitMinPin_ = config["limit_min_pin"].get<int>();
            std::printf("Cargado limit_min_pin: %d\n", limitMinPin_);
        }

        if (config.contains("limit_max_pin")) {
            limitMaxPin_ = config["limit_max_pin"].get<int>();
            std::printf("Cargado limit_max_pin: %d\n", limitMaxPin_);
        }

        if (config.contains("max_steps_before_smart_return")) {
            std::printf("Cargado max_steps_before_smart_return: %d\n",
                        config["max_steps_before_smart_return"].get<int>());
        }

        if (config.contains("smooth_search_steps")) {
            std::printf("Cargado smooth_search_steps: %d\n",
                        config["smooth_search_steps"].get<int>());
        }

        std::printf("Configuración cargada exitosamente desde %s\n", filename.c_str());
        return true;

    } catch (nlohmann::json::parse_error& e) {
        std::printf("Error al parsear JSON en %s: %s\n", filename.c_str(), e.what());
        std::printf("Usando configuración por defecto.\n");
        return false;
    }
}

} // namespace Device
