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

    uint8_t read();

    int getFd() const { return fd_; }

    void setBacklight(bool on);
    bool isBacklightOn();

    void init();

private:
    int fd_;
    std::string i2c_device_;
    uint8_t address_;

    static constexpr uint8_t PCF8574_BACKLIGHT = 0x80;

    void i2cWriteByte(uint8_t data);
};

#endif // PCF8574_HPP