#ifndef PCF8574_HPP
#define PCF8574_HPP

#include <cstdint>
#include <string>
#include <stdexcept>
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <cerrno>

class PCF8574 {
public:
    explicit PCF8574(const std::string& i2c_device, uint8_t address);
    ~PCF8574();

    void write(uint8_t data);

    // Ya no expone read() directamente. Se usa setBacklight/isBacklightOn.
    // Se guarda el estado interno del backlight para evitar lecturas I2C.

    int getFd() const { return fd_; }

    void setBacklight(bool on);
    bool isBacklightOn();

    void init();

private:
    // Método interno de escritura I2C (usado por write() y setBacklight())
    void i2cWriteByte(uint8_t data);

    int fd_;
    std::string i2c_device_;
    uint8_t address_;

    // Guardamos el estado del backlight para evitar lecturas I2C.
    // El PCF8574 devuelve el nivel real de los pines, no el ultimo valor escrito.
    // Al guardar el estado en software, evitamos lecturas repetidas y problemas
    // de consistencia si el dispositivo es reiniciado o el bus cambia.
    static constexpr uint8_t PCF8574_BACKLIGHT = 0x80;
    uint8_t backlight_state_ = 0; // 0 = off, 1 = on
};

#endif // PCF8574_HPP