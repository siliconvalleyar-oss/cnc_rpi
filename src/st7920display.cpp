#include "st7920display.h"
#include <stdexcept>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <unistd.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#include <chrono>
#include <thread>
#include <iostream>

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------
St7920Display::St7920Display(const char* chip, unsigned cs,
                             unsigned clk, unsigned data)
    : gpioFd_(-1), cs_line_(cs), clk_line_(clk), data_line_(data),
      chip_name_(chip), cs_active_low_(false)
{
    if (!initGpio(chip, cs, clk, data)) {
        throw std::runtime_error(
            std::string("Failed to initialize ST7920 GPIO on ") + chip);
    }
    // Estado inicial seguro: CS inactivo, CLK bajo, DATA bajo.
    // Usar los setters (que ya aplican la polaridad de CS).
    setCs(false);
    setClk(false);
    setData(false);
    delayUs(40000);   // > 40 ms de power-on (mismo valor que st7920.py)
}

St7920Display::~St7920Display() {
    if (gpioFd_ >= 0) {
        try {
            setCs(false);   // CS inactivo
            setClk(false);
            setData(false);
        } catch (...) {}
        ::close(gpioFd_);
        gpioFd_ = -1;
    }
}

// ---------------------------------------------------------------------------
// Init GPIO — con OUTPUT_VALUES iniciales para evitar glitches
// ---------------------------------------------------------------------------
bool St7920Display::initGpio(const char* chip, unsigned cs,
                             unsigned clk, unsigned data)
{
    int fd = ::open(chip, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        std::cerr << "Warning: Failed to open GPIO chip " << chip
                  << ": " << strerror(errno) << std::endl;
        return false;
    }

    struct gpio_v2_line_request req;
    std::memset(&req, 0, sizeof(req));
    req.offsets[0] = cs;
    req.offsets[1] = clk;
    req.offsets[2] = data;
    req.num_lines = 3;
    req.event_buffer_size = 0;
    std::strncpy(req.consumer, "st7920", sizeof(req.consumer) - 1);

    // Todas las líneas como OUTPUT
    req.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;

    // Valores iniciales atómicos: CS inactivo (según polaridad), CLK=0, DATA=0.
    // Bit 0 = CS, bit 1 = CLK, bit 2 = DATA (según el orden de offsets[]).
    // Con cs_active_low_=false -> inactivo = LOW = 0.
    // Con cs_active_low_=true  -> inactivo = HIGH = 1.
    req.config.num_attrs = 1;
    req.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_OUTPUT_VALUES;
    req.config.attrs[0].attr.values = cs_active_low_ ? 1u : 0u;
    req.config.attrs[0].mask = 0x7;   // aplica a las 3 líneas

    int rc = ::ioctl(fd, GPIO_V2_GET_LINE_IOCTL, &req);
    int err = errno;
    ::close(fd);   // el chip fd ya no hace falta; req.fd es el nuestro
    if (rc < 0) {
        errno = err;
        std::cerr << "Warning: GPIO request failed: " << strerror(errno)
                  << std::endl;
        return false;
    }

    gpioFd_ = req.fd;
    cs_line_   = cs;
    clk_line_  = clk;
    data_line_ = data;
    chip_name_ = chip;

    std::cerr << "Info: ST7920 GPIO initialized on " << chip
              << " CS=" << cs << " CLK=" << clk << " DATA=" << data
              << " cs_active_low=" << cs_active_low_ << std::endl;
    return true;
}

// ---------------------------------------------------------------------------
// Escritura de UN solo pin (no toca los otros dos) — FIX crítico
// ---------------------------------------------------------------------------
void St7920Display::setPin(unsigned index, bool value) {
    if (gpioFd_ < 0) return;

    struct gpio_v2_line_values values;
    std::memset(&values, 0, sizeof(values));
    // IMPORTANTE: mask/bits usan el INDICE dentro del request (0=CS, 1=CLK, 2=DATA),
    // NO el numero de GPIO (8, 10, 11). El kernel valida mask contra num_lines.
    values.mask = 1u << index;
    values.bits = value ? (1u << index) : 0u;

    int rc = ::ioctl(gpioFd_, GPIO_V2_LINE_SET_VALUES_IOCTL, &values);
    if (rc < 0) {
        std::cerr << "Warning: setPin(index=" << index << ") failed: "
                  << strerror(errno) << std::endl;
    }
}

// ---------------------------------------------------------------------------
// Setters — solo escriben SU pin, respetando el estado de los demás
// ---------------------------------------------------------------------------
void St7920Display::setCs(bool state) {
    // state=true -> CS activo. Con cs_active_low_=false, fisicamente HIGH.
    bool phys = cs_active_low_ ? !state : state;
    setPin(0, phys);   // CS = offsets[0] = indice 0
}

void St7920Display::setClk(bool state)  { setPin(1, state); }  // CLK = offsets[1] = indice 1
void St7920Display::setData(bool state) { setPin(2, state); }  // DATA = offsets[2] = indice 2

// ---------------------------------------------------------------------------
// Protocolo ST7920 modo serie — idéntico al st7920.py que funciona
// ---------------------------------------------------------------------------
void St7920Display::sendByteMSBfirst(uint8_t b) {
    for (int i = 7; i >= 0; --i) {
        bool bit_val = (b >> i) & 1;
        setData(bit_val);
        delayUs(T_HALF_US);     // <-- FIX: faltaba este delay en el original
        setClk(true);
        delayUs(T_HALF_US);
        setClk(false);
        delayUs(T_HALF_US);
    }
}

void St7920Display::sendFrame(uint8_t sync, uint8_t payload) {
    setCs(true);
    delayUs(T_HALF_US);

    sendByteMSBfirst(sync);                    // 0xF8 = cmd, 0xFA = data
    sendByteMSBfirst(payload & 0xF0);          // nibble alto
    sendByteMSBfirst((payload << 4) & 0xF0);   // nibble bajo

    delayUs(T_HALF_US);
    setCs(false);
    delayUs(80);                               // >= 72 µs entre operaciones
}

void St7920Display::sendCmd(uint8_t payload)  { sendFrame(0xF8, payload); }
void St7920Display::sendData(uint8_t payload) { sendFrame(0xFA, payload); }

// ---------------------------------------------------------------------------
// API de alto nivel
// ---------------------------------------------------------------------------
void St7920Display::init() {
    delayUs(10000);              // + 40 ms del constructor = 50 ms total
    sendCmd(0x30); delayUs(10000);   // wake-up x3
    sendCmd(0x30); delayUs(100);
    sendCmd(0x30); delayUs(100);
    sendCmd(0x0C); delayUs(100);     // display ON, cursor OFF, blink OFF
    sendCmd(0x01); delayUs(2000);    // clear (>= 1.6 ms)
    sendCmd(0x06); delayUs(100);     // entry mode: inc, no shift
}

void St7920Display::clear() {
    sendCmd(0x01);
    delayUs(2000);
}

void St7920Display::clearFull() {
    // 1) Limpiar la capa de texto (DDRAM).
    sendCmd(0x01);
    delayUs(2000);

    // 2) Pasar a instrucciones extendidas y activar modo grafico.
    //    Datasheet: cambiar RE y G en comandos separados.
    sendCmd(0x34); delayUs(100);
    sendCmd(0x36); delayUs(100);

    // 3) Escribir 0 en todo el GDRAM (128x64 = 1024 bytes).
    //    Cada direccion vertical (0..31) cubre dos filas (y e y+32).
    //    Con direccion horizontal 0, se escriben 32 bytes = 16 palabras
    //    de 16 bits: 8 para la fila superior y 8 para la inferior.
    for (uint8_t y = 0; y < 32; ++y) {
        sendCmd(0x80 | y);      // direccion vertical
        sendCmd(0x80);          // direccion horizontal = 0
        for (int i = 0; i < 32; ++i)
            sendData(0x00);
    }

    // 4) Volver a modo texto (G=0 y luego RE=0), display ON sin cursor
    //    y limpiar de nuevo el DDRAM por seguridad.
    sendCmd(0x34); delayUs(100);   // G = 0 (grafico apagado)
    sendCmd(0x30); delayUs(100);   // instrucciones basicas
    sendCmd(0x0C); delayUs(100);   // display ON, cursor OFF, blink OFF
    sendCmd(0x01); delayUs(2000);  // limpiar DDRAM
    sendCmd(0x06); delayUs(100);   // entry mode: inc, no shift
}

void St7920Display::setCursor(uint8_t col, uint8_t row) {
    static constexpr uint8_t DDRAM_BASE[4] = {0x80, 0x90, 0x88, 0x98};
    row &= 3;
    col &= 0x0F;   // columna de caracter, 0..15
    // Cada direccion DDRAM contiene 2 caracteres: col debe ser par.
    sendCmd(DDRAM_BASE[row] | (col / 2));
}

void St7920Display::writeChar(char c) {
    sendData(static_cast<uint8_t>(c));
}

void St7920Display::writeString(const std::string& str) {
    for (char c : str) writeChar(c);
}

void St7920Display::backlightOn()  { /* HW, no controlable por SW */ }
void St7920Display::backlightOff() { /* HW, no controlable por SW */ }

void St7920Display::displayOn()  { sendCmd(0x0C); }
void St7920Display::displayOff() { sendCmd(0x08); }

void St7920Display::delayUs(uint32_t us) {
    std::this_thread::sleep_for(std::chrono::microseconds(us));
}
