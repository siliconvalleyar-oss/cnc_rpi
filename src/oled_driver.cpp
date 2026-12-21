#include "oled.hpp"
#include "pcf8574.hpp"
#include <linux/i2c-dev.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <time.h>
#include <cstring>
#include <cstdlib>
#include <cerrno>
#include <iostream>

// Fuente 5x7 ASCII imprimible (códigos 32..126). Cada carácter son 5 columnas.
// Cada byte es una columna; el bit 0 es la fila superior (y=0) y el bit 6 la inferior.
const uint8_t OledDriver::font5x7[95][5] = {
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

OledDriver::OledDriver()
    : i2c_fd(-1), pcf8574(nullptr) {
    memset(buffer, 0, sizeof(buffer));
}

OledDriver::OledDriver(const std::string& i2c_device, uint8_t i2c_address, uint8_t pcf8574_address)
    : i2c_fd(-1), pcf8574(nullptr) {
    memset(buffer, 0, sizeof(buffer));
    // Store parameters for init use if needed
    (void)i2c_device;
    (void)i2c_address;
    (void)pcf8574_address;
}

OledDriver::~OledDriver() {
    if (i2c_fd >= 0) {
        close(i2c_fd);
        i2c_fd = -1;
    }
    delete pcf8574;
    pcf8574 = nullptr;
}

// Escribe todos los bytes, reintentando con EINTR y escrituras parciales.
bool OledDriver::write_all(const uint8_t* data, size_t len) {
    if (i2c_fd < 0) return false;

    size_t sent = 0;
    int retries = 0;
    while (sent < len) {
        ssize_t n = write(i2c_fd, data + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) continue;
            // El dispositivo no respondió (NACK) o el bus falló.
            if (++retries > 3) return false;
            usleep(1000);
            continue;
        }
        if (n == 0) {
            if (++retries > 3) return false;
            continue;
        }
        sent += (size_t)n;
    }
    return true;
}

// Comando (byte de control 0x00).
bool OledDriver::write_command(uint8_t cmd) {
    uint8_t data[2] = {0x00, cmd};
    return write_all(data, sizeof(data));
}

// Dato suelto (byte de control 0x40).
bool OledDriver::write_data(uint8_t data) {
    uint8_t buf[2] = {0x40, data};
    return write_all(buf, sizeof(buf));
}

// Bloque de datos: 0x40 + hasta 32 bytes por transacción.
bool OledDriver::write_data_block(const uint8_t* data, size_t len) {
    // 16 bytes por transaccion: seguro para el FIFO del controlador I2C de Raspberry Pi.
    const size_t CHUNK = 16;
    uint8_t buf[CHUNK + 1];
    buf[0] = 0x40;

    size_t offset = 0;
    while (offset < len) {
        size_t n = len - offset;
        if (n > CHUNK) n = CHUNK;
        memcpy(buf + 1, data + offset, n);
        if (!write_all(buf, n + 1)) return false;
        offset += n;
    }
    return true;
}

bool OledDriver::init() {
    // Cerrar un descriptor anterior si lo hubiera.
    if (i2c_fd >= 0) {
        close(i2c_fd);
        i2c_fd = -1;
    }

    // Crear el expansor PCF8574 para control de pins DC y RES del SSD1306.
    // La direccion por defecto es 0x27 (jumper A0=A1=A2=GND).
    // Seguimos el patron del codigo de referencia LCDH4478_CFAH2004A_PCF8574
    try {
        pcf8574 = new PCF8574(OLED_I2C_DEV, PCF8574_ADDR);
        if (!pcf8574) {
            std::cerr << "OLED: PCF8574 creado nulo" << std::endl;
            return false;
        }
        // Inicializacion basica del PCF8574 (todos pines low, sin backlight)
        // Esto asegura un estado conocido antes de la secuencia OLED
        pcf8574->write(0x00);
        // Pequeña espera para estabilizacion (patron del codigo de referencia)
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = 50000L;  // 50 ms
        nanosleep(&ts, nullptr);
    } catch (const std::exception& e) {
        std::cerr << "OLED: no se pudo inicializar PCF8574 en " << OLED_I2C_DEV
                  << " 0x" << std::hex << (int)PCF8574_ADDR << std::dec
                  << ": " << e.what() << std::endl;
        pcf8574 = nullptr;
        return false;
    }

    // Espera de encendido del panel (SSD1306 necesita ~100 ms tras VDD).
    struct timespec ts;
    ts.tv_sec = 0;
    ts.tv_nsec = 100000000L;  // 100 ms
    nanosleep(&ts, nullptr);

    // Abrir el bus I2C. Se puede cambiar con -DOLED_I2C_DEV="/dev/i2c-0".
    const char* dev = OLED_I2C_DEV;
    i2c_fd = open(dev, O_RDWR);
    if (i2c_fd < 0) {
        i2c_fd = open("/dev/i2c-0", O_RDWR);
        dev = "/dev/i2c-0";
    }
    if (i2c_fd < 0) {
        std::cerr << "OLED: no se pudo abrir " << OLED_I2C_DEV << " ni /dev/i2c-0: "
                  << strerror(errno) << std::endl;
        std::cerr << "OLED: habilita I2C (sudo raspi-config > Interface Options > I2C) "
                  << "y agrega tu usuario al grupo i2c (sudo usermod -aG i2c $USER)." << std::endl;
        delete pcf8574;
        pcf8574 = nullptr;
        return false;
    }

    // Configurar el pin DC (Data/Command) del SSD1306 mediante el PCF8574.
    // El PCF8574 pin 0 se usa para DC: 0 = comando, 1 = datos.
    // Inicializar con DC = 0 (modo comando) antes de la secuencia de inicializacion.
    if (pcf8574) {
        pcf8574->write(0x00);  // Todos los pines inicializados a bajo
        // Set DC pin to 0 (command mode) - pin 0 of PCF8574
        // Bit 0 = 0x01 would set pin 0 high; we write 0x00 to keep it low
        // Actually, we need to set pin 0 specifically. Let me use the write function.
        // The PCF8574 write sets all 8 pins. To set pin 0 low: write(0x00) keeps all low.
        // To set pin 0 high: write(0x01)
        // For the init sequence, we start with DC low (command mode).
        pcf8574->write(0x00);  // DC = 0 (command mode)
    }

    // Secuencia de inicialización SSD1306 (incluye bomba de carga interna).
    const uint8_t init_seq[] = {
        OLED_CMD_DISPLAY_OFF,          // 0xAE
        OLED_CMD_SET_DISPLAY_CLK_DIV, 0x80,
        OLED_CMD_SET_MULTIPLEX, 0x3F,  // 64 líneas
        OLED_CMD_SET_DISPLAY_OFFSET, 0x00,
        0x40,                          // start line 0
        OLED_CMD_CHARGE_PUMP, 0x14,    // bomba de carga interna ON (sin esto no enciende)
        OLED_CMD_MEMORY_MODE, 0x00,    // direccionamiento horizontal
        OLED_CMD_SEGMENT_REMAP,        // 0xA1: SEG0 = columna 127
        OLED_CMD_COM_SCAN_DEC,         // 0xC8: escaneo COM de abajo hacia arriba
        OLED_CMD_SET_COM_PINS, 0x12,
        OLED_CMD_SET_CONTRAST, 0x7F,
        OLED_CMD_SET_PRECHARGE, 0xF1,
        OLED_CMD_SET_VCOM_DETECT, 0x30,
        OLED_CMD_DISPLAY_ALL_ON_RESUME,// 0xA4: usar contenido de RAM
        OLED_CMD_NORMAL_DISPLAY,       // 0xA6
        OLED_CMD_DEACTIVATE_SCROLL,    // 0x2E
        OLED_CMD_DISPLAY_ON            // 0xAF
    };

    // Probar las dos direcciones habituales del SSD1306: 0x3C y 0x3D.
    const uint8_t addr_candidates[] = {OLED_ADDR, 0x3D};
    bool ok = false;
    uint8_t used_addr = OLED_ADDR;

    for (size_t a = 0; a < sizeof(addr_candidates); a++) {
        used_addr = addr_candidates[a];
        if (ioctl(i2c_fd, I2C_SLAVE, used_addr) < 0) {
            std::cerr << "OLED: ioctl I2C_SLAVE 0x" << std::hex << (int)used_addr << std::dec
                      << " fallo en " << dev << ": " << strerror(errno) << std::endl;
            continue;
        }
        ok = true;
        for (size_t i = 0; i < sizeof(init_seq); i++) {
            if (!write_command(init_seq[i])) {
                ok = false;
                break;
            }
        }
        if (ok) break;
        std::cerr << "OLED: sin respuesta (ACK) en direccion 0x" << std::hex
                  << (int)used_addr << std::dec << " de " << dev << std::endl;
    }

    if (!ok) {
        std::cerr << "OLED: no responde ningun dispositivo en 0x3C ni 0x3D en " << dev
                  << ": " << strerror(errno) << std::endl;
        std::cerr << "OLED: revisa SDA=GPIO2 (pin 3), SCL=GPIO3 (pin 5), VCC=3.3V y GND; "
                  << "ejecuta: i2cdetect -y 1" << std::endl;
        close(i2c_fd);
        i2c_fd = -1;
        delete pcf8574;
        pcf8574 = nullptr;
        return false;
    }

    // Configurar el pin DC a modo datos despues de la inicializacion.
    // La secuencia de init ya estableció el modo correcto, pero aseguramos el estado.
    if (pcf8574) {
        // After init, set DC = 1 (dato) para operaciones normales
        // Pin 0 = 0x01 para alto, 0x00 para bajo
        pcf8574->write(0x01);  // DC = 1 (dato) para escribir en la pantalla
    }

    // Espera de estabilización tras encender el panel.
    ts.tv_sec = 0;
    ts.tv_nsec = 100000000L;  // 100 ms
    nanosleep(&ts, nullptr);

    clear();
    update();
    std::cerr << "OLED: inicializado en " << dev << " direccion 0x"
              << std::hex << (int)used_addr << std::dec << std::endl;
    return true;
}

void OledDriver::clear() {
    memset(buffer, 0, sizeof(buffer));
}

void OledDriver::update() {
    if (i2c_fd < 0) return;

    // Ventana completa: columnas 0..127, páginas 0..7.
    if (!write_command(OLED_CMD_COLUMN_ADDR) ||
        !write_command(0) ||
        !write_command(OLED_WIDTH - 1) ||
        !write_command(OLED_CMD_PAGE_ADDR) ||
        !write_command(0) ||
        !write_command(OLED_PAGES - 1)) {
        std::cerr << "OLED: error configurando ventana de pantalla" << std::endl;
        return;
    }

    // Enviar los 1024 bytes del buffer en bloques (control 0x40 + datos).
    if (!write_data_block(buffer, sizeof(buffer))) {
        std::cerr << "OLED: error enviando buffer de pantalla" << std::endl;
    }
}

void OledDriver::draw_pixel(uint8_t x, uint8_t y, bool color) {
    if (x >= OLED_WIDTH || y >= OLED_HEIGHT) return;

    uint8_t page = y / 8;
    uint8_t bit = y % 8;

    if (color) {
        buffer[x + page * OLED_WIDTH] |= (uint8_t)(1u << bit);
    } else {
        buffer[x + page * OLED_WIDTH] &= (uint8_t)~(1u << bit);
    }
}

void OledDriver::draw_line(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, bool color) {
    // Algoritmo de línea de Bresenham.
    int dx = abs((int)x1 - (int)x0);
    int dy = -abs((int)y1 - (int)y0);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;

    while (true) {
        draw_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 = (uint8_t)(x0 + sx);
        }
        if (e2 <= dx) {
            err += dx;
            y0 = (uint8_t)(y0 + sy);
        }
    }
}

void OledDriver::draw_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, bool fill, bool color) {
    if (w == 0 || h == 0) return;

    if (fill) {
        for (int i = x; i < (int)x + w; i++) {
            for (int j = y; j < (int)y + h; j++) {
                draw_pixel((uint8_t)i, (uint8_t)j, color);
            }
        }
    } else {
        draw_line(x, y, (uint8_t)(x + w - 1), y, color);
        draw_line(x, y, x, (uint8_t)(y + h - 1), color);
        draw_line((uint8_t)(x + w - 1), y, (uint8_t)(x + w - 1), (uint8_t)(y + h - 1), color);
        draw_line(x, (uint8_t)(y + h - 1), (uint8_t)(x + w - 1), (uint8_t)(y + h - 1), color);
    }
}

void OledDriver::draw_circle(uint8_t x0, uint8_t y0, uint8_t radius, bool color) {
    int x = radius;
    int y = 0;
    int err = 0;

    while (x >= y) {
        draw_pixel((uint8_t)(x0 + x), (uint8_t)(y0 + y), color);
        draw_pixel((uint8_t)(x0 + y), (uint8_t)(y0 + x), color);
        draw_pixel((uint8_t)(x0 - y), (uint8_t)(y0 + x), color);
        draw_pixel((uint8_t)(x0 - x), (uint8_t)(y0 + y), color);
        draw_pixel((uint8_t)(x0 - x), (uint8_t)(y0 - y), color);
        draw_pixel((uint8_t)(x0 - y), (uint8_t)(y0 - x), color);
        draw_pixel((uint8_t)(x0 + y), (uint8_t)(y0 - x), color);
        draw_pixel((uint8_t)(x0 + x), (uint8_t)(y0 - y), color);

        if (err <= 0) {
            y += 1;
            err += 2 * y + 1;
        }
        if (err > 0) {
            x -= 1;
            err -= 2 * x + 1;
        }
    }
}

void OledDriver::draw_char(uint8_t x, uint8_t y, char c, uint8_t size, bool color) {
    // Fuente ASCII imprimible 32..126. Caracteres fuera de rango -> espacio.
    unsigned char uc = (unsigned char)c;
    uint8_t idx = 0;
    if (uc >= 32 && uc <= 126) {
        idx = (uint8_t)(uc - 32);
    } else {
        idx = 0;  // espacio
    }

    if (size == 0) size = 1;

    for (int col = 0; col < 5; col++) {
        uint8_t column = font5x7[idx][col];
        for (int row = 0; row < 7; row++) {
            if (column & (1u << row)) {
                for (int sx = 0; sx < size; sx++) {
                    for (int sy = 0; sy < size; sy++) {
                        draw_pixel((uint8_t)(x + col * size + sx),
                                   (uint8_t)(y + row * size + sy), color);
                    }
                }
            }
        }
    }
}

void OledDriver::draw_string(uint8_t x, uint8_t y, const char* str, uint8_t size, bool color) {
    if (!str) return;
    if (size == 0) size = 1;

    int current_x = x;
    while (*str) {
        if (current_x + 6 * size > OLED_WIDTH) break;
        draw_char((uint8_t)current_x, y, *str, size, color);
        current_x += 6 * size;  // 5 columnas + 1 de espacio
        str++;
    }
}

void OledDriver::draw_string(uint8_t x, uint8_t y, const std::string& str, uint8_t size, bool color) {
    draw_string(x, y, str.c_str(), size, color);
}

void OledDriver::print(const char* str, uint8_t x, uint8_t y) {
    if (!str) return;
    draw_string(x, y, str, 1, true);
}

void OledDriver::print_row(const char* str, uint8_t row) {
    if (row >= OLED_PAGES) return;
    print(str, 0, (uint8_t)(row * 8));
}

void OledDriver::clear_row(uint8_t row) {
    if (row >= OLED_PAGES) return;
    // Borra solo la banda de 8 píxeles de esta fila.
    memset(buffer + row * OLED_WIDTH, 0, OLED_WIDTH);
}

void OledDriver::set_invert(bool invert) {
    write_command(invert ? OLED_CMD_INVERT_DISPLAY : OLED_CMD_NORMAL_DISPLAY);
}

void OledDriver::set_contrast(uint8_t contrast) {
    write_command(OLED_CMD_SET_CONTRAST);
    write_command(contrast);
}

void OledDriver::set_power(bool on) {
    write_command(on ? OLED_CMD_DISPLAY_ON : OLED_CMD_DISPLAY_OFF);
}

void OledDriver::set_dc_command(bool is_command) {
    if (!pcf8574) return;
    // Pin 0 del PCF8574: 0 = comando, 1 = datos
    if (is_command) {
        pcf8574->write(0x00);  // DC = 0 (comando)
    } else {
        pcf8574->write(0x01);  // DC = 1 (dato)
    }
}

void OledDriver::reset_display() {
    if (!pcf8574) return;
    // Pulso de reset: poner pin 1 alto por 10ms, luego bajo
    pcf8574->write(0x02);  // Pin 1 alto (reset active)
    struct timespec ts;
    ts.tv_sec = 0;
    ts.tv_nsec = 10000000L;  // 10 ms
    nanosleep(&ts, nullptr);
    pcf8574->write(0x00);  // Pin 1 bajo (reset inactive)
}
