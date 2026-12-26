#ifndef ST7920_LCD_HPP
#define ST7920_LCD_HPP

#include <cstdint>

// Pantalla grafica 128x64 con controlador ST7920 (RepRapDiscount Full Graphic
// Smart Controller) en modo texto 16 columnas x 4 filas (fuente 8x16).
// Interfaz serie SPI por software usando gpio_hal (MOSI, SCLK y CS).
class St7920Lcd {
public:
    static const int ROWS = 4;
    static const int COLS = 16;

    St7920Lcd();
    ~St7920Lcd();

    // Configura los pines como salida e inicializa el controlador.
    bool init(int pin_sck, int pin_mosi, int pin_cs);

    // Libera pines (CS en alto, pines en bajo).
    void shutdown();

    bool ready() const { return ready_; }

    // Vacia el buffer local de pantalla (no envia al display hasta update()).
    void clear();

    // Escribe una fila 0..3. El texto se recorta/pad a 16 caracteres.
    void write_row(int row, const char* text);

    // Envia solo las filas que cambiaron al controlador.
    void update();

private:
    int sck_;
    int mosi_;
    int cs_;
    bool ready_;
    char rows_[ROWS][COLS + 1];
    char shown_[ROWS][COLS + 1];

    void spi_write_byte(uint8_t value);
    void send_byte(uint8_t value, bool rs);
    void send_cmd(uint8_t cmd);
};

#endif // ST7920_LCD_HPP
