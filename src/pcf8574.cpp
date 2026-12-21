#include "pcf8574.hpp"
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>

PCF8574::PCF8574(const std::string& i2c_device, uint8_t address)
    : fd_(-1), i2c_device_(i2c_device), address_(address) {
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
    // Write to PCF8574: data byte sets the GPIO pins.
    // The backlight bit (bit 7) is handled separately if needed.
    i2cWriteByte(data);
}

uint8_t PCF8574::read() {
    uint8_t data = 0;
    if (::read(fd_, &data, 1) != 1) {
        throw std::runtime_error("I2C read failed (" + std::string(std::strerror(errno)) + ")");
    }
    return data;
}

void PCF8574::setBacklight(bool on) {
    if (on) {
        uint8_t current = read();
        write(current | PCF8574_BACKLIGHT);
    } else {
        uint8_t current = read();
        write(current & ~PCF8574_BACKLIGHT);
    }
}

bool PCF8574::isBacklightOn() {
    uint8_t current = read();
    return (current & PCF8574_BACKLIGHT) != 0;
}

void PCF8574::init() {
    // Write initial state - all pins low, backlight off
    write(0x00);
}