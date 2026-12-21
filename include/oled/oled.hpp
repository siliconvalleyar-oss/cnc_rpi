#ifndef OLED_HPP
#define OLED_HPP

#include <cstdint>
#include <cstddef>
#include <string>

// Dirección I2C típica para SSD1306
#define OLED_ADDR 0x3C
// Dispositivo I2C por defecto (Raspberry Pi)
#define OLED_I2C_DEV "/dev/i2c-1"

// PCF8574 dirección por defecto (jumper A0=A1=A2=GND)
#define PCF8574_ADDR 0x27

#include "pcf8574.hpp"

// Tamaño del display
#define OLED_WIDTH 128
#define OLED_HEIGHT 64
#define OLED_PAGES 8  // 64/8 = 8 páginas

// Comandos SSD1306
#define OLED_CMD_SET_CONTRAST 0x81
#define OLED_CMD_DISPLAY_ALL_ON_RESUME 0xA4
#define OLED_CMD_DISPLAY_ALL_ON 0xA5
#define OLED_CMD_NORMAL_DISPLAY 0xA6
#define OLED_CMD_INVERT_DISPLAY 0xA7
#define OLED_CMD_DISPLAY_OFF 0xAE
#define OLED_CMD_DISPLAY_ON 0xAF
#define OLED_CMD_SET_DISPLAY_OFFSET 0xD3
#define OLED_CMD_SET_COM_PINS 0xDA
#define OLED_CMD_SET_VCOM_DETECT 0xDB
#define OLED_CMD_SET_DISPLAY_CLK_DIV 0xD5
#define OLED_CMD_SET_PRECHARGE 0xD9
#define OLED_CMD_SET_MULTIPLEX 0xA8
#define OLED_CMD_SET_LOW_COLUMN 0x00
#define OLED_CMD_SET_HIGH_COLUMN 0x10
#define OLED_CMD_SET_START_LINE 0x40
#define OLED_CMD_MEMORY_MODE 0x20
#define OLED_CMD_COLUMN_ADDR 0x21
#define OLED_CMD_PAGE_ADDR 0x22
#define OLED_CMD_DEACTIVATE_SCROLL 0x2E
#define OLED_CMD_CHARGE_PUMP 0x8D
#define OLED_CMD_SEGMENT_REMAP 0xA1
#define OLED_CMD_COM_SCAN_DEC 0xC8

/**
 * Clase para manejar display OLED SSD1306 por I2C, con control PCF8574.
 * Todas las coordenadas de texto son en píxeles (x, y).
 * Una fila de texto ocupa 8 píxeles de alto y 6 de ancho por carácter
 * (fuente 5x7 + 1 columna de separación): 21 caracteres x 8 filas.
 * El expansor PCF8574 controla los pines DC (datos/comando) y RES (reset)
 * del SSD1306, mientras que la comunicación I2C es directa por /dev/i2c-N.
 */
class OledDriver {
private:
    int i2c_fd;                               // Descriptor I2C (abierto en init)
    PCF8574* pcf8574;                         // Expansor I2C PCF8574 para control de pins DC y RES del SSD1306
    uint8_t buffer[OLED_WIDTH * OLED_PAGES];  // Buffer de pantalla (1024 bytes)

    // Fuente ASCII imprimible (32..126), 5 columnas x 7 filas por carácter
    static const uint8_t font5x7[][5];

    // Métodos privados
    bool write_command(uint8_t cmd);
    bool write_data(uint8_t data);
    bool write_data_block(const uint8_t* data, size_t len);
    bool write_all(const uint8_t* data, size_t len);
    void set_dc_command(bool is_command);
    void reset_display();

public:
    OledDriver();
    OledDriver(const std::string& i2c_device, uint8_t i2c_address, uint8_t pcf8574_address = PCF8574_ADDR);
    ~OledDriver();

    // Inicializa el display. Crea el PCF8574 para control de pins y abre I2C para SSD1306.
    bool init();

    // Limpia el buffer de pantalla (no escribe en el hardware hasta update()).
    void clear();

    // Envía el buffer completo al display por bloques.
    void update();

    // Dibuja un píxel en el buffer.
    void draw_pixel(uint8_t x, uint8_t y, bool color = true);

    // Dibuja una línea (Bresenham).
    void draw_line(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, bool color = true);

    // Dibuja un rectángulo (relleno o contorno).
    void draw_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, bool fill = false, bool color = true);

    // Dibuja un círculo.
    void draw_circle(uint8_t x0, uint8_t y0, uint8_t radius, bool color = true);

    // Dibuja un carácter en (x, y) en píxeles.
    void draw_char(uint8_t x, uint8_t y, char c, uint8_t size = 1, bool color = true);

    // Dibuja una cadena en (x, y) en píxeles.
    void draw_string(uint8_t x, uint8_t y, const char* str, uint8_t size = 1, bool color = true);
    void draw_string(uint8_t x, uint8_t y, const std::string& str, uint8_t size = 1, bool color = true);

    // Imprime texto en píxeles (x, y). Añade al buffer; requiere update().
    void print(const char* str, uint8_t x, uint8_t y);

    // Imprime texto en una fila lógica 0..7 (y = fila * 8).
    void print_row(const char* str, uint8_t row);

    // Borra solamente una fila lógica 0..7.
    void clear_row(uint8_t row);

    // Invierte la pantalla.
    void set_invert(bool invert);

    // Ajusta el contraste (0-255).
    void set_contrast(uint8_t contrast);

    // Enciende/apaga el display.
    void set_power(bool on);

    uint8_t get_width() const { return OLED_WIDTH; }
    uint8_t get_height() const { return OLED_HEIGHT; }
};

#endif // OLED_HPP
