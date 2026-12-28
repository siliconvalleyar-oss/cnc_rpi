#ifndef ST7920DISPLAY_H
#define ST7920DISPLAY_H

#include "display.h"
#include <cstdint>
#include <string>

static constexpr const char* DEFAULT_CHIP = "/dev/gpiochip0";
static constexpr unsigned DEFAULT_CS_PIO   = 9;   // GPIO 9  -> LCD pin 4 (RS/CS)
static constexpr unsigned DEFAULT_CLK_PIO  = 11;  // GPIO 11 -> LCD pin 6 (EN/SCLK)
static constexpr unsigned DEFAULT_DATA_PIO = 10;  // GPIO 10 -> LCD pin 5 (RW/SID)

class St7920Display : public Display {
public:
    St7920Display(const char* chip = DEFAULT_CHIP,
                  unsigned cs   = DEFAULT_CS_PIO,
                  unsigned clk  = DEFAULT_CLK_PIO,
                  unsigned data = DEFAULT_DATA_PIO);
    ~St7920Display() override;

    // Modo texto: 16 columnas x 4 filas (no los 128x64 pixeles).
    int getWidth()  const override { return 16; }
    int getHeight() const override { return 4; }
    int getCellWidth() const override { return 2; }
    std::string getModel() const override { return "ST7920-128x64"; }

    void init()       override;
    void clear()      override;
    // Limpia la capa de texto (DDRAM) y toda la capa grafica (GDRAM 128x64).
    // Deja el display en modo texto. Es lento (~0.5 s): usar solo al arrancar y salir.
    void clearFull();
    void setCursor(uint8_t col, uint8_t row) override;
    void writeChar(char c) override;
    void writeString(const std::string& str) override;
    void backlightOn()  override;
    void backlightOff() override;
    void displayOn()    override;
    void displayOff()   override;

private:
    int gpioFd_ = -1;
    unsigned cs_line_   = DEFAULT_CS_PIO;
    unsigned clk_line_  = DEFAULT_CLK_PIO;
    unsigned data_line_ = DEFAULT_DATA_PIO;
    const char* chip_name_ = DEFAULT_CHIP;

    // false = CS activo HIGH (default, es lo que funcionó en st7920.py)
    // true  = CS activo LOW  (alternativa si no se ve nada)
    bool cs_active_low_ = false;

    // T_HALF en µs. 5 µs => SCLK ~66 kHz efectivo (mismo valor que st7920.py)
    static constexpr uint32_t T_HALF_US = 5;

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
};

#endif // ST7920DISPLAY_HPP
