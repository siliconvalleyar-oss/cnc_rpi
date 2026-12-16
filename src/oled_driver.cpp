#include "oled.hpp"
#include <linux/i2c-dev.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <cstring>
#include <cmath>
#include <iostream>

// Fuente básica 5x7 (caracteres ASCII 32-57)
const uint8_t OledDriver::font5x7[][5] = {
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
    {0x06, 0x49, 0x49, 0x29, 0x1E}  // 57 9
};

OledDriver::OledDriver() : i2c_fd(-1) {
    memset(buffer, 0, sizeof(buffer));
}

OledDriver::~OledDriver() {
    if (i2c_fd >= 0) {
        close(i2c_fd);
    }
}

void OledDriver::write_command(uint8_t cmd) {
    uint8_t data[2] = {0x00, cmd};  // 0x00 = comando
    if (write(i2c_fd, data, 2) != 2) {
        std::cerr << "Error escribiendo comando I2C" << std::endl;
    }
}

void OledDriver::write_data(uint8_t data) {
    uint8_t buf[2] = {0x40, data};  // 0x40 = datos
    if (write(i2c_fd, buf, 2) != 2) {
        std::cerr << "Error escribiendo datos I2C" << std::endl;
    }
}

bool OledDriver::init() {
    // Abrir el bus I2C (intentar con bus 1 primero, luego bus 0)
    const char* i2c_devices[] = {"/dev/i2c-1", "/dev/i2c-0"};
    bool device_opened = false;
    
    for (int i = 0; i < 2; i++) {
        if ((i2c_fd = open(i2c_devices[i], O_RDWR)) >= 0) {
            device_opened = true;
            break;
        }
    }
    
    if (!device_opened) {
        std::cerr << "Error: No se pudo abrir el bus I2C. ¿Está habilitado I2C?" << std::endl;
        std::cerr << "Ejecuta: sudo raspi-config y habilita I2C en Interface Options" << std::endl;
        return false;
    }
    
    // Configurar dirección del dispositivo
    if (ioctl(i2c_fd, I2C_SLAVE, OLED_ADDR) < 0) {
        std::cerr << "Error: No se pudo configurar dirección I2C 0x" << std::hex << OLED_ADDR << std::endl;
        close(i2c_fd);
        return false;
    }
    
    // Secuencia de inicialización del SSD1306
    write_command(OLED_CMD_DISPLAY_OFF);
    write_command(OLED_CMD_SET_DISPLAY_CLK_DIV);
    write_command(0x80);
    write_command(OLED_CMD_SET_MULTIPLEX);
    write_command(0x3F);
    write_command(OLED_CMD_SET_DISPLAY_OFFSET);
    write_command(0x00);
    write_command(OLED_CMD_SET_START_LINE);
    write_command(OLED_CMD_SET_COM_PINS);
    write_command(0x12);
    write_command(OLED_CMD_SET_CONTRAST);
    write_command(0x7F);
    write_command(OLED_CMD_DISPLAY_ALL_ON_RESUME);
    write_command(OLED_CMD_NORMAL_DISPLAY);
    write_command(OLED_CMD_DEACTIVATE_SCROLL);
    write_command(OLED_CMD_SET_VCOM_DETECT);
    write_command(0x40);
    write_command(OLED_CMD_DISPLAY_ON);
    
    clear();
    update();
    
    return true;
}

void OledDriver::clear() {
    memset(buffer, 0, sizeof(buffer));
}

void OledDriver::update() {
    // Configurar dirección de columna y página
    write_command(OLED_CMD_COLUMN_ADDR);
    write_command(0);
    write_command(OLED_WIDTH - 1);
    write_command(OLED_CMD_PAGE_ADDR);
    write_command(0);
    write_command(OLED_PAGES - 1);
    
    // Enviar todo el buffer
    uint8_t data[OLED_WIDTH + 1];
    data[0] = 0x40;  // Byte de control para datos
    
    for (int page = 0; page < OLED_PAGES; page++) {
        for (int col = 0; col < OLED_WIDTH; col++) {
            data[col + 1] = buffer[col + page * OLED_WIDTH];
        }
        if (write(i2c_fd, data, OLED_WIDTH + 1) != OLED_WIDTH + 1) {
            std::cerr << "Error actualizando display" << std::endl;
        }
    }
}

void OledDriver::draw_pixel(uint8_t x, uint8_t y, bool color) {
    if (x >= OLED_WIDTH || y >= OLED_HEIGHT) return;
    
    uint8_t page = y / 8;
    uint8_t bit = y % 8;
    
    if (color) {
        buffer[x + page * OLED_WIDTH] |= (1 << bit);
    } else {
        buffer[x + page * OLED_WIDTH] &= ~(1 << bit);
    }
}

void OledDriver::draw_line(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, bool color) {
    // Algoritmo de línea de Bresenham
    int dx = abs(x1 - x0);
    int dy = -abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    
    while (true) {
        draw_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void OledDriver::draw_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, bool fill, bool color) {
    if (fill) {
        for (uint8_t i = x; i < x + w; i++) {
            for (uint8_t j = y; j < y + h; j++) {
                draw_pixel(i, j, color);
            }
        }
    } else {
        draw_line(x, y, x + w - 1, y, color);
        draw_line(x, y, x, y + h - 1, color);
        draw_line(x + w - 1, y, x + w - 1, y + h - 1, color);
        draw_line(x, y + h - 1, x + w - 1, y + h - 1, color);
    }
}

void OledDriver::draw_circle(uint8_t x0, uint8_t y0, uint8_t radius, bool color) {
    int x = radius;
    int y = 0;
    int err = 0;
    
    while (x >= y) {
        draw_pixel(x0 + x, y0 + y, color);
        draw_pixel(x0 + y, y0 + x, color);
        draw_pixel(x0 - y, y0 + x, color);
        draw_pixel(x0 - x, y0 + y, color);
        draw_pixel(x0 - x, y0 - y, color);
        draw_pixel(x0 - y, y0 - x, color);
        draw_pixel(x0 + y, y0 - x, color);
        draw_pixel(x0 + x, y0 - y, color);
        
        if (err <= 0) {
            y += 1;
            err += 2*y + 1;
        }
        if (err > 0) {
            x -= 1;
            err -= 2*x + 1;
        }
    }
}

void OledDriver::draw_char(uint8_t x, uint8_t y, char c, uint8_t size, bool color) {
    if (c < 32 || c > 57) return;  // Solo soporta espacio y 0-9 para este ejemplo
    
    uint8_t idx = c - 32;
    
    for (int col = 0; col < 5; col++) {
        uint8_t line = font5x7[idx][col];
        
        for (int row = 0; row < 7; row++) {
            if (line & (1 << row)) {
                for (int sx = 0; sx < size; sx++) {
                    for (int sy = 0; sy < size; sy++) {
                        draw_pixel(x + col * size + sx, y + row * size + sy, color);
                    }
                }
            }
        }
    }
}

void OledDriver::draw_string(uint8_t x, uint8_t y, const char* str, uint8_t size, bool color) {
    uint8_t current_x = x;
    
    while (*str) {
        draw_char(current_x, y, *str, size, color);
        current_x += 6 * size;  // 5 columnas + 1 de espacio
        str++;
        
        if (current_x + 6 * size > OLED_WIDTH) {
            break;  // Salir si excede el ancho
        }
    }
}

void OledDriver::draw_string(uint8_t x, uint8_t y, const std::string& str, uint8_t size, bool color) {
    draw_string(x, y, str.c_str(), size, color);
}

void OledDriver::set_invert(bool invert) {
    if (invert) {
        write_command(OLED_CMD_INVERT_DISPLAY);
    } else {
        write_command(OLED_CMD_NORMAL_DISPLAY);
    }
}

void OledDriver::set_contrast(uint8_t contrast) {
    write_command(OLED_CMD_SET_CONTRAST);
    write_command(contrast);
}

void OledDriver::set_power(bool on) {
    if (on) {
        write_command(OLED_CMD_DISPLAY_ON);
    } else {
        write_command(OLED_CMD_DISPLAY_OFF);
    }
}

void OledDriver::print(const char* str, uint8_t x, uint8_t y) {
    if (!str) return;
    draw_string(x, y, str, 1, true);
}
