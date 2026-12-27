#ifndef DISPLAY_HPP
#define DISPLAY_HPP

#include <cstdint>
#include <string>

class Display {
public:
    virtual ~Display() = default;
    virtual int getWidth() const = 0;
    virtual int getHeight() const = 0;
    virtual std::string getModel() const = 0;
    virtual void init() = 0;
    virtual void clear() = 0;
    virtual void setCursor(uint8_t col, uint8_t row) = 0;
    virtual void writeChar(char c) = 0;
    virtual void writeString(const std::string& str) = 0;
    virtual void backlightOn() = 0;
    virtual void backlightOff() = 0;
    virtual void displayOn() = 0;
    virtual void displayOff() = 0;
    // Caracteres que se deben escribir juntos, desde una columna multiplo de este valor.
    virtual int getCellWidth() const { return 1; }
};

#endif // DISPLAY_HPP
