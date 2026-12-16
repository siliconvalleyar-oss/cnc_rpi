#ifndef OLED_HPP
#define OLED_HPP

#include <cstdint>
#include <string>
#include <vector>

// Dirección I2C típica para SSD1306
#define OLED_ADDR 0x3C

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

/**
 * Clase para manejar display OLED SSD1306 por I2C
 */
class OledDriver {
private:
    int i2c_fd;                         // File descriptor para I2C
    uint8_t buffer[OLED_WIDTH * OLED_PAGES];  // Buffer de pantalla
    
    // Fuente para caracteres (5x7)
    static const uint8_t font5x7[][5];
    
    // Métodos privados
    void write_command(uint8_t cmd);
    void write_data(uint8_t data);
    
public:
    /**
     * Constructor
     */
    OledDriver();
    
    /**
     * Destructor - cierra el dispositivo I2C
     */
    ~OledDriver();
    
    /**
     * Inicializa el display OLED
     * @return true si éxito, false en caso de error
     */
    bool init();
    
    /**
     * Limpia el buffer de pantalla
     */
    void clear();
    
    /**
     * Actualiza el display con el contenido del buffer
     */
    void update();
    
    /**
     * Dibuja un píxel en el buffer
     * @param x Coordenada X (0-127)
     * @param y Coordenada Y (0-63)
     * @param color true = encendido, false = apagado
     */
    void draw_pixel(uint8_t x, uint8_t y, bool color = true);
    
    /**
     * Dibuja una línea usando algoritmo de Bresenham
     * @param x0 Coordenada X inicial
     * @param y0 Coordenada Y inicial
     * @param x1 Coordenada X final
     * @param y1 Coordenada Y final
     * @param color true = encendido, false = apagado
     */
    void draw_line(uint8_t x0, uint8_t y0, uint8_t x1, uint8_t y1, bool color = true);
    
    /**
     * Dibuja un rectángulo
     * @param x Coordenada X superior izquierda
     * @param y Coordenada Y superior izquierda
     * @param w Ancho del rectángulo
     * @param h Alto del rectángulo
     * @param fill true = relleno, false = solo contorno
     * @param color true = encendido, false = apagado
     */
    void draw_rect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, bool fill = false, bool color = true);
    
    /**
     * Dibuja un círculo
     * @param x0 Centro X
     * @param y0 Centro Y
     * @param radius Radio
     * @param color true = encendido, false = apagado
     */
    void draw_circle(uint8_t x0, uint8_t y0, uint8_t radius, bool color = true);
    
    /**
     * Dibuja un carácter
     * @param x Coordenada X
     * @param y Coordenada Y
     * @param c Carácter a dibujar
     * @param size Tamaño (1=normal, 2=grande, etc.)
     * @param color true = encendido, false = apagado
     */
    void draw_char(uint8_t x, uint8_t y, char c, uint8_t size = 1, bool color = true);
    
    /**
     * Dibuja un string
     * @param x Coordenada X
     * @param y Coordenada Y
     * @param str String a dibujar
     * @param size Tamaño (1=normal, 2=grande, etc.)
     * @param color true = encendido, false = apagado
     */
    void draw_string(uint8_t x, uint8_t y, const char* str, uint8_t size = 1, bool color = true);
    
    /**
     * Dibuja un string (versión std::string)
     * @param x Coordenada X
     * @param y Coordenada Y
     * @param str String a dibujar
     * @param size Tamaño (1=normal, 2=grande, etc.)
     * @param color true = encendido, false = apagado
     */
    void draw_string(uint8_t x, uint8_t y, const std::string& str, uint8_t size = 1, bool color = true);

    /**
     * Print a string to the OLED display at the given position
     * @param str String to print
     * @param x X coordinate
     * @param y Y coordinate
     */
    void print(const char* str, uint8_t x, uint8_t y);
    
    /**
     * Invierte la pantalla
     * @param invert true = invertir, false = normal
     */
    void set_invert(bool invert);
    
    /**
     * Ajusta el contraste
     * @param contrast Valor de contraste (0-255)
     */
    void set_contrast(uint8_t contrast);
    
    /**
     * Enciende/apaga el display
     * @param on true = encendido, false = apagado
     */
    void set_power(bool on);
    
    /**
     * Obtiene el ancho del display
     */
    uint8_t get_width() const { return OLED_WIDTH; }
    
    /**
     * Obtiene el alto del display
     */
    uint8_t get_height() const { return OLED_HEIGHT; }
};

#endif // OLED_HPP
