#include "st7920_lcd.hpp"
#include "gpio_hal.h"
#include <string.h>

// ST7920 en modo serie: cada instruccion/dato se envia en 3 bytes:
//   1) 11111 RW RS 0  (0xF8 comando / 0xFA dato)
//   2) D7..D4 en los bits altos
//   3) D3..D0 en los bits altos
// Bits MSB primero, latcheados en el flanco de subida de SCLK.

St7920Lcd::St7920Lcd() : sck_(-1), mosi_(-1), cs_(-1), ready_(false) {
    memset(rows_, ' ', sizeof(rows_));
    for (int r = 0; r < ROWS; r++) rows_[r][COLS] = '\0';
    memset(shown_, 0, sizeof(shown_));
}

St7920Lcd::~St7920Lcd() {
    shutdown();
}

bool St7920Lcd::init(int pin_sck, int pin_mosi, int pin_cs) {
    ready_ = false;
    sck_ = pin_sck;
    mosi_ = pin_mosi;
    cs_ = pin_cs;

    if (!gpio_hal_set_output(sck_) || !gpio_hal_set_output(mosi_) ||
        !gpio_hal_set_output(cs_)) {
        return false;
    }
    gpio_hal_write(sck_, false);
    gpio_hal_write(mosi_, false);
    gpio_hal_write(cs_, true);
    gpio_hal_delay_ms(50);   // encendido del panel

    send_cmd(0x30);          // function set: instruccion basica, 8 bits
    gpio_hal_delay_ms(2);
    send_cmd(0x0C);          // display on, cursor off
    gpio_hal_delay_ms(2);
    send_cmd(0x01);          // clear display
    gpio_hal_delay_ms(5);
    send_cmd(0x06);          // entry mode: incrementar direccion
    gpio_hal_delay_ms(2);

    ready_ = true;
    clear();
    update();
    return true;
}

void St7920Lcd::shutdown() {
    if (ready_ && cs_ >= 0) gpio_hal_write(cs_, true);
    ready_ = false;
}

void St7920Lcd::clear() {
    memset(rows_, ' ', sizeof(rows_));
    for (int r = 0; r < ROWS; r++) rows_[r][COLS] = '\0';
}

void St7920Lcd::write_row(int row, const char* text) {
    if (row < 0 || row >= ROWS) return;
    int i = 0;
    if (text) {
        for (; i < COLS && text[i] != '\0'; i++) rows_[row][i] = text[i];
    }
    for (; i < COLS; i++) rows_[row][i] = ' ';
    rows_[row][COLS] = '\0';
}

void St7920Lcd::spi_write_byte(uint8_t value) {
    for (int bit = 7; bit >= 0; bit--) {
        gpio_hal_write(sck_, false);
        gpio_hal_write(mosi_, ((value >> bit) & 1) != 0);
        gpio_hal_delay_us(2);
        gpio_hal_write(sck_, true);
        gpio_hal_delay_us(2);
    }
}

void St7920Lcd::send_byte(uint8_t value, bool rs) {
    gpio_hal_write(cs_, false);
    spi_write_byte((uint8_t)(0xF8 | (rs ? 0x02 : 0x00)));
    spi_write_byte((uint8_t)(value & 0xF0));
    spi_write_byte((uint8_t)((value & 0x0F) << 4));
    gpio_hal_write(cs_, true);
    gpio_hal_delay_us(2);
}

void St7920Lcd::send_cmd(uint8_t cmd) {
    send_byte(cmd, false);
}

void St7920Lcd::update() {
    if (!ready_) return;
    for (int row = 0; row < ROWS; row++) {
        if (memcmp(rows_[row], shown_[row], COLS) == 0) continue;
        // Direcciones DDRAM de las 4 lineas en 16x4: 0x80, 0x90, 0x88, 0x98.
        static const uint8_t row_addr[ROWS] = { 0x80, 0x90, 0x88, 0x98 };
        send_cmd(row_addr[row]);
        for (int col = 0; col < COLS; col++) {
            send_byte((uint8_t)rows_[row][col], true);
        }
        memcpy(shown_[row], rows_[row], COLS);
    }
}
