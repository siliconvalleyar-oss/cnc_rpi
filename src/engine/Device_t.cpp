/**
 * @file Device_t.cpp
 * @brief Implementación de la clase Device::Device_t para el control del motor
 * paso a paso TB6600 y la pantalla OLED SSD1306.
 *
 * @details Esta implementación controla tres motores paso a paso NEMA17 mediante
 * un driver TB6600 usando la librería bcm2835 para acceso a GPIO. Los tres motores
 * controlan los ejes X, Y, Z de un sistema Pick & Place. El motor puede moverse
 * en ambos sentidos, detectar límites máximo/minimo con búsqueda inteligente,
 * reportar el número de vueltas realizadas y guardar la configuración en archivo JSON.
 *
 * Conexión con el driver TB6600 - Pick & Place 3 ejes:
 * - Eje X: ENA=GPIO17, DIR=GPIO27, PUL=GPIO22
 * - Eje Y: ENA=GPIO5,  DIR=GPIO6,  PUL=GPIO13
 * - Eje Z: ENA=GPIO19, DIR=GPIO26, PUL=GPIO21
 * - Límite X init: GPIO4,  Límite X end: GPIO18
 * - Límite Y init: GPIO23,  Límite Y end: GPIO24
 * - Límite Z init: GPIO16,  Límite Z end: GPIO20
 * - Beep: GPIO12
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
#include <fstream>
#include <sstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <string>

// Definiciones de pines para Pick & Place 3 ejes
#define STEP_PIN_X 22   // GPIO_22 - Step pulse eje X
#define DIR_PIN_X 27    // GPIO_27 - Direction eje X
#define ENA_PIN_X 17    // GPIO_17 - Enable eje X

#define STEP_PIN_Y 13   // GPIO_13 - Step pulse eje Y
#define DIR_PIN_Y 6     // GPIO_6 - Direction eje Y
#define ENA_PIN_Y 5     // GPIO_5 - Enable eje Y

#define STEP_PIN_Z 21   // GPIO_21 - Step pulse eje Z
#define DIR_PIN_Z 26    // GPIO_26 - Direction eje Z
#define ENA_PIN_Z 19    // GPIO_19 - Enable eje Z

#define LIMIT_X_INIT 4   // GPIO_4 - Límite inicial eje X
#define LIMIT_X_END 18   // GPIO_18 - Límite final eje X

#define LIMIT_Y_INIT 23  // GPIO_23 - Límite inicial eje Y
#define LIMIT_Y_END 24   // GPIO_24 - Límite final eje Y

#define LIMIT_Z_INIT 16  // GPIO_16 - Límite inicial eje Z
#define LIMIT_Z_END 20   // GPIO_20 - Límite final eje Z

#define BEEP_PIN 12      // GPIO_12 - Beep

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
      // Inicializar pines por eje X
      axisX_pins({ENA_PIN_X, DIR_PIN_X, STEP_PIN_X}),
      // Inicializar pines por eje Y
      axisY_pins({ENA_PIN_Y, DIR_PIN_Y, STEP_PIN_Y}),
      // Inicializar pines por eje Z
      axisZ_pins({ENA_PIN_Z, DIR_PIN_Z, STEP_PIN_Z}),
      // Inicializar límites por eje X
      limitX_pins({LIMIT_X_INIT, LIMIT_X_END}),
      // Inicializar límites por eje Y
      limitY_pins({LIMIT_Y_INIT, LIMIT_Y_END}),
      // Inicializar límites por eje Z
      limitZ_pins({LIMIT_Z_INIT, LIMIT_Z_END}),
      // Inicializar pin de beep
      beepPin_(BEEP_PIN),
      beepEnabled_(false),
      presented_(false),
      limit_type_(1),           // 0=Normal Abierto (NO) por defecto
      step_delay_(500),         // Delay entre pasos por defecto (500µs)
      // Configuración de tornillo/correa
      mm_per_rev_(8),        // Por defecto: tornillo de 8mm
      steps_per_mm_(1600)   // 12800 pasos / 8mm = 1600 pasos/mm
{
    // Inicializar la librería bcm2835
    if (!bcm2835_init()) {
        printf("Error: No se pudo inicializar bcm2835. Ejecute con sudo.\n");
        return;
    }

    // Configurar pines de los tres ejes como salidas
    // Eje X
    bcm2835_gpio_fsel(axisX_pins.en, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(axisX_pins.dir, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(axisX_pins.pul, BCM2835_GPIO_FSEL_OUTP);
    // Eje Y
    bcm2835_gpio_fsel(axisY_pins.en, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(axisY_pins.dir, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(axisY_pins.pul, BCM2835_GPIO_FSEL_OUTP);
    // Eje Z
    bcm2835_gpio_fsel(axisZ_pins.en, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(axisZ_pins.dir, BCM2835_GPIO_FSEL_OUTP);
    bcm2835_gpio_fsel(axisZ_pins.pul, BCM2835_GPIO_FSEL_OUTP);

    // Configurar pines de límite como entradas con pull-up
    bcm2835_gpio_fsel(limitX_pins.init, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_fsel(limitX_pins.end, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_fsel(limitY_pins.init, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_fsel(limitY_pins.end, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_fsel(limitZ_pins.init, BCM2835_GPIO_FSEL_INPT);
    bcm2835_gpio_fsel(limitZ_pins.end, BCM2835_GPIO_FSEL_INPT);

    // Configurar pin de beep como salida
    bcm2835_gpio_fsel(beepPin_, BCM2835_GPIO_FSEL_OUTP);

    // Poner todos los ENA en alto para desactivar los motores al iniciar (activo-bajo en la mayoría de drivers)
    bcm2835_gpio_write(axisX_pins.en, HIGH);  // Motor X deshabilitado inicialmente
    bcm2835_gpio_write(axisY_pins.en, HIGH);  // Motor Y deshabilitado inicialmente
    bcm2835_gpio_write(axisZ_pins.en, HIGH);  // Motor Z deshabilitado inicialmente

    // Inicializar estado de límites
    foundMinLimit_ = false;
    foundMaxLimit_ = false;
}

Device_t::~Device_t() {
    // Apagar los motores y limpiar GPIO
    bcm2835_gpio_write(axisX_pins.en, HIGH);  // Deshabilitar motor X
    bcm2835_gpio_write(axisY_pins.en, HIGH);  // Deshabilitar motor Y
    bcm2835_gpio_write(axisZ_pins.en, HIGH);  // Deshabilitar motor Z
    bcm2835_gpio_write(beepPin_, HIGH);       // Apagar beep
    bcm2835_close();
}

// Mover un número determinado de pasos en la dirección especificada para un eje
int Device_t::moveMotor(char axis, bool direction, int steps) {
    int stepPin, dirPin, enaPin;
    int *limitInit, *limitEnd;

    // Configurar según el eje seleccionado
    switch (axis) {
        case 'x':
            stepPin = axisX_pins.pul;
            dirPin = axisX_pins.dir;
            enaPin = axisX_pins.en;
            limitInit = &limitX_pins.init;
            limitEnd = &limitX_pins.end;
            break;
        case 'y':
            stepPin = axisY_pins.pul;
            dirPin = axisY_pins.dir;
            enaPin = axisY_pins.en;
            limitInit = &limitY_pins.init;
            limitEnd = &limitY_pins.end;
            break;
        case 'z':
            stepPin = axisZ_pins.pul;
            dirPin = axisZ_pins.dir;
            enaPin = axisZ_pins.en;
            limitInit = &limitZ_pins.init;
            limitEnd = &limitZ_pins.end;
            break;
        default:
            printf("Error: Eje '%c' no válido. Use x, y o z.\n", axis);
            return -1;
    }

    // Verificar límite antes de mover
    if (readLimit(axis)) {
        printf("Límite alcanzado antes de mover.\n");
        return -1;
    }

    // Habilitar motor
    bcm2835_gpio_write(enaPin, LOW);  // Motor activado (activo-bajo)

    // Establecer dirección
    bcm2835_gpio_write(dirPin, direction ? HIGH : LOW);

    // Realizar pasos
    for (int i = 0; i < steps; i++) {
        // Verificar límite durante el movimiento
        if (readLimit(axis)) {
            // Detener motor suavemente
            bcm2835_gpio_write(enaPin, HIGH);
            printf("Límite alcanzado durante el movimiento.\n");
            stepsTaken_ = steps; // Actualizar contador
            return -1; // Límite alcanzado
        }

        // Pulso de paso
        bcm2835_gpio_write(stepPin, HIGH);
        delayMicroseconds(step_delay_);
        bcm2835_gpio_write(stepPin, LOW);
        delayMicroseconds(step_delay_);

        stepsTaken_++;
    }

    // Deshabilitar motor
    bcm2835_gpio_write(enaPin, HIGH);

    printf("Movimiento completado en eje %c: %d pasos.\n", axis, steps);
    return 0;
}

// Leer el estado del interruptor de límite para un eje
bool Device_t::readLimit(char axis) {
    // Leer el límite correspondiente al eje
    // Asumimos que los límites son activos-bajo (LOW = activado)
    // y tienen pull-up interno, así que leemos el inverso

    bool limitEstado = false;

    switch (axis) {
        case 'x':
            // Si el límite está activado (LOW con pull-up), leemos inverso
            if (limit_type_ == 0) { limitEstado = !bcm2835_gpio_lev(limitX_pins.init); } else { limitEstado = bcm2835_gpio_lev(limitX_pins.init); };
            // También podríamos verificar el límite final aquí si es necesario
            break;
        case 'y':
            if (limit_type_ == 0) { limitEstado = !bcm2835_gpio_lev(limitY_pins.init); } else { limitEstado = bcm2835_gpio_lev(limitY_pins.init); };
            break;
        case 'z':
            if (limit_type_ == 0) { limitEstado = !bcm2835_gpio_lev(limitZ_pins.init); } else { limitEstado = bcm2835_gpio_lev(limitZ_pins.init); };
            break;
        default:
            printf("Error: Eje '%c' no válido. Use x, y o z.\n", axis);
            return false;
    }

    // Si el límite está activado, retornar true
    if (limitEstado) {
        return true;
    }
    return false;
}

// Enciende el motor paso a paso para un eje
void Device_t::enableMotor(char axis) {
    int enaPin;

    // Configurar según el eje seleccionado
    switch (axis) {
        case 'x':
            enaPin = axisX_pins.en;
            break;
        case 'y':
            enaPin = axisY_pins.en;
            break;
        case 'z':
            enaPin = axisZ_pins.en;
            break;
        default:
            printf("Error: Eje '%c' no válido. Use x, y o z.\n", axis);
            return;
    }

    // Habilitar motor (ENA activo-bajo)
    bcm2835_gpio_write(enaPin, LOW);
}

// Apaga el motor paso a paso para un eje
void Device_t::disableMotor(char axis) {
    int enaPin;

    // Configurar según el eje seleccionado
    switch (axis) {
        case 'x':
            enaPin = axisX_pins.en;
            break;
        case 'y':
            enaPin = axisY_pins.en;
            break;
        case 'z':
            enaPin = axisZ_pins.en;
            break;
        default:
            printf("Error: Eje '%c' no válido. Use x, y o z.\n", axis);
            return;
    }

    // Deshabilitar motor (ENA activo-bajo)
    bcm2835_gpio_write(enaPin, HIGH);
}

// Beep en GPIO12
void beep(int duration) {
    static bool init = false;
    if (!init) {
        if (!bcm2835_init()) {
            printf("Error: No se pudo inicializar bcm2835 para beep.\n");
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

// Implementación de saveConfigJson: guarda la configuración del motor en JSON
void Device_t::saveConfigJson(const std::string& filename) {
    using namespace nlohmann::json;

    json config;
    config["microsteps"] = microsteps_;
    config["mm_per_rev"] = mm_per_rev_;  // 8 para tornillo de 8mm, 40 para correa GT2
    config["steps_per_mm"] = steps_per_mm_;  // Pasos por milímetro

    // Guardar configuración por eje
    json axisX;
    axisX["step_pin"] = axisX_pins.pul;
    axisX["dir_pin"] = axisX_pins.dir;
    axisX["ena_pin"] = axisX_pins.en;
    config["axis_x"] = axisX;

    json axisY;
    axisY["step_pin"] = axisY_pins.pul;
    axisY["dir_pin"] = axisY_pins.dir;
    axisY["ena_pin"] = axisY_pins.en;
    config["axis_y"] = axisY;

    json axisZ;
    axisZ["step_pin"] = axisZ_pins.pul;
    axisZ["dir_pin"] = axisZ_pins.dir;
    axisZ["ena_pin"] = axisZ_pins.en;
    config["axis_z"] = axisZ;

    // Guardar límites
    json limits;
    limits["x_init"] = limitX_pins.init;
    limits["x_end"] = limitX_pins.end;
    limits["y_init"] = limitY_pins.init;
    limits["y_end"] = limitY_pins.end;
    limits["z_init"] = limitZ_pins.init;
    limits["z_end"] = limitZ_pins.end;
    config["limits"] = limits;

    // Guardar beep
    config["beep_pin"] = BEEP_PIN;

    std::ofstream f(filename);
    f << std::setw(4) << config << std::endl;
    printf("Configuración guardada en %s\n", filename.c_str());
}

// Implementación de loadConfigJson: carga la configuración del motor desde un archivo JSON
bool Device_t::loadConfigJson(const std::string& filename) {
    using namespace nlohmann::json;

    std::ifstream f(filename);
    if (!f.is_open()) {
        printf("Error: No se pudo abrir el archivo de configuración %s\n", filename.c_str());
        return false;
    }

    json config;
    try {
        f >> config;
    } catch (json::parse_error& e) {
        printf("Error al parsear el archivo JSON: %s\n", e.what());
        return false;
    }

    // Cargar parámetros globales
    if (config.contains("microsteps")) {
        microsteps_ = config["microsteps"].get<int>();
        pulsesPerRev_ = PULSES_PER_REV * microsteps_;
    }
    if (config.contains("mm_per_rev")) {
        mm_per_rev_ = config["mm_per_rev"].get<int>();
    }
    if (config.contains("steps_per_mm")) {
        steps_per_mm_ = config["steps_per_mm"].get<int>();
    }

    // Cargar configuración por eje si existe
    if (config.contains("axis_x")) {
        axisX_pins.pul = config["axis_x"]["step_pin"].get<int>();
        axisX_pins.dir = config["axis_x"]["dir_pin"].get<int>();
        axisX_pins.en = config["axis_x"]["ena_pin"].get<int>();
    }
    if (config.contains("axis_y")) {
        axisY_pins.pul = config["axis_y"]["step_pin"].get<int>();
        axisY_pins.dir = config["axis_y"]["dir_pin"].get<int>();
        axisY_pins.en = config["axis_y"]["ena_pin"].get<int>();
    }
    if (config.contains("axis_z")) {
        axisZ_pins.pul = config["axis_z"]["step_pin"].get<int>();
        axisZ_pins.dir = config["axis_z"]["dir_pin"].get<int>();
        axisZ_pins.en = config["axis_z"]["ena_pin"].get<int>();
    }

    // Cargar límites si existen
    if (config.contains("limits")) {
        limitX_pins.init = config["limits"]["x_init"].get<int>();
        limitX_pins.end = config["limits"]["x_end"].get<int>();
        limitY_pins.init = config["limits"]["y_init"].get<int>();
        limitY_pins.end = config["limits"]["y_end"].get<int>();
        limitZ_pins.init = config["limits"]["z_init"].get<int>();
        limitZ_pins.end = config["limits"]["z_end"].get<int>();
    }

    // Cargar pin de beep si existe
    if (config.contains("beep_pin")) {
        beepPin_ = config["beep_pin"].get<int>();
        beepEnabled_ = true;
    }

    printf("Configuración cargada desde %s\n", filename.c_str());
    return true;
}

// Ejecuta la lógica principal del dispositivo
int Device_t::run(bool showVersion) {
    // Esta función ahora controla los 3 ejes
    printf("Iniciando secuencia Pick & Place 3 ejes...\n");

    // Mover eje X al límite inicial
    printf("Fase 1: Moviendo eje X al límite inicial...\n");
    while (!readLimit('x')) {
        moveMotor('x', true, 1);  // Mover en dirección positiva
    }
    moveMotor('x', false, 10); // Suave retroceso

    // Mover eje Y al límite inicial
    printf("Fase 2: Moviendo eje Y al límite inicial...\n");
    while (!readLimit('y')) {
        moveMotor('y', true, 1);
    }
    moveMotor('y', false, 10);

    // Mover eje Z al límite inicial
    printf("Fase 3: Moviendo eje Z al límite inicial...\n");
    while (!readLimit('z')) {
        moveMotor('z', true, 1);
    }
    moveMotor('z', false, 10);

    // Guardar configuración
    saveConfigJson("motor_config.json");

    printf("Secuencia completada. Todos los ejes en el origen.\n");
    return 0;
}

// Implementación de fillWhite (definida en el header como virtual/puure)
int Device_t::fillWhite() {
    if (oled_) {
        oled_->fillScreen(WHITE);
        return 0;
    }
    return -1;
}

// Declaraciones de funciones miembro (versiones legacy/unused)
int Device_t::moveMotor(bool direction, int steps) {
    // Por defecto mover eje X
    return moveMotor('x', direction, steps);
}

bool Device_t::readLimitMin() {
    // Leer límite inicial del eje X
    return readLimit('x');
}

bool Device_t::readLimitMax() {
    // Leer límite final del eje X (aún no implementado completamente)
    // Por ahora retornamos falso
    return false;
}

// Versión por consola
void Device_t::printVersion() const {
    printf("App v%s\n", VERSION);
#ifdef __aarch64__
    printf("Compilado para: ARM64 (aarch64)\n");
#elif defined(__arm__)
    printf("Compilado para: ARM (32 bits)\n");
#else
    printf("Compilado para: x86-64\n");
#endif
}