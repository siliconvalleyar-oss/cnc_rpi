#include "st7920display.hpp"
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
// Fuente 5x7 ASCII imprimible (codigos 32..126). Cada caracter son 5 columnas.
// Cada byte es una columna; el bit 0 es la fila superior y el bit 6 la inferior.
// ---------------------------------------------------------------------------
static const uint8_t FONT5X7[95][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, // 32 space
    {0x00, 0x00, 0x5F, 0x00, 0x00}, // 33 !
    {0x00, 0x07, 0x00, 0x07, 0x00}, // 34 "
    {0x14, 0x7F, 0x14, 0x7F, 0x14}, // 35 #
    {0x24, 0x2A, 0x7F, 0x2A, 0x12}, // 36 $
    {0x23, 0x13, 0x08, 0x64, 0x62}, // 37 %
    {0x36, 0x49, 0x55, 0x22, 0x50}, // 38 &
    {0x00, 0x05, 0x03, 0x00, 0x00}, // 39 '
    {0x00, 0x1C, 0x22, 0x41, 0x00}, // 40 (
    {0x00, 0x41, 0x22, 0x1C, 0x00}, // 41 )
    {0x14, 0x08, 0x3E, 0x08, 0x14}, // 42 *
    {0x08, 0x08, 0x3E, 0x08, 0x08}, // 43 +
    {0x00, 0x50, 0x30, 0x00, 0x00}, // 44 ,
    {0x08, 0x08, 0x08, 0x08, 0x08}, // 45 -
    {0x00, 0x60, 0x60, 0x00, 0x00}, // 46 .
    {0x20, 0x10, 0x08, 0x04, 0x02}, // 47 /
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, // 48 0
    {0x00, 0x42, 0x7F, 0x40, 0x00}, // 49 1
    {0x42, 0x61, 0x51, 0x49, 0x46}, // 50 2
    {0x21, 0x41, 0x45, 0x4B, 0x31}, // 51 3
    {0x18, 0x14, 0x12, 0x7F, 0x10}, // 52 4
    {0x27, 0x45, 0x45, 0x45, 0x39}, // 53 5
    {0x3C, 0x4A, 0x49, 0x49, 0x30}, // 54 6
    {0x01, 0x71, 0x09, 0x05, 0x03}, // 55 7
    {0x36, 0x49, 0x49, 0x49, 0x36}, // 56 8
    {0x06, 0x49, 0x49, 0x29, 0x1E}, // 57 9
    {0x00, 0x36, 0x36, 0x00, 0x00}, // 58 :
    {0x00, 0x56, 0x36, 0x00, 0x00}, // 59 ;
    {0x00, 0x08, 0x14, 0x22, 0x41}, // 60 <
    {0x14, 0x14, 0x14, 0x14, 0x14}, // 61 =
    {0x41, 0x22, 0x14, 0x08, 0x00}, // 62 >
    {0x02, 0x01, 0x51, 0x09, 0x06}, // 63 ?
    {0x32, 0x49, 0x79, 0x41, 0x3E}, // 64 @
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, // 65 A
    {0x7F, 0x49, 0x49, 0x49, 0x36}, // 66 B
    {0x3E, 0x41, 0x41, 0x41, 0x22}, // 67 C
    {0x7F, 0x41, 0x41, 0x22, 0x1C}, // 68 D
    {0x7F, 0x49, 0x49, 0x49, 0x41}, // 69 E
    {0x7F, 0x09, 0x09, 0x09, 0x01}, // 70 F
    {0x3E, 0x41, 0x49, 0x49, 0x7A}, // 71 G
    {0x7F, 0x08, 0x08, 0x08, 0x7F}, // 72 H
    {0x00, 0x41, 0x7F, 0x41, 0x00}, // 73 I
    {0x20, 0x40, 0x41, 0x3F, 0x01}, // 74 J
    {0x7F, 0x08, 0x14, 0x22, 0x41}, // 75 K
    {0x7F, 0x40, 0x40, 0x40, 0x40}, // 76 L
    {0x7F, 0x02, 0x0C, 0x02, 0x7F}, // 77 M
    {0x7F, 0x04, 0x08, 0x10, 0x7F}, // 78 N
    {0x3E, 0x41, 0x41, 0x41, 0x3E}, // 79 O
    {0x7F, 0x09, 0x09, 0x09, 0x06}, // 80 P
    {0x3E, 0x41, 0x51, 0x21, 0x5E}, // 81 Q
    {0x7F, 0x09, 0x19, 0x29, 0x46}, // 82 R
    {0x46, 0x49, 0x49, 0x49, 0x31}, // 83 S
    {0x01, 0x01, 0x7F, 0x01, 0x01}, // 84 T
    {0x3F, 0x40, 0x40, 0x40, 0x3F}, // 85 U
    {0x1F, 0x20, 0x40, 0x20, 0x1F}, // 86 V
    {0x3F, 0x40, 0x38, 0x40, 0x3F}, // 87 W
    {0x63, 0x14, 0x08, 0x14, 0x63}, // 88 X
    {0x07, 0x08, 0x70, 0x08, 0x07}, // 89 Y
    {0x61, 0x51, 0x49, 0x45, 0x43}, // 90 Z
    {0x00, 0x7F, 0x41, 0x41, 0x00}, // 91 [
    {0x02, 0x04, 0x08, 0x10, 0x20}, // 92 backslash
    {0x00, 0x41, 0x41, 0x7F, 0x00}, // 93 ]
    {0x04, 0x02, 0x01, 0x02, 0x04}, // 94 ^
    {0x40, 0x40, 0x40, 0x40, 0x40}, // 95 _
    {0x00, 0x01, 0x02, 0x04, 0x00}, // 96 `
    {0x20, 0x54, 0x54, 0x54, 0x78}, // 97 a
    {0x7F, 0x48, 0x44, 0x44, 0x38}, // 98 b
    {0x38, 0x44, 0x44, 0x44, 0x20}, // 99 c
    {0x38, 0x44, 0x44, 0x48, 0x7F}, // 100 d
    {0x38, 0x54, 0x54, 0x54, 0x18}, // 101 e
    {0x08, 0x7E, 0x09, 0x01, 0x02}, // 102 f
    {0x0C, 0x52, 0x52, 0x52, 0x3E}, // 103 g
    {0x7F, 0x08, 0x04, 0x04, 0x78}, // 104 h
    {0x00, 0x44, 0x7D, 0x40, 0x00}, // 105 i
    {0x20, 0x40, 0x44, 0x3D, 0x00}, // 106 j
    {0x7F, 0x10, 0x28, 0x44, 0x00}, // 107 k
    {0x00, 0x41, 0x7F, 0x40, 0x00}, // 108 l
    {0x7C, 0x04, 0x18, 0x04, 0x78}, // 109 m
    {0x7C, 0x08, 0x04, 0x04, 0x78}, // 110 n
    {0x38, 0x44, 0x44, 0x44, 0x38}, // 111 o
    {0x7C, 0x14, 0x14, 0x14, 0x08}, // 112 p
    {0x08, 0x14, 0x14, 0x18, 0x7C}, // 113 q
    {0x7C, 0x08, 0x04, 0x04, 0x08}, // 114 r
    {0x48, 0x54, 0x54, 0x54, 0x20}, // 115 s
    {0x04, 0x3F, 0x44, 0x40, 0x20}, // 116 t
    {0x3C, 0x40, 0x40, 0x20, 0x7C}, // 117 u
    {0x1C, 0x20, 0x40, 0x20, 0x1C}, // 118 v
    {0x3C, 0x40, 0x30, 0x40, 0x3C}, // 119 w
    {0x44, 0x28, 0x10, 0x28, 0x44}, // 120 x
    {0x0C, 0x50, 0x50, 0x50, 0x3C}, // 121 y
    {0x44, 0x64, 0x54, 0x4C, 0x44}, // 122 z
    {0x00, 0x08, 0x36, 0x41, 0x00}, // 123 {
    {0x00, 0x00, 0x7F, 0x00, 0x00}, // 124 |
    {0x00, 0x41, 0x36, 0x08, 0x00}, // 125 }
    {0x10, 0x08, 0x08, 0x10, 0x08}  // 126 ~
};

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------
St7920Display::St7920Display(const char* chip, unsigned cs,
                             unsigned clk, unsigned data)
    : gpioFd_(-1), cs_line_(cs), clk_line_(clk), data_line_(data),
      chip_name_(chip), cs_active_low_(false)
{
    std::memset(fb_, 0, sizeof(fb_));
    std::memset(shadow_, 0, sizeof(shadow_));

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

    std::memset(fb_, 0, sizeof(fb_));
    std::memset(shadow_, 0, sizeof(shadow_));
    graphics_on_ = false;
    first_flush_ = true;
    display_on_  = true;
    cursor_col_  = 0;
    cursor_row_  = 0;
}

void St7920Display::clear() {
    // Solo limpia el buffer local; flush() envia los cambios al display.
    std::memset(fb_, 0, sizeof(fb_));
}

void St7920Display::blank() {
    // Dejar modo grafico apagado y volver a instrucciones basicas.
    // Tras flush() el display queda en modo basico con G=1; 0x30 pone G=0.
    if (graphics_on_) {
        sendCmd(0x30); delayUs(100);
        graphics_on_ = false;
    } else {
        sendCmd(0x30); delayUs(100);
    }
    sendCmd(0x01); delayUs(2000);   // limpiar DDRAM (pantalla en blanco)
    sendCmd(0x0C); delayUs(100);    // display ON, cursor OFF (basico)
    sendCmd(0x06); delayUs(100);

    std::memset(fb_, 0, sizeof(fb_));
    std::memset(shadow_, 0, sizeof(shadow_));
    first_flush_ = true;
    display_on_  = true;
    cursor_col_  = 0;
    cursor_row_  = 0;
}

void St7920Display::setCursor(uint8_t col, uint8_t row) {
    cursor_col_ = col;
    cursor_row_ = row;
}

void St7920Display::drawPixel(int x, int y) {
    if (x < 0 || x >= 128 || y < 0 || y >= 64) return;
    fb_[y * 16 + (x >> 3)] |= (uint8_t)(0x80u >> (x & 7));
}

void St7920Display::drawCharAt(int x, int y, char c) {
    unsigned char uc = (unsigned char)c;
    uint8_t idx = (uc >= 32 && uc <= 126) ? (uint8_t)(uc - 32) : 0;

    for (int col = 0; col < 5; ++col) {
        uint8_t column = FONT5X7[idx][col];
        for (int row = 0; row < 7; ++row) {
            if (column & (1u << row)) {
                drawPixel(x + col, y + row);
            }
        }
    }
}

void St7920Display::writeChar(char c) {
    drawCharAt(cursor_col_ * 6, cursor_row_ * 8, c);
    cursor_col_++;
    if (cursor_col_ >= 21) {
        cursor_col_ = 0;
        cursor_row_++;
        if (cursor_row_ >= 8) cursor_row_ = 7;
    }
}

void St7920Display::writeString(const std::string& str) {
    for (char c : str) writeChar(c);
}

void St7920Display::flush() {
    // Entrar en instrucciones extendidas con graficos ON.
    // 0x34: extended, G=0 | 0x36: extended, G=1 (no se cambian DL/RE/G a la vez)
    if (!graphics_on_) {
        sendCmd(0x34); delayUs(100);
        sendCmd(0x36); delayUs(100);
        graphics_on_ = true;
    } else {
        // Venimos de modo basico con G=1 (0x32): 0x36 solo cambia RE.
        sendCmd(0x36); delayUs(100);
    }

    if (first_flush_) {
        // Primera vez: escribir todo el GDRAM (128x64) para borrar residuos.
        for (int y = 0; y < 32; ++y) {
            sendCmd(0x80 | y);          // direccion vertical
            sendCmd(0x80);              // direccion horizontal = 0
            for (int i = 0; i < 16; ++i) sendData(fb_[y * 16 + i]);
            for (int i = 0; i < 16; ++i) sendData(fb_[(y + 32) * 16 + i]);
        }
        std::memcpy(shadow_, fb_, sizeof(fb_));
        first_flush_ = false;
    } else {
        // Enviar solo las palabras de 16 pixeles (2 bytes) que cambiaron.
        for (int row = 0; row < 64; ++row) {
            for (int h = 0; h < 8; ++h) {
                int off = row * 16 + h * 2;
                if (fb_[off] == shadow_[off] && fb_[off + 1] == shadow_[off + 1])
                    continue;

                uint8_t y  = (uint8_t)(row & 31);
                uint8_t hx = (uint8_t)(h | (row >= 32 ? 8 : 0));
                sendCmd(0x80 | y);
                sendCmd(0x80 | hx);
                sendData(fb_[off]);
                sendData(fb_[off + 1]);
                shadow_[off]     = fb_[off];
                shadow_[off + 1] = fb_[off + 1];
            }
        }
    }

    // Volver a modo basico manteniendo G=1 y asegurar display ON en modo basico.
    sendCmd(0x32); delayUs(100);   // basic, G=1
    sendCmd(0x0C); delayUs(100);   // display ON, cursor OFF (basico)
}

void St7920Display::backlightOn()  { /* HW, no controlable por SW */ }
void St7920Display::backlightOff() { /* HW, no controlable por SW */ }

void St7920Display::displayOn() {
    display_on_ = true;
    // Tras flush() estamos en modo basico (G=1 si hubo graficos).
    sendCmd(0x0C);
    delayUs(100);
}

void St7920Display::displayOff() {
    display_on_ = false;
    sendCmd(0x08);
    delayUs(100);
}

void St7920Display::delayUs(uint32_t us) {
    std::this_thread::sleep_for(std::chrono::microseconds(us));
}
