#include "encoder.hpp"
#include "gpio_hal.h"

// Tabla de decodificacion cuadratura (estado previo << 2 | estado nuevo).
// Cada transicion valida suma +1 o -1; un detente completo suma 4.
static const int8_t QTABLE[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

RotaryEncoder::RotaryEncoder()
    : pin_a_(-1), pin_b_(-1), pin_btn_(-1), last_ab_(0), accum_(0),
      last_btn_raw_(1), btn_stable_(false), btn_last_state_(false),
      btn_change_ns_(0) {}

bool RotaryEncoder::init(int pin_a, int pin_b, int pin_btn) {
    pin_a_ = pin_a;
    pin_b_ = pin_b;
    pin_btn_ = pin_btn;
    if (!gpio_hal_set_input(pin_a_, true) ||
        !gpio_hal_set_input(pin_b_, true) ||
        !gpio_hal_set_input(pin_btn_, true)) {
        return false;
    }
    last_ab_ = read_ab();
    accum_ = 0;
    last_btn_raw_ = gpio_hal_read_raw(pin_btn_);
    btn_last_state_ = (last_btn_raw_ == 0);
    btn_stable_ = btn_last_state_;
    btn_change_ns_ = gpio_hal_time_ns();
    return true;
}

int RotaryEncoder::read_ab() const {
    int av = gpio_hal_read_raw(pin_a_);
    int bv = gpio_hal_read_raw(pin_b_);
    if (av < 0 || bv < 0) return last_ab_;
    // Contacto a GND activo en bajo -> bit 1 cuando esta cerrado.
    int a = (av == 0) ? 1 : 0;
    int b = (bv == 0) ? 1 : 0;
    return (a << 1) | b;
}

void RotaryEncoder::poll(int* delta, bool* clicked) {
    if (delta) *delta = 0;
    if (clicked) *clicked = false;
    if (pin_a_ < 0 || pin_b_ < 0 || pin_btn_ < 0) return;

    int cur = read_ab();
    if (cur != last_ab_) {
        accum_ += QTABLE[(last_ab_ << 2) | cur];
        last_ab_ = cur;
        if (accum_ >= 4) {
            if (delta) (*delta) += 1;
            accum_ -= 4;
        } else if (accum_ <= -4) {
            if (delta) (*delta) -= 1;
            accum_ += 4;
        }
        if (accum_ > 8) accum_ = 8;
        if (accum_ < -8) accum_ = -8;
    }

    int raw = gpio_hal_read_raw(pin_btn_);
    if (raw < 0) return;
    bool pressed = (raw == 0);
    int64_t now = gpio_hal_time_ns();
    if (pressed != btn_last_state_) {
        btn_last_state_ = pressed;
        btn_change_ns_ = now;
    }
    // Antirrebote de 20 ms; el click se genera al pasar a presionado estable.
    if ((now - btn_change_ns_) >= 20000000LL && pressed != btn_stable_) {
        btn_stable_ = pressed;
        if (pressed && clicked) *clicked = true;
    }
}
