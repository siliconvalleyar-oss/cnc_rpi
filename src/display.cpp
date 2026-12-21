#include "display.hpp"
#include "oled/oled.hpp"
#include "lcd/lcd.hpp"
#include <memory>

// Create OLED display based on type
std::unique_ptr<OledDriver> create_oled_display(DisplayType type, const std::string& i2c_device, uint8_t i2c_addr, uint8_t pcf8574_addr) {
    std::unique_ptr<OledDriver> display;

    switch (type) {
        case DisplayType::OLED_DIRECT:
            display = std::make_unique<OledDriver>(i2c_device, i2c_addr);
            break;

        case DisplayType::OLED_PCF8574:
            display = std::make_unique<OledDriver>(i2c_device, i2c_addr, pcf8574_addr);
            break;

        case DisplayType::LCD_PCF8574:
        default:
            // No OLED, return null
            break;
    }

    return display;
}

// Create LCD display based on type
std::unique_ptr<LCD> create_lcd_display(DisplayType type, const std::string& i2c_device, uint8_t i2c_addr) {
    std::unique_ptr<LCD> display;

    switch (type) {
        case DisplayType::LCD_PCF8574:
            display = std::make_unique<LCD>(i2c_device, i2c_addr);
            break;

        case DisplayType::OLED_DIRECT:
        case DisplayType::OLED_PCF8574:
        default:
            // No LCD, return null
            break;
    }

    return display;
}