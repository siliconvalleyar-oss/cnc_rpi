#ifndef ENCODER_HPP
#define ENCODER_HPP

#include <cstdint>

// Encoder rotativo con pulsador (A/B/SW a GND, pull-up interno).
class RotaryEncoder {
public:
    RotaryEncoder();

    // Configura los 3 pines como entrada con pull-up.
    bool init(int pin_a, int pin_b, int pin_btn);

    // Lee el estado actual. Devuelve en *delta los detentes movidos (+/-) y en
    // *clicked true cuando se presiono el boton. Los eventos se limpian.
    void poll(int* delta, bool* clicked);

private:
    int pin_a_;
    int pin_b_;
    int pin_btn_;
    int last_ab_;
    int accum_;
    int last_btn_raw_;
    bool btn_stable_;
    bool btn_last_state_;
    int64_t btn_change_ns_;

    int read_ab() const;
};

#endif // ENCODER_HPP
