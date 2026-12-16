#ifndef _OLED_DRIVER_H_
#define _OLED_DRIVER_H_

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include "SSD1306_OLED.hpp"

// OLED display driver for CNC firmware
class OledDriver {
public:
    OledDriver(void);
    ~OledDriver(void);
    
    // Initialize OLED display
    bool init(void);
    
    // Clear display buffer
    void clear(void);
    
    // Write text to display at position
    void print(const char* text, int16_t x, int16_t y);
    
    // Draw a line
    void draw_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1);
    
    // Draw a rectangle
    void draw_rect(int16_t x, int16_t y, int16_t w, int16_t h);
    
    // Fill screen
    void fill_screen(uint8_t color);
    
    // Update display (write buffer to hardware)
    void update(void);
    
    // Show status line
    void show_status(const char* label, const char* value);
    
    // Show CNC status
    void show_cnc_status(int status);
    
    // Show position
    void show_position(float x, float y, float z);
    
    // Show menu
    void show_menu(const char** items, int count, int selected);
    
    // Clear specific line
    void clear_line(int16_t y);

private:
    SSD1306* _display;
};

extern OledDriver oled;

#endif // _OLED_DRIVER_H_