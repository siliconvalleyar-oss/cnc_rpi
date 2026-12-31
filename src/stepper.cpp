#include "stepper.h"
#include "config.h"
#include "gpio_hal.h"
#include "cnc_limits.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <atomic>

// --- Configuracion de pines por eje (0=X, 1=Y, 2=Z) -------------------------
static const int kStepPin[3] = { STEP_PIN_X, STEP_PIN_Y, STEP_PIN_Z };
static const int kDirPin[3]  = { DIR_PIN_X,  DIR_PIN_Y,  DIR_PIN_Z  };
static const int kEnPin[3]   = { EN_PIN_X,   EN_PIN_Y,   EN_PIN_Z   };

// Tiempos minimos del TB6600: ancho de pulso STEP >= 2.2 us, setup DIR >= 5 us.
#define STEP_PULSE_US   5
#define DIR_SETUP_US    50

// --- Estado interno ---------------------------------------------------------
static long g_steps[3] = { 0, 0, 0 };          // Posicion de maquina en pasos enteros
static CncPosition g_position = { 0.0f, 0.0f, 0.0f }; // Posicion en mm (derivada de g_steps)
// Copia atomica de g_position para lecturas desde el hilo de pantalla sin
// carreras de datos con el hilo que genera los pulsos STEP.
static std::atomic<float> g_live[3] = { std::atomic<float>(0.0f), std::atomic<float>(0.0f), std::atomic<float>(0.0f) };
static bool g_enabled[3] = { false, false, false };
static std::atomic<bool> g_busy{false};
static std::atomic<int> g_alarm{0};
static std::atomic<int> g_reject{0};
static float g_feed_rate = DEFAULT_FEED_RATE;   // mm/min
static int g_feed_override = 100;               // % (10..200)
// Simulacion de sonda para pruebas sin hardware.
static bool g_probe_sim_enabled = false;
static long g_probe_sim_trigger = -1;
static long g_probe_sim_count = 0;
// Avance real medido y simulacion de paro de emergencia.
static volatile float g_actual_feed = 0.0f;
static bool g_estop_sim = false;
static volatile bool g_stop_req = false;
static volatile bool g_hold_req = false;
static void (*g_poll_hook)(void) = NULL;
static int64_t g_last_poll_ns = 0;
static CncStepperState g_stepper = {
    false, false, false,
    true, true, true,
    0, 0, 0,
    0, 0, 0,
    false, false, false
};

// Reserva atomica de los motores: un solo movimiento a la vez.
struct MotionClaim {
    bool ok;
    MotionClaim() : ok(!g_busy.exchange(true)) {}
    ~MotionClaim() { if (ok) g_busy = false; }
};

static float axis_steps_per_mm(int axis) {
    switch (axis) {
        case 0: return cnf.x_steps_per_mm;
        case 1: return cnf.y_steps_per_mm;
        default: return cnf.z_steps_per_mm;
    }
}

static float axis_max_rate(int axis) {
    switch (axis) {
        case 0: return cnf.x_max_rate;
        case 1: return cnf.y_max_rate;
        default: return cnf.z_max_rate;
    }
}

static float axis_accel(int axis) {
    switch (axis) {
        case 0: return cnf.x_accel;
        case 1: return cnf.y_accel;
        default: return cnf.z_accel;
    }
}

static void write_enable(bool enabled);

static void publish_live_position(void) {
    g_live[0].store(g_position.x, std::memory_order_relaxed);
    g_live[1].store(g_position.y, std::memory_order_relaxed);
    g_live[2].store(g_position.z, std::memory_order_relaxed);
}

// Posicion en mm derivada de los pasos enteros (sin error acumulado).
static void update_position_from_steps(void) {
    g_position.x = (float)g_steps[0] / axis_steps_per_mm(0);
    g_position.y = (float)g_steps[1] / axis_steps_per_mm(1);
    g_position.z = (float)g_steps[2] / axis_steps_per_mm(2);
    publish_live_position();
}

// Espera al siguiente tick con reloj absoluto. Si ya se paso el instante,
// reinicia la referencia al ahora para no recuperar atraso de golpe (evita
// rafagas de pasos demasiado rapidas que harian perder pasos al motor).
static void wait_next_tick(int64_t* next_tick_ns, double interval_us) {
    int64_t interval_ns = (int64_t)llround(interval_us * 1000.0);
    if (interval_ns < 1000) interval_ns = 1000;
    *next_tick_ns += interval_ns;
    int64_t now = gpio_hal_time_ns();
    if (*next_tick_ns > now) {
        gpio_hal_wait_until_ns(*next_tick_ns);
    } else {
        *next_tick_ns = now;
    }
}

// Intervalo entre pasos con rampa: s_mm es la distancia desde el extremo de la
// rampa (arranque o parada) y vmax la velocidad pedida en mm/s.
static double ramp_interval_us(int axis, double s_mm, double vmax, double spm) {
    double v0 = (double)cnf.start_speed / 60.0;
    double v = sqrt(v0 * v0 + 2.0 * (double)axis_accel(axis) * s_mm);
    if (v > vmax) v = vmax;
    double us = 1.0e6 / (v * spm);
    return us < (double)(STEP_PULSE_US + 5) ? (double)(STEP_PULSE_US + 5) : us;
}

bool stepper_estop_triggered(void) {
    if (g_estop_sim) return true;
    if (cnf.estop_pin < 0) return false;
    int lv = gpio_hal_read_raw(cnf.estop_pin);
    if (lv < 0) return true;   // no se puede leer: fallo seguro
    return cnf.estop_active_low ? (lv == 0) : (lv == 1);
}

void stepper_estop_sim_set(bool triggered) {
    g_estop_sim = triggered;
}

void stepper_alarm_set(int code) {
    if (!cnf.alarm_enabled) return;
    int none = 0;
    g_alarm.compare_exchange_strong(none, code);
}
void stepper_alarm_clear(void) { g_alarm = 0; }
int stepper_alarm_code(void) {
    if (!cnf.alarm_enabled) return ALARM_NONE;
    if (stepper_estop_triggered()) stepper_alarm_set(ALARM_ESTOP);
    return g_alarm.load();
}
int stepper_take_reject(void) { return g_reject.exchange(0); }

void stepper_request_stop(void) { g_stop_req = true; }
void stepper_clear_stop_request(void) { g_stop_req = false; }
bool stepper_stop_requested(void) { return g_stop_req; }

void stepper_set_hold(bool hold) { g_hold_req = hold; }
void stepper_set_poll_hook(void (*hook)(void)) { g_poll_hook = hook; }

static void poll_hook_run(void) {
    if (!g_poll_hook) return;
    int64_t now = gpio_hal_time_ns();
    if (now - g_last_poll_ns < 20000000LL) return;   // cada 20 ms
    g_last_poll_ns = now;
    g_poll_hook();
}

// Espera detenido mientras dure la pausa; sale tambien con stop o estop.
static void wait_while_held(void) {
    while (g_hold_req && !g_stop_req && !stepper_estop_triggered()) {
        gpio_hal_delay_ms(5);
        poll_hook_run();
    }
}

float stepper_actual_feed_mm_min(void) {
    return g_actual_feed;
}

static bool axis_invert_dir(int axis) {
    switch (axis) {
        case 0: return cnf.x_invert_dir;
        case 1: return cnf.y_invert_dir;
        default: return cnf.z_invert_dir;
    }
}

static int axis_en_level(int axis) {
    switch (axis) {
        case 0: return cnf.x_en_level;
        case 1: return cnf.y_en_level;
        default: return cnf.z_en_level;
    }
}

// Nivel fisico de DIR para un sentido positivo/negativo (aplica invert_dir).
static bool dir_level_for(int axis, bool positive) {
    bool lv = positive;
    if (axis_invert_dir(axis)) lv = !lv;
    return lv;
}

// Pulso de STEP para un eje (nivel alto durante STEP_PULSE_US, luego bajo).
static void pulse_step_pin(int pin) {
    gpio_hal_write(pin, true);
    gpio_hal_delay_us(STEP_PULSE_US);
    gpio_hal_write(pin, false);
}

// Configuracion inicial de pines GPIO para los 3 drivers.
static void stepper_gpio_setup(void) {
    for (int a = 0; a < 3; a++) {
        gpio_hal_set_output(kStepPin[a]);
        gpio_hal_write(kStepPin[a], false);
        gpio_hal_set_output(kDirPin[a]);
        gpio_hal_write(kDirPin[a], false);
        gpio_hal_set_output(kEnPin[a]);
        // Deshabilitado = nivel opuesto al nivel que habilita.
        gpio_hal_write(kEnPin[a], axis_en_level(a) ? false : true);
    }
    if (cnf.estop_pin >= 0)
        gpio_hal_set_input(cnf.estop_pin, cnf.estop_active_low);
}

void stepper_init(void) {
    gpio_hal_realtime_thread();
    stepper_gpio_setup();
    g_enabled[0] = g_enabled[1] = g_enabled[2] = false;
    g_alarm = (cnf.alarm_enabled && cnf.require_homing) ? ALARM_HOMING_REQUIRED : ALARM_NONE;
    g_steps[0] = g_steps[1] = g_steps[2] = 0;
    g_position.x = g_position.y = g_position.z = 0.0f;
    publish_live_position();
    g_feed_rate = cnf.default_feed > 0.0f ? cnf.default_feed : DEFAULT_FEED_RATE;
    printf("Stepper motors initialized (pulse %d us, gpio %s)\n",
           STEP_PULSE_US, gpio_hal_chip_name());
}

void stepper_set_axis(int axis, bool step_level, bool dir_level) {
    if (axis < 0 || axis > 2) return;
    gpio_hal_write(kStepPin[axis], step_level);
    gpio_hal_write(kDirPin[axis], dir_level);
}

void stepper_step_x(void) {
    pulse_step_pin(STEP_PIN_X);
    g_steps[0]++;
    g_position.x = (float)g_steps[0] / axis_steps_per_mm(0);
    g_live[0].store(g_position.x, std::memory_order_relaxed);
    g_stepper.x_step_count++;
}

void stepper_step_y(void) {
    pulse_step_pin(STEP_PIN_Y);
    g_steps[1]++;
    g_position.y = (float)g_steps[1] / axis_steps_per_mm(1);
    g_live[1].store(g_position.y, std::memory_order_relaxed);
    g_stepper.y_step_count++;
}

void stepper_step_z(void) {
    pulse_step_pin(STEP_PIN_Z);
    g_steps[2]++;
    g_position.z = (float)g_steps[2] / axis_steps_per_mm(2);
    g_live[2].store(g_position.z, std::memory_order_relaxed);
    g_stepper.z_step_count++;
}

// Movimiento lineal coordinado con Bresenham y temporizacion por tiempo.
// dx/dy/dz son deltas en mm; feed_mm_min es el avance sobre la longitud del vector.
bool stepper_move_linear_mm(float dx, float dy, float dz, float feed_mm_min) {
    float delta[3] = { dx, dy, dz };
    long dsteps[3] = { 0, 0, 0 };
    int dir[3] = { 0, 0, 0 };
    bool clamped = false;

    MotionClaim claim;
    if (!claim.ok || stepper_alarm_code()) {
        g_reject = 9;
        printf("Movimiento rechazado: %s\n", claim.ok ? "alarma activa ($H o $X)" : "motores ocupados");
        return false;
    }
    if (cnf.require_homing && !limits_are_all_homed()) {
        stepper_alarm_set(ALARM_HOMING_REQUIRED);
        g_reject = 9;
        printf("Movimiento rechazado: haga HOME primero\n");
        return false;
    }

    if (feed_mm_min <= 0.0f) feed_mm_min = g_feed_rate;
    float effective_feed = feed_mm_min * ((float)g_feed_override / 100.0f);
    if (effective_feed <= 0.0f) effective_feed = DEFAULT_FEED_RATE;

    // Calcular destino en pasos, respetando limites de recorrido.
    // Se parte de la posicion objetivo exacta en mm (no redondeada a pasos)
    // para que las fracciones de paso de movimientos pequenos se acumulen y
    // no se pierdan pasos (arcos y tramos cortos).
    double target_mm[3] = { (double)g_position.x, (double)g_position.y, (double)g_position.z };
    for (int a = 0; a < 3; a++) {
        if (delta[a] == 0.0f) continue;

        target_mm[a] += (double)delta[a];
        // Limites blandos: solo con el eje referenciado. Se rechaza, no se recorta.
        if (cnf.soft_limits && limits_axis_homed(a)) {
            double min_mm = axis_min_pos(a);
            double max_mm = axis_max_pos(a);
            if (target_mm[a] < min_mm - 0.01 || target_mm[a] > max_mm + 0.01) clamped = true;
            if (target_mm[a] < min_mm) target_mm[a] = min_mm;
            if (target_mm[a] > max_mm) target_mm[a] = max_mm;
        }

        long target_steps = (long)llround(target_mm[a] * (double)axis_steps_per_mm(a));
        dsteps[a] = target_steps - g_steps[a];
        dir[a] = (dsteps[a] > 0) ? 1 : ((dsteps[a] < 0) ? -1 : 0);
    }

    if (clamped) {
        g_reject = 15;
        printf("Movimiento rechazado: fuera del recorrido de la maquina\n");
        return false;
    }

    long max_steps = 0;
    for (int a = 0; a < 3; a++) {
        long abs_steps = labs(dsteps[a]);
        if (abs_steps > max_steps) max_steps = abs_steps;
    }
    if (max_steps == 0) {
        // Sin pasos enteros que dar: guardar la posicion objetivo exacta
        // para que la fraccion de paso se acumule en el siguiente movimiento.
        g_position.x = (float)target_mm[0];
        g_position.y = (float)target_mm[1];
        g_position.z = (float)target_mm[2];
        publish_live_position();
        return true;
    }

    // Verificar paro de emergencia y finales ANTES de habilitar motores o
    // fijar direcciones: ningun motor se mueve si hay un final activo.
    if (stepper_estop_triggered()) {
        stepper_release();
        printf("*** PARO DE EMERGENCIA: movimiento cancelado en X=%.3f Y=%.3f Z=%.3f\n",
               g_position.x, g_position.y, g_position.z);
        return false;
    }
    for (int a = 0; a < 3; a++) {
        if (dir[a] == 0) continue;
        bool min_t = false, max_t = false;
        limits_axis_triggered(a, &min_t, &max_t);
        // Solo bloquea el final hacia el que se avanza; el final que se deja
        // atras puede seguir activo mientras el eje se separa (igual que el
        // homing). Asi un eje posado en su final puede salir en sentido libre.
        bool toward_active = (dir[a] > 0) ? max_t : min_t;
        if (toward_active) {
            stepper_alarm_set(ALARM_HARD_LIMIT);
            g_reject = 9;
            static const char* names[3] = { "X", "Y", "Z" };
            printf("*** FIN DE CARRERA %c%s activo: movimiento cancelado en X=%.3f Y=%.3f Z=%.3f\n",
                   names[a][0], dir[a] > 0 ? "+" : "-",
                   g_position.x, g_position.y, g_position.z);
            return false;
        }
    }

    // Habilitar motores y fijar direcciones antes de emitir pulsos.
    if (!g_enabled[0] || !g_enabled[1] || !g_enabled[2]) {
        stepper_set_enable(true);
    }
    for (int a = 0; a < 3; a++) {
        if (dir[a] != 0) {
            bool lv = dir_level_for(a, dir[a] > 0);
            gpio_hal_write(kDirPin[a], lv);
            switch (a) {
                case 0: g_stepper.x_direction = (dir[a] > 0); break;
                case 1: g_stepper.y_direction = (dir[a] > 0); break;
                default: g_stepper.z_direction = (dir[a] > 0); break;
            }
        }
    }
    gpio_hal_delay_us(DIR_SETUP_US);

    // Longitud real recorrida (mm) a partir de los pasos enteros.
    float moved[3];
    for (int a = 0; a < 3; a++) {
        moved[a] = (float)dsteps[a] / axis_steps_per_mm(a);
    }
    float length_mm = sqrtf(moved[0] * moved[0] + moved[1] * moved[1] + moved[2] * moved[2]);

    // Rampa trapezoidal: velocidad de arranque, aceleracion y frenado.
    // La velocidad se calcula por tick segun la distancia recorrida y la que
    // falta. La aceleracion efectiva es la menor de los ejes que se mueven.
    const double step_len = (double)length_mm / (double)max_steps;   // mm por tick
    double v_limit = 1.0e9;   // maxima velocidad del vector segun cada eje
    for (int a = 0; a < 3; a++) {
        if (dir[a] == 0) continue;
        double v = axis_max_rate(a) / 60.0 * length_mm / fabs(moved[a]);
        if (v < v_limit) v_limit = v;
    }
    double v_target = fmin((double)effective_feed / 60.0, v_limit);  // mm/s
    double v_start = (double)cnf.start_speed / 60.0;                 // mm/s
    if (v_start <= 0.0) v_start = v_target;
    if (v_start > v_target) v_start = v_target;
    double accel = 0.0;
    for (int a = 0; a < 3; a++) {
        if (dir[a] == 0) continue;
        double aa = axis_accel(a);
        if (aa <= 0.0) aa = 300.0;
        if (accel == 0.0 || aa < accel) accel = aa;
    }
    if (accel <= 0.0) accel = 300.0;

    printf("Mover: dX=%.3f dY=%.3f dZ=%.3f mm | F=%.0f mm/min | %ld pasos\n",
           moved[0], moved[1], moved[2], effective_feed, max_steps);

    g_stepper.x_busy = g_stepper.y_busy = g_stepper.z_busy = true;

    long acc[3] = { 0, 0, 0 };
    long abs_d[3] = { labs(dsteps[0]), labs(dsteps[1]), labs(dsteps[2]) };
    bool limit_hit = false;
    int limit_axis = -1;
    int limit_side = 0;   // +1 = max, -1 = min
    bool estop_hit = false;
    bool abort_hit = false;
    int64_t t_start = gpio_hal_time_ns();
    int64_t next_tick_ns = t_start;
    double v_prev = 0.0;        // 0 = arrancando desde parado
    int64_t held_ns = 0;        // tiempo en pausa (no cuenta para el avance real)

    for (long tick = 0; tick < max_steps; tick++) {
        poll_hook_run();
        // Pausa: una vez frenado, esperar aqui sin dar pasos.
        if (g_hold_req && v_prev <= v_start + 1e-6) {
            int64_t t0 = gpio_hal_time_ns();
            wait_while_held();
            held_ns += gpio_hal_time_ns() - t0;
            v_prev = 0.0;
            next_tick_ns = gpio_hal_time_ns();
        }
        // Cancelacion (reset/stop serial), paro de emergencia y finales.
        // Stop/reset: primero frena con rampa y luego corta.
        if (g_stop_req && v_prev <= v_start + 1e-6) { abort_hit = true; break; }
        if (stepper_estop_triggered()) { estop_hit = true; break; }
        for (int a = 0; a < 3; a++) {
            if (dir[a] == 0) continue;
            bool min_t = false, max_t = false;
            limits_axis_triggered(a, &min_t, &max_t);
            bool toward_active = (dir[a] > 0) ? max_t : min_t;
            if (toward_active) {
                limit_hit = true;
                limit_axis = a;
                limit_side = dir[a] > 0 ? 1 : -1;
                break;
            }
        }
        if (limit_hit) break;

        // Velocidad permitida en este tick (rampa de aceleracion y frenado).
        double rem = (double)(max_steps - tick) * step_len;
        // Override en vivo.
        v_target = fmin((double)feed_mm_min * g_feed_override / 100.0 / 60.0, v_limit);
        double v = v_target;
        if (v_prev > v) {      // bajar de velocidad sin escalon
            double d2 = v_prev * v_prev - 2.0 * accel * step_len;
            if (d2 > v * v) v = sqrt(d2);
        }
        double v_acc = v_prev > 0.0 ? sqrt(v_prev * v_prev + 2.0 * accel * step_len)
                                    : v_start;
        double v_dec = sqrt(v_start * v_start + 2.0 * accel * rem);
        if (v_acc < v) v = v_acc;
        if (v_dec < v) v = v_dec;
        if ((g_hold_req || g_stop_req) && v_prev > 0.0) {   // frenar
            double v2 = v_prev * v_prev - 2.0 * accel * step_len;
            double v_hold = v2 > 0.0 ? sqrt(v2) : 0.0;
            if (v_hold < v) v = v_hold;
        }
        if (v < v_start) v = v_start;
        v_prev = v;
        double interval_us = step_len / v * 1.0e6;
        if (interval_us < (double)(STEP_PULSE_US + 5)) interval_us = (double)(STEP_PULSE_US + 5);

        int active[3] = { 0, 0, 0 };
        for (int a = 0; a < 3; a++) {
            acc[a] += abs_d[a];
            if (acc[a] >= max_steps) {
                acc[a] -= max_steps;
                active[a] = 1;
                gpio_hal_write(kStepPin[a], true);
            }
        }

        gpio_hal_delay_us(STEP_PULSE_US);

        for (int a = 0; a < 3; a++) {
            if (active[a]) {
                gpio_hal_write(kStepPin[a], false);
                g_steps[a] += dir[a]; // +-1 paso
                switch (a) {
                    case 0: g_stepper.x_step_count++; break;
                    case 1: g_stepper.y_step_count++; break;
                    default: g_stepper.z_step_count++; break;
                }
            }
        }

        // Posicion en vivo (el hilo de pantalla la lee durante el movimiento).
        update_position_from_steps();

        // Siguiente tick por reloj absoluto (sin acumular el tiempo de
        // proceso de cada pulso y sin rafagas de recuperacion).
        wait_next_tick(&next_tick_ns, interval_us);
    }

    // Posicion final: si el movimiento termino completo se conserva la
    // posicion objetivo exacta en mm; si se detuvo por limite/estop, la
    // posicion real es la de los pasos alcanzados.
    if (limit_hit || estop_hit || abort_hit) {
        update_position_from_steps();
    } else {
        g_position.x = (float)target_mm[0];
        g_position.y = (float)target_mm[1];
        g_position.z = (float)target_mm[2];
        publish_live_position();
    }

    // Avance real medido (mm/min) sobre el tiempo transcurrido.
    double elapsed_s = (double)(gpio_hal_time_ns() - t_start - held_ns) / 1.0e9;
    if (elapsed_s > 1e-6) g_actual_feed = (float)(length_mm * 60.0 / elapsed_s);
    else g_actual_feed = effective_feed;

    g_stepper.x_busy = g_stepper.y_busy = g_stepper.z_busy = false;

    if (abort_hit) {
        printf("Movimiento cancelado en X=%.3f Y=%.3f Z=%.3f\n",
               g_position.x, g_position.y, g_position.z);
        return false;
    }
    if (estop_hit) {
        stepper_alarm_set(ALARM_ESTOP);
        stepper_release();
        printf("*** PARO DE EMERGENCIA: movimiento detenido en X=%.3f Y=%.3f Z=%.3f\n",
               g_position.x, g_position.y, g_position.z);
        return false;
    }
    if (limit_hit) {
        stepper_alarm_set(ALARM_HARD_LIMIT);
        static const char* names[3] = { "X", "Y", "Z" };
        printf("*** FIN DE CARRERA %c%s: movimiento detenido en X=%.3f Y=%.3f Z=%.3f\n",
               names[limit_axis][0], limit_side > 0 ? "+" : "-",
               g_position.x, g_position.y, g_position.z);
        return false;
    }
    return true;
}

void stepper_probe_sim_enable(bool enabled) {
    g_probe_sim_enabled = enabled;
    g_probe_sim_count = 0;
    if (enabled) g_probe_sim_trigger = -1;
}

void stepper_probe_sim_set_trigger_after_steps(long steps) {
    g_probe_sim_trigger = steps;
    g_probe_sim_count = 0;
}

bool stepper_probe_triggered(void) {
    if (g_probe_sim_enabled) {
        return g_probe_sim_trigger >= 0 && g_probe_sim_count >= g_probe_sim_trigger;
    }
    if (cnf.probe_pin < 0) return false;
    int lv = gpio_hal_read_raw(cnf.probe_pin);
    if (lv < 0) return false;
    return cnf.probe_active_low ? (lv == 0) : (lv == 1);
}

static void probe_fill_position(ProbeResult* r) {
    for (int a = 0; a < 3; a++) r->steps[a] = g_steps[a];
    r->pos[0] = g_position.x;
    r->pos[1] = g_position.y;
    r->pos[2] = g_position.z;
}

// Resultado detallado de un palpado G38.x (con timeout configurable).
ProbeResult stepper_probe_move_result(float dx, float dy, float dz,
                                      float feed_mm_min, bool expect_triggered) {
    ProbeResult res;
    memset(&res, 0, sizeof res);
    res.status = -3;
    res.axis = -1;
    probe_fill_position(&res);
    float delta[3] = { dx, dy, dz };
    long dsteps[3] = { 0, 0, 0 };
    int dir[3] = { 0, 0, 0 };
    int moving_axes = 0;
    for (int a = 0; a < 3; a++) {
        if (delta[a] != 0.0f) { moving_axes++; res.axis = a; }
    }
    if (moving_axes != 1) res.axis = -1;

    MotionClaim claim;
    if (!claim.ok || stepper_alarm_code()) {
        g_reject = 9;
        printf("Sonda rechazada: %s\n", claim.ok ? "alarma activa" : "motores ocupados");
        return res;
    }
    if (cnf.probe_pin < 0 && !g_probe_sim_enabled) {
        printf("Sonda no configurada (probe_pin = -1)\n");
        return res;
    }
    if (feed_mm_min <= 0.0f) feed_mm_min = g_feed_rate;
    float effective_feed = feed_mm_min * ((float)g_feed_override / 100.0f);
    if (effective_feed <= 0.0f) effective_feed = DEFAULT_FEED_RATE;

    for (int a = 0; a < 3; a++) {
        if (delta[a] == 0.0f) continue;
        float target_mm = 0.0f;
        switch (a) {
            case 0: target_mm = g_position.x + delta[a]; break;
            case 1: target_mm = g_position.y + delta[a]; break;
            default: target_mm = g_position.z + delta[a]; break;
        }
        if (cnf.soft_limits && limits_axis_homed(a)) {
            float min_mm = axis_min_pos(a);
            float max_mm = axis_max_pos(a);
            if (target_mm < min_mm) target_mm = min_mm;
            if (target_mm > max_mm) target_mm = max_mm;
        }
        long target_steps = lroundf(target_mm * axis_steps_per_mm(a));
        dsteps[a] = target_steps - g_steps[a];
        dir[a] = (dsteps[a] > 0) ? 1 : ((dsteps[a] < 0) ? -1 : 0);
    }

    long max_steps = 0;
    for (int a = 0; a < 3; a++) {
        long abs_steps = labs(dsteps[a]);
        if (abs_steps > max_steps) max_steps = abs_steps;
    }
    int64_t start_ns = gpio_hal_time_ns();
    if (max_steps == 0) {
        res.status = 0;
        res.elapsed_s = (double)(gpio_hal_time_ns() - start_ns) / 1.0e9;
        return res;
    }

    // Verificar estop y finales antes de habilitar motores o emitir pasos.
    if (stepper_estop_triggered()) {
        stepper_release();
        res.status = -4;
        res.elapsed_s = (double)(gpio_hal_time_ns() - start_ns) / 1.0e9;
        probe_fill_position(&res);
        printf("*** PARO DE EMERGENCIA: sonda cancelada en X=%.3f Y=%.3f Z=%.3f\n",
               g_position.x, g_position.y, g_position.z);
        return res;
    }
    for (int a = 0; a < 3; a++) {
        if (dir[a] == 0) continue;
        bool min_t = false, max_t = false;
        limits_axis_triggered(a, &min_t, &max_t);
        if (dir[a] > 0 ? max_t : min_t) {
            stepper_alarm_set(ALARM_HARD_LIMIT);
            res.status = -1;
            res.elapsed_s = (double)(gpio_hal_time_ns() - start_ns) / 1.0e9;
            probe_fill_position(&res);
            printf("*** FIN DE CARRERA activo: sonda cancelada en X=%.3f Y=%.3f Z=%.3f\n",
                   g_position.x, g_position.y, g_position.z);
            return res;
        }
    }

    if (!g_enabled[0] || !g_enabled[1] || !g_enabled[2]) stepper_set_enable(true);
    for (int a = 0; a < 3; a++) {
        if (dir[a] != 0) gpio_hal_write(kDirPin[a], dir_level_for(a, dir[a] > 0));
    }
    gpio_hal_delay_us(DIR_SETUP_US);

    float moved[3];
    for (int a = 0; a < 3; a++) moved[a] = (float)dsteps[a] / axis_steps_per_mm(a);
    float length_mm = sqrtf(moved[0] * moved[0] + moved[1] * moved[1] + moved[2] * moved[2]);
    double interval_us = ((double)length_mm * 60.0 * 1.0e6) / ((double)effective_feed * (double)max_steps);
    if (interval_us < (double)(STEP_PULSE_US + 5)) interval_us = (double)(STEP_PULSE_US + 5);

    g_stepper.x_busy = g_stepper.y_busy = g_stepper.z_busy = true;
    const double step_len = (double)length_mm / (double)max_steps;
    const double vmax = step_len / (interval_us * 1.0e-6);
    double probe_accel = 1.0e9;
    for (int a = 0; a < 3; a++)
        if (dir[a] != 0 && axis_accel(a) < probe_accel) probe_accel = axis_accel(a);
    long acc[3] = { 0, 0, 0 };
    long abs_d[3] = { labs(dsteps[0]), labs(dsteps[1]), labs(dsteps[2]) };
    int result = 0;
    const long timeout_ms = cnf.probe_timeout_ms > 0 ? cnf.probe_timeout_ms : 0;
    int64_t next_tick_ns = start_ns;

    for (long tick = 0; tick < max_steps; tick++) {
        poll_hook_run();
        if (g_hold_req) {
            int64_t t0 = gpio_hal_time_ns();
            wait_while_held();
            start_ns += gpio_hal_time_ns() - t0;
            next_tick_ns = gpio_hal_time_ns();
        }
        if (g_stop_req) { result = -5; break; }
        bool trig = stepper_probe_triggered();
        if (expect_triggered ? trig : !trig) { result = 1; break; }
        // Estop, timeout y finales de carrera en cada paso.
        if (stepper_estop_triggered()) { result = -4; break; }
        if (timeout_ms > 0) {
            double elapsed_ms = (double)(gpio_hal_time_ns() - start_ns) / 1.0e6;
            if (elapsed_ms > (double)timeout_ms) { result = -2; break; }
        }
        bool hit = false;
        for (int a = 0; a < 3; a++) {
            if (dir[a] == 0) continue;
            bool min_t = false, max_t = false;
            limits_axis_triggered(a, &min_t, &max_t);
            if (dir[a] > 0 ? max_t : min_t) {
                hit = true;
                break;
            }
        }
        if (hit) { result = -1; break; }
        int active[3] = { 0, 0, 0 };
        for (int a = 0; a < 3; a++) {
            acc[a] += abs_d[a];
            if (acc[a] >= max_steps) {
                acc[a] -= max_steps;
                active[a] = 1;
                gpio_hal_write(kStepPin[a], true);
            }
        }
        gpio_hal_delay_us(STEP_PULSE_US);
        for (int a = 0; a < 3; a++) {
            if (active[a]) {
                gpio_hal_write(kStepPin[a], false);
                g_steps[a] += dir[a];
                switch (a) {
                    case 0: g_stepper.x_step_count++; break;
                    case 1: g_stepper.y_step_count++; break;
                    default: g_stepper.z_step_count++; break;
                }
            }
        }
        if (g_probe_sim_enabled) g_probe_sim_count++;
        update_position_from_steps();
        // Rampa de arranque de la sonda.
        double v0 = (double)cnf.start_speed / 60.0;
        double v = fmin(vmax, sqrt(v0 * v0 + 2.0 * probe_accel * tick * step_len));
        wait_next_tick(&next_tick_ns, step_len / v * 1.0e6);
    }
    if (result == -1) stepper_alarm_set(ALARM_HARD_LIMIT);
    if (result == -4) { stepper_alarm_set(ALARM_ESTOP); stepper_release(); }

    res.status = result;
    res.elapsed_s = (double)(gpio_hal_time_ns() - start_ns) / 1.0e9;
    probe_fill_position(&res);
    g_stepper.x_busy = g_stepper.y_busy = g_stepper.z_busy = false;
    const char* estado = result == -5 ? "CANCELADA"
                       : result == -4 ? "PARO DE EMERGENCIA"
                       : result == -1 ? "DETENIDA por limite"
                       : result == -2 ? "TIMEOUT"
                       : result == -3 ? "ERROR de configuracion"
                       : result == 1 ? (expect_triggered ? "CONTACTO" : "LIBERADA")
                       : (expect_triggered ? "sin contacto" : "sin liberar");
    const char* err = result == -5 ? "cancelada"
                    : result == -4 ? "estop"
                    : result == -1 ? "limite"
                    : result == -2 ? "timeout"
                    : result == -3 ? "config" : "ninguno";
    const char* eje = res.axis == 0 ? "X" : res.axis == 1 ? "Y" : res.axis == 2 ? "Z" : "XYZ";
    printf("Sonda: %s | eje=%s | pos=X%.3f Y%.3f Z%.3f | pasos=%ld,%ld,%ld | error=%s | t=%.3fs\n",
           estado, eje, res.pos[0], res.pos[1], res.pos[2],
           res.steps[0], res.steps[1], res.steps[2], err, res.elapsed_s);
    // Los motores quedan habilitados tras el palpado.
    return res;
}

// Movimiento lineal de sonda: avanza hasta que la sonda se activa o termina.
int stepper_probe_move_mm(float dx, float dy, float dz, float feed_mm_min) {
    return stepper_probe_move_mm_ex(dx, dy, dz, feed_mm_min, true);
}

// Sonda con condicion configurable (grblHAL G38.2..G38.5):
// expect_triggered = true  -> espera activacion de la sonda.
// expect_triggered = false -> espera liberacion de la sonda.
int stepper_probe_move_mm_ex(float dx, float dy, float dz, float feed_mm_min,
                            bool expect_triggered) {
    return stepper_probe_move_result(dx, dy, dz, feed_mm_min, expect_triggered).status;
}

// Movimiento relativo de un solo eje sin recorte de limites de software.
// Revisa el estop y el final hacia el que avanza en cada paso (usado por el
// retroceso del homing).
bool stepper_move_raw_mm(int axis, float delta_mm, float feed_mm_min,
                         bool* error) {
    if (error) *error = false;
    if (axis < 0 || axis > 2 || delta_mm == 0.0f) return false;
    MotionClaim claim;
    if (!claim.ok) { if (error) *error = true; return false; }

    long dsteps = lroundf(delta_mm * axis_steps_per_mm(axis));
    if (dsteps == 0) return false;

    if (feed_mm_min <= 0.0f) feed_mm_min = g_feed_rate;
    float effective_feed = feed_mm_min;   // el override no afecta al homing
    if (effective_feed <= 0.0f) effective_feed = DEFAULT_FEED_RATE;

    bool positive = (dsteps > 0);

    // Verificar estop y el final del sentido de avance ANTES de habilitar
    // motores o fijar direccion: ningun motor se mueve si hay un limite
    // activo en ese sentido.
    if (stepper_estop_triggered()) {
        if (error) *error = true;
        printf("*** PARO DE EMERGENCIA: movimiento cancelado\n");
        return false;
    }
    {
        bool min_t = false, max_t = false;
        limits_axis_triggered(axis, &min_t, &max_t);
        if (positive ? max_t : min_t) {
            if (error) *error = true;
            static const char* names[3] = { "X", "Y", "Z" };
            printf("*** FIN DE CARRERA %c%s activo: movimiento cancelado en X=%.3f Y=%.3f Z=%.3f\n",
                   names[axis][0], positive ? "+" : "-",
                   g_position.x, g_position.y, g_position.z);
            return false;
        }
    }

    if (!g_enabled[0] || !g_enabled[1] || !g_enabled[2]) {
        stepper_set_enable(true);
    }
    gpio_hal_write(kDirPin[axis], dir_level_for(axis, positive));
    gpio_hal_delay_us(DIR_SETUP_US);

    long abs_steps = labs(dsteps);
    double spm = axis_steps_per_mm(axis);
    double vmax = (double)effective_feed / 60.0;

    g_stepper.x_busy = g_stepper.y_busy = g_stepper.z_busy = true;
    int dir_step = positive ? 1 : -1;
    int64_t next_tick_ns = gpio_hal_time_ns();

    bool stopped = false;
    for (long i = 0; i < abs_steps; i++) {
        if (g_stop_req) { stopped = true; break; }
        if (stepper_estop_triggered()) { stopped = true; break; }
        bool min_t = false, max_t = false;
        limits_axis_triggered(axis, &min_t, &max_t);
        // Solo importa el final hacia el que se avanza; el que se deja atras
        // puede seguir activo mientras el eje se separa.
        if (positive ? max_t : min_t) { stopped = true; break; }
        gpio_hal_write(kStepPin[axis], true);
        gpio_hal_delay_us(STEP_PULSE_US);
        gpio_hal_write(kStepPin[axis], false);
        g_steps[axis] += dir_step;
        switch (axis) {
            case 0: g_stepper.x_step_count++; break;
            case 1: g_stepper.y_step_count++; break;
            default: g_stepper.z_step_count++; break;
        }
        update_position_from_steps();
        long from_end = (i < abs_steps - 1 - i) ? i : abs_steps - 1 - i;
        wait_next_tick(&next_tick_ns,
                       ramp_interval_us(axis, from_end / spm, vmax, spm));
    }

    update_position_from_steps();
    g_stepper.x_busy = g_stepper.y_busy = g_stepper.z_busy = false;
    if (stopped && error) *error = true;
    return !stopped;
}

// Movimiento raw que revisa los finales en cada paso y se detiene en cuanto se
// activa el final del sentido de avance. Evita empujar contra el tope.
bool stepper_move_raw_until_limit(int axis, float delta_mm, float feed_mm_min,
                                  float* moved_mm, bool* error) {
    if (moved_mm) *moved_mm = 0.0f;
    if (error) *error = false;
    if (axis < 0 || axis > 2 || delta_mm == 0.0f) return false;
    MotionClaim claim;
    if (!claim.ok) { if (error) *error = true; return false; }

    float spm = axis_steps_per_mm(axis);
    long dsteps = lroundf(delta_mm * spm);
    if (dsteps == 0) return false;

    if (feed_mm_min <= 0.0f) feed_mm_min = g_feed_rate;
    float effective_feed = feed_mm_min;   // el override no afecta al homing
    if (effective_feed <= 0.0f) effective_feed = DEFAULT_FEED_RATE;

    bool positive = (dsteps > 0);

    // Leer los finales ANTES de habilitar motores o fijar direccion.
    // Si el final del sentido de avance ya esta activo, no se mueve ni un
    // paso y se informa como limite encontrado (hit).
    if (stepper_estop_triggered()) {
        if (error) *error = true;
        printf("*** PARO DE EMERGENCIA: homing cancelado\n");
        return false;
    }
    bool min0 = false, max0 = false;
    limits_axis_triggered(axis, &min0, &max0);
    if (positive ? max0 : min0) {
        if (moved_mm) *moved_mm = 0.0f;
        return true;
    }
    // Si el final opuesto ya estaba activo al arrancar (el eje sale de el),
    // no se toma como error; solo cuenta si se activa durante el avance.
    bool opposite_at_start = positive ? min0 : max0;

    if (!g_enabled[0] || !g_enabled[1] || !g_enabled[2]) {
        stepper_set_enable(true);
    }
    gpio_hal_write(kDirPin[axis], dir_level_for(axis, positive));
    gpio_hal_delay_us(DIR_SETUP_US);

    long abs_steps = labs(dsteps);
    int dir_step = positive ? 1 : -1;
    double vmax = (double)effective_feed / 60.0;

    g_stepper.x_busy = g_stepper.y_busy = g_stepper.z_busy = true;
    int64_t next_tick_ns = gpio_hal_time_ns();

    long done = 0;
    bool hit = false;
    for (long i = 0; i < abs_steps; i++) {
        if (g_stop_req) { if (error) *error = true; break; }
        if (stepper_estop_triggered()) { if (error) *error = true; break; }
        bool min_t = false, max_t = false;
        limits_axis_triggered(axis, &min_t, &max_t);
        bool expected = positive ? max_t : min_t;
        bool opposite = positive ? min_t : max_t;
        if (expected) { hit = true; break; }
        if (opposite && !opposite_at_start) { if (error) *error = true; break; }
        gpio_hal_write(kStepPin[axis], true);
        gpio_hal_delay_us(STEP_PULSE_US);
        gpio_hal_write(kStepPin[axis], false);
        g_steps[axis] += dir_step;
        switch (axis) {
            case 0: g_stepper.x_step_count++; break;
            case 1: g_stepper.y_step_count++; break;
            default: g_stepper.z_step_count++; break;
        }
        done++;
        update_position_from_steps();
        wait_next_tick(&next_tick_ns, ramp_interval_us(axis, i / (double)spm, vmax, spm));
    }

    update_position_from_steps();
    g_stepper.x_busy = g_stepper.y_busy = g_stepper.z_busy = false;
    if (moved_mm) *moved_mm = (float)(done * dir_step) / spm;
    return hit;
}

// Movimiento absoluto de un eje (limites axis_min_pos..axis_max_pos).
void stepper_move_x_mm(float mm) {
    stepper_move_linear_mm(mm - g_position.x, 0.0f, 0.0f, g_feed_rate);
}

void stepper_move_y_mm(float mm) {
    stepper_move_linear_mm(0.0f, mm - g_position.y, 0.0f, g_feed_rate);
}

void stepper_move_z_mm(float mm) {
    stepper_move_linear_mm(0.0f, 0.0f, mm - g_position.z, g_feed_rate);
}

void stepper_relative_x_mm(float mm) { stepper_move_linear_mm(mm, 0.0f, 0.0f, g_feed_rate); }
void stepper_relative_y_mm(float mm) { stepper_move_linear_mm(0.0f, mm, 0.0f, g_feed_rate); }
void stepper_relative_z_mm(float mm) { stepper_move_linear_mm(0.0f, 0.0f, mm, g_feed_rate); }

void stepper_set_position(float x, float y, float z) {
    g_position.x = x;
    g_position.y = y;
    g_position.z = z;
    g_steps[0] = lroundf(x * axis_steps_per_mm(0));
    g_steps[1] = lroundf(y * axis_steps_per_mm(1));
    g_steps[2] = lroundf(z * axis_steps_per_mm(2));
    publish_live_position();
}

CncPosition stepper_get_position(void) {
    CncPosition p;
    p.x = g_live[0].load(std::memory_order_relaxed);
    p.y = g_live[1].load(std::memory_order_relaxed);
    p.z = g_live[2].load(std::memory_order_relaxed);
    return p;
}

void stepper_wake(void) {
    stepper_set_enable(true);
}

static void write_enable(bool enabled) {
    // Nivel configurable por eje (por defecto TB6600 activo-bajo: LOW = habilitado).
    for (int a = 0; a < 3; a++) {
        bool level = enabled ? (axis_en_level(a) != 0) : (axis_en_level(a) == 0);
        gpio_hal_write(kEnPin[a], level);
        g_enabled[a] = enabled;
    }
    g_stepper.x_enabled = enabled;
    g_stepper.y_enabled = enabled;
    g_stepper.z_enabled = enabled;
}

void stepper_set_enable(bool enabled) {
    // Los motores quedan sujetando entre lineas y movimientos: para soltarlos
    // hay que llamar a stepper_release().
    if (enabled) write_enable(true);
}

void stepper_release(void) {
    write_enable(false);
    limits_invalidate_homing();   // sin sujecion la posicion deja de ser fiable
}

void stepper_set_speed_mm_min(float speed_x, float speed_y, float speed_z) {
    // Se usa speed_x como avance base; speed_y/z se ignoran por ahora.
    (void)speed_y;
    (void)speed_z;
    if (speed_x > 0.0f) g_feed_rate = speed_x;
}

void stepper_set_feed_rate(float mm_min) {
    if (mm_min > 0.0f) g_feed_rate = mm_min;
}

float stepper_get_feed_rate(void) {
    return g_feed_rate;
}

void stepper_set_feed_override(int percent) {
    if (percent < 10) percent = 10;
    if (percent > 200) percent = 200;
    g_feed_override = percent;
}

int stepper_get_feed_override(void) {
    return g_feed_override;
}

bool stepper_any_moving(void) {
    return g_busy;
}

void stepper_cleanup(void) {
    stepper_release();
    for (int a = 0; a < 3; a++) {
        gpio_hal_write(kStepPin[a], false);
        gpio_hal_write(kDirPin[a], false);
        gpio_hal_write(kEnPin[a], axis_en_level(a) ? false : true);
    }
}
