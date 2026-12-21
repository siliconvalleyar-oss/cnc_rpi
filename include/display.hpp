#ifndef DISPLAY_HPP
#define DISPLAY_HPP

#include <cstdint>
#include <string>
#include <memory>

// Display types
enum class DisplayType {
    LCD_PCF8574 = 0,   // LCD 20x4 con expansor PCF8574
    OLED_DIRECT = 1,   // OLED SSD1306 directo por I2C
    OLED_PCF8574 = 2   // OLED SSD1306 con expansor PCF8574
};

// Factory function declarations
std::unique_ptr<class OledDriver> create_oled_display(DisplayType type, const std::string& i2c_device = "/dev/i2c-1", uint8_t i2c_addr = 0x3C, uint8_t pcf8574_addr = 0x27);

std::unique_ptr<class LCD> create_lcd_display(DisplayType type, const std::string& i2c_device = "/dev/i2c-1", uint8_t i2c_addr = 0x27);

// Get display type from compile-time define
inline DisplayType get_display_type() {
#if DISPLAY_TYPE == 0
    return DisplayType::LCD_PCF8574;
#elif DISPLAY_TYPE == 1
    return DisplayType::OLED_DIRECT;
#elif DISPLAY_TYPE == 2
    return DisplayType::OLED_PCF8574;
#else
    return DisplayType::LCD_PCF8574; // default
#endif
}

#endif // DISPLAY_HPP