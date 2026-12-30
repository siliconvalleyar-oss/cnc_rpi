#ifndef ST7920DISPLAY_HPP
#define ST7920DISPLAY_HPP

#include "display.hpp"
#include <cstdint>
#include <string>

// Platform-aware default GPIO pins for ST7920 display
// CS/RS, CLK/SCLK, DATA/SID
// Defaults are for Raspberry Pi; override for BeagleBone Black via defines

#if defined(GPIO_PLATFORM) && GPIO_PLATFORM == GPIO_PLATFORM_BBC
    // === BeagleBone Black default pins (GPIO offsets) ===
    // ST7920 typically used in expansion header or cape.
    // Default BBB pin mapping (may be overridden in cnc.conf):
    static constexpr const char* DEFAULT_CHIP = "/dev/gpiochip0";
    static constexpr unsigned DEFAULT_CS_PIO   = 8;   // GPIO8  -> LCD pin 4 (RS/CS)
    static constexpr unsigned DEFAULT_CLK_PIO  = 13;  // GPIO13 -> LCD pin 6 (EN/SCLK)
    static constexpr unsigned DEFAULT_DATA_PIO = 11;  // GPIO11 -> LCD pin 5 (RW/SID)
#else
    // === Raspberry Pi default pins ===
    static constexpr const char* DEFAULT_CHIP = "/dev/gpiochip0";
    static constexpr unsigned DEFAULT_CS_PIO   = 9;   // GPIO 9  -> LCD pin 4 (RS/CS)
    static constexpr unsigned DEFAULT_CLK_PIO  = 11;  // GPIO 11 -> LCD pin 6 (EN/SCLK)
    static constexpr unsigned DEFAULT_DATA_PIO = 10;  // GPIO 10 -> LCD pin 5 (RW/SID)
#endif

class St7920Display : public Display {
public:
    St7920Display(const char* chip = DEFAULT_CHIP,
                  unsigned cs   = DEFAULT_CS_PIO,
                  unsigned clk  = DEFAULT_CLK_PIO,
                  unsigned data = DEFAULT_DATA_PIO);
    ~St7920Display() override;

    // Modo grafico con fuente 5x7 propia: 21 columnas x 8 filas.
    int getWidth()  const override { return 21; }
    int getHeight() const override { return 8; }
    int getCellWidth() const override { return 1; }
    std::string getModel() const override { return "ST7920-128x64"; }

    void init()       override;
    void clear()      override;
    void setCursor(uint8_t col, uint8_t row) override;
    void writeChar(char c) override;
    void writeString(const std::string& str) override;
    void backlightOn()  override;
    void backlightOff() override;
    void displayOn()    override;
    void displayOff()   override;

    // Envia al display el contenido del buffer (solo las zonas cambiadas).
    void flush();

    // Limpieza rapida: apaga la capa grafica y limpia la capa de texto.
    // Deja la pantalla en blanco sin escribir 1024 bytes en GDRAM (~2 ms).
    void blank();

private:
    int gpioFd_ = -1;
    unsigned cs_line_   = DEFAULT_CS_PIO;
    unsigned clk_line_  = DEFAULT_CLK_PIO;
    unsigned data_line_ = DEFAULT_DATA_PIO;
    const char* chip_name_ = DEFAULT_CHIP;

    // false = CS activo HIGH (default, es lo que funciono en st7920.py)
    // true  = CS activo LOW  (alternativa si no se ve nada)
    bool cs_active_low_ = false;

    // T_HALF en µs. 5 µs => SCLK ~66 kHz efectivo (mismo valor que st7920.py)
    static constexpr uint32_t T_HALF_US = 5;

    // Buffer de pantalla 128x64: 64 filas x 16 bytes (bit 7 = pixel izquierdo).
    static constexpr int FB_BYTES = 1024;
    uint8_t fb_[FB_BYTES];
    uint8_t shadow_[FB_BYTES];   // ultima imagen enviada al display
    bool graphics_on_ = false;
    bool first_flush_ = true;
    bool display_on_  = true;
    uint8_t cursor_col_ = 0;
    uint8_t cursor_row_ = 0;

    bool initGpio(const char* chip, unsigned cs, unsigned clk, unsigned data);

    // Cambia UN solo pin. 'index' es el indice dentro del request (0=CS, 1=CLK, 2=DATA),
    // NO el numero de GPIO (8, 10, 11). Requiere que initGpio haya pedido los offsets
    // en el orden exacto CS, CLK, DATA (que es lo que hace).
    void setPin(unsigned index, bool value);

    void setCs(bool state);    // aplica polaridad cs_active_low_
    void setClk(bool state);
    void setData(bool state);

    void sendByteMSBfirst(uint8_t b);
    void sendFrame(uint8_t sync, uint8_t payload);
    void sendCmd(uint8_t payload);
    void sendData(uint8_t payload);
    void delayUs(uint32_t us);

    void drawPixel(int x, int y);
    void drawCharAt(int x, int y, char c);
};

#endif // ST7920DISPLAY_HPP