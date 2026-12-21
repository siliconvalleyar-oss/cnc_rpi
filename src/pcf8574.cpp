#include "pcf8574.hpp"
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>

PCF8574::PCF8574(const std::string& i2c_device, uint8_t address)
    : fd_(-1), i2c_device_(i2c_device), address_(address), backlight_state_(0) {
    fd_ = ::open(i2c_device_.c_str(), O_RDWR);
    if (fd_ < 0) {
        throw std::runtime_error("Failed to open I2C device: " + i2c_device_ + " (" + std::strerror(errno) + ")");
    }

    if (ioctl(fd_, I2C_SLAVE, address_) < 0) {
        ::close(fd_);
        fd_ = -1;
        throw std::runtime_error("Failed to acquire I2C bus access and/or talk to slave: 0x" +
                                 std::to_string(address_) + " (" + std::strerror(errno) + ")");
    }
}

PCF8574::~PCF8574() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

void PCF8574::i2cWriteByte(uint8_t data) {
    if (::write(fd_, &data, 1) != 1) {
        throw std::runtime_error("I2C write failed (" + std::string(std::strerror(errno)) + ")");
    }
}

void PCF8574::write(uint8_t data) {
    // Escribe el byte completo al PCF8574.
    // El bit 7 (BACKLIGHT) se gestiona internamente mediante backlight_state_.
    // Si el usuario quiere encender/apagar el backlight, usa setBacklight().
    // Esto evita lecturas I2C innecesarias y mantiene la consistencia.
    i2cWriteByte(data);
}

void PCF8574::setBacklight(bool on) {
    if (on) {
        backlight_state_ = 1;
        // Escribimos el byte con el bit de backlight encendido.
        // El PCF8574 write() ahora escribe el byte completo.
        i2cWriteByte(backlight_state_ | PCF8574_BACKLIGHT);
    } else {
        backlight_state_ = 0;
        // Escribimos el byte con el bit de backlight apagado.
        i2cWriteByte(0x00);
    }
}

bool PCF8574::isBacklightOn() {
    // Devuelve el estado guardado en software. No hace lecturas I2C.
    return backlight_state_ != 0;
}

void PCF8574::init() {
    // Escritura de estado inicial: todos los pines low, backlight apagado.
    // La secuencia de inicialización real del LCD la realiza el código LCD,
    // no el PCF8574. El PCF8574 solo se usa para setBacklight/clear.
    write(0x00);
}