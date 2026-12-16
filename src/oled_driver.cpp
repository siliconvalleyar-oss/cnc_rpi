#include "oled_driver.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "SSD1306_OLED.hpp"

// OLED display driver for CNC firmware
OledDriver::OledDriver(void) : _display(nullptr) {}

OledDriver::~OledDriver(void) {
    if (_display) {
        delete _display;
    }
}

bool OledDriver::init(void) {
    _display = new SSD1306(128, 64);
    
    if (!_display) {
        printf("Error: Failed to create OLED display\n");
        return false;
    }
    
    _display->OLEDbegin(0, SSD1306_ADDR);
    _display->OLEDclearBuffer();
    _display->OLEDupdate();
    
    printf("OLED display initialized\n");
    return true;
}

void OledDriver::clear(void) {
    if (_display) {
        _display->OLEDclearBuffer();
    }
}

void OledDriver::print(const char* text, int16_t x, int16_t y) {
    if (_display) {
        _display->setCursor(x, y);
        _display->print(text);
    }
}

void OledDriver::draw_line(int16_t x0, int16_t y0, int16_t x1, int16_t y1) {
    if (_display) {
        _display->drawLine(x0, y0, x1, y1, 1);
    }
}

void OledDriver::draw_rect(int16_t x, int16_t y, int16_t w, int16_t h) {
    if (_display) {
        _display->drawRect(x, y, w, h, 1);
    }
}

void OledDriver::fill_screen(uint8_t color) {
    if (_display) {
        _display->fillScreen(color);
    }
}

void OledDriver::update(void) {
    if (_display) {
        _display->OLEDupdate();
    }
}

void OledDriver::show_status(const char* label, const char* value) {
    if (!_display) return;
    
    clear();
    print(label, 0, 0);
    print(value, 0, 16);
    update();
}

void OledDriver::show_cnc_status(int status) {
    const char* status_str;
    switch (status) {
        case 0:      status_str = "IDLE";      break;
        case 1:      status_str = "MOVING";    break;
        case 2:      status_str = "HOMING";    break;
        case 3:      status_str = "ALARM";     break;
        case 4:      status_str = "PAUSED";    break;
        default:     status_str = "UNKNOWN";   break;
    }
    show_status("STATUS", status_str);
}

void OledDriver::show_position(float x, float y, float z) {
    if (!_display) return;
    
    char buf[16];
    
    clear();
    
    // Print X position
    snprintf(buf, sizeof(buf), "X:%.1f", x);
    print(buf, 0, 0);
    
    // Print Y position
    snprintf(buf, sizeof(buf), "Y:%.1f", y);
    print(buf, 0, 1);
    
    // Print Z position
    snprintf(buf, sizeof(buf), "Z:%.1f", z);
    print(buf, 0, 2);
    
    update();
}

void OledDriver::show_menu(const char** items, int count, int selected) {
    if (!_display) return;
    
    clear();
    for (int i = 0; i < count; i++) {
        print(items[i], 0, i * 8);
    }
    update();
}

void OledDriver::clear_line(int16_t y) {
    if (!_display) return;
    clear();
    update();
}