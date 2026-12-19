#include "cnc_limits.h"
#include "gpio_hal.h"
#include "stepper.h"
#include "config.h"
#include "gcode.h"
#include <stdio.h>
#include <string.h>
#include <unistd.h>

// Static state
static LimitConfig g_limits[3];         // X=0, Y=1, Z=2 (cero-inicializado)
static HomingState g_homing_state[3] = {HOMING_IDLE, HOMING_IDLE, HOMING_IDLE};
static bool g_homed[3] = { false, false, false };
static bool g_all_homed = false;

// Antirrebote: el estado del final cambia solo tras N lecturas seguidas
// iguales. g_*_cnt > 0 acumula activo, < 0 acumula inactivo.
#define LIMIT_DEBOUNCE_SAMPLES 2
static int g_min_cnt[3] = { 0, 0, 0 };
static int g_max_cnt[3] = { 0, 0, 0 };

// Default homing parameters
static HomingParams g_homing_defaults[3] = {
    // X axis: seek 1000 mm/min, locate 250 mm/min, pull-off 5 mm, min limit, active low
    {1000.0f, 250.0f, 5.0f, true, true},
    // Y axis: seek 1000 mm/min, locate 250 mm/min, pull-off 5 mm, min limit, active low
    {1000.0f, 250.0f, 5.0f, true, true},
    // Z axis: seek 400 mm/min, locate 100 mm/min, pull-off 10 mm, min limit, active low
    {400.0f, 100.0f, 10.0f, true, true}
};

static bool limit_polarity(int override_val, bool global_active_low) {
    if (override_val < 0) return global_active_low;
    return override_val != 0;
}

// Configure limit switches for an axis
void limits_init(void) {
    const bool active_low = cnf.limit_active_low;

    // Initialize X axis limits (from config.h defaults)
    g_limits[0].gpio_min = LIMIT_X_MIN;   // GPIO4
    g_limits[0].gpio_max = LIMIT_X_MAX;   // GPIO18
    g_limits[0].min_active_low = limit_polarity(cnf.x_min_active_low, active_low);
    g_limits[0].max_active_low = limit_polarity(cnf.x_max_active_low, active_low);

    // Initialize Y axis limits (from config.h defaults)
    g_limits[1].gpio_min = LIMIT_Y_MIN;   // GPIO23
    g_limits[1].gpio_max = LIMIT_Y_MAX;   // GPIO24
    g_limits[1].min_active_low = limit_polarity(cnf.y_min_active_low, active_low);
    g_limits[1].max_active_low = limit_polarity(cnf.y_max_active_low, active_low);

    // Initialize Z axis limits (from config.h defaults)
    g_limits[2].gpio_min = LIMIT_Z_MIN;  // Z min: GPIO16
    g_limits[2].gpio_max = LIMIT_Z_MAX;  // Z max: GPIO16
    g_limits[2].min_active_low = limit_polarity(cnf.z_min_active_low, active_low);
    g_limits[2].max_active_low = limit_polarity(cnf.z_max_active_low, active_low);

    // Direccion y distancia de separacion (pull-off) configurables
    g_homing_defaults[0].use_min_limit = (cnf.x_home_dir < 0);
    g_homing_defaults[1].use_min_limit = (cnf.y_home_dir < 0);
    g_homing_defaults[2].use_min_limit = (cnf.z_home_dir < 0);
    g_homing_defaults[0].pull_off_distance = cnf.x_pulloff;
    g_homing_defaults[1].pull_off_distance = cnf.y_pulloff;
    g_homing_defaults[2].pull_off_distance = cnf.z_pulloff;
    g_homing_defaults[0].limit_active_low = active_low;
    g_homing_defaults[1].limit_active_low = active_low;
    g_homing_defaults[2].limit_active_low = active_low;

    // Los finales de carrera son entradas: no se configuran como salida.
    // Exportar y dejar como entrada con pull-up.
    gpio_hal_set_input_pullup(g_limits[0].gpio_min);
    gpio_hal_set_input_pullup(g_limits[0].gpio_max);
    gpio_hal_set_input_pullup(g_limits[1].gpio_min);
    gpio_hal_set_input_pullup(g_limits[1].gpio_max);
    gpio_hal_set_input_pullup(g_limits[2].gpio_min);
    gpio_hal_set_input_pullup(g_limits[2].gpio_max);

    printf("Limit switches initialized (1=NO activo en bajo, 0=NC activo en alto):\n");
    for (int a = 0; a < 3; a++) {
        limits_read(a);
        printf("  %c: MIN=GPIO%d raw=%d %s, MAX=GPIO%d raw=%d %s, active_low=%d/%d\n",
               "XYZ"[a],
               g_limits[a].gpio_min, gpio_hal_read_raw(g_limits[a].gpio_min),
               g_limits[a].triggered_min ? "TRIG" : "ok",
               g_limits[a].gpio_max, gpio_hal_read_raw(g_limits[a].gpio_max),
               g_limits[a].triggered_max ? "TRIG" : "ok",
               (int)g_limits[a].min_active_low, (int)g_limits[a].max_active_low);
    }
    for (int a = 0; a < 3; a++) {
        g_min_cnt[a] = 0;
        g_max_cnt[a] = 0;
        g_limits[a].triggered_min = false;
        g_limits[a].triggered_max = false;
    }
    for (int a = 0; a < 3; a++) {
        // Leer varias veces para que el antirrebote fije el estado inicial.
        for (int k = 0; k < LIMIT_DEBOUNCE_SAMPLES; k++) limits_read(a);
        if (g_limits[a].triggered_min || g_limits[a].triggered_max) {
            printf("AVISO: final %c en TRIG en reposo. Con NC el pin debe leer 0 (cerrado a GND).\n"
                   "       Ese sentido de movimiento quedara bloqueado.\n", "XYZ"[a]);
        }
    }
}

// Read limit switch state for an axis
// axis: 0=X, 1=Y, 2=Z
LimitState limits_read(int axis) {
    if (axis < 0 || axis > 2) return LIMIT_UNKNOWN;

    bool ok_min = false, ok_max = false;
    bool val_min = gpio_hal_read_ok(g_limits[axis].gpio_min, &ok_min);
    bool val_max = gpio_hal_read_ok(g_limits[axis].gpio_max, &ok_max);

    // Si un pin no se puede leer, no se considera disparado (evita falsos limites).
    bool min_triggered = val_min;
    bool max_triggered = val_max;

    // If active-low: 0 = triggered, 1 = not triggered
    if (g_limits[axis].min_active_low) {
        min_triggered = !val_min;
    }
    if (g_limits[axis].max_active_low) {
        max_triggered = !val_max;
    }
    // Si el GPIO esta inicializado y un final no se puede leer, se trata
    // como activado (fallo seguro): no se mueve el motor hacia un tope
    // cuyo estado se desconoce. Sin GPIO (pruebas host) no se dispara.
    if (!ok_min) min_triggered = (gpio_hal_fd >= 0);
    if (!ok_max) max_triggered = (gpio_hal_fd >= 0);

    // Antirrebote: cambio de estado solo con lecturas consecutivas iguales.
    if (min_triggered) {
        if (g_min_cnt[axis] < 0) g_min_cnt[axis] = 0;
        if (g_min_cnt[axis] < LIMIT_DEBOUNCE_SAMPLES) g_min_cnt[axis]++;
    } else {
        if (g_min_cnt[axis] > 0) g_min_cnt[axis] = 0;
        if (g_min_cnt[axis] > -LIMIT_DEBOUNCE_SAMPLES) g_min_cnt[axis]--;
    }
    if (max_triggered) {
        if (g_max_cnt[axis] < 0) g_max_cnt[axis] = 0;
        if (g_max_cnt[axis] < LIMIT_DEBOUNCE_SAMPLES) g_max_cnt[axis]++;
    } else {
        if (g_max_cnt[axis] > 0) g_max_cnt[axis] = 0;
        if (g_max_cnt[axis] > -LIMIT_DEBOUNCE_SAMPLES) g_max_cnt[axis]--;
    }
    min_triggered = g_min_cnt[axis] >= LIMIT_DEBOUNCE_SAMPLES;
    max_triggered = g_max_cnt[axis] >= LIMIT_DEBOUNCE_SAMPLES;

    // Update state
    g_limits[axis].state_min = min_triggered ? LIMIT_CLOSED : LIMIT_OPEN;
    g_limits[axis].state_max = max_triggered ? LIMIT_CLOSED : LIMIT_OPEN;

    // Update triggered flags
    g_limits[axis].triggered_min = min_triggered;
    g_limits[axis].triggered_max = max_triggered;

    return min_triggered ? LIMIT_CLOSED : LIMIT_OPEN;
}

// Check if min limit triggered for an axis
bool limits_min_triggered(int axis) {
    if (axis < 0 || axis > 2) return false;
    limits_read(axis);
    return g_limits[axis].triggered_min;
}

// Check if max limit triggered for an axis
bool limits_max_triggered(int axis) {
    if (axis < 0 || axis > 2) return false;
    limits_read(axis);
    return g_limits[axis].triggered_max;
}

// Check if any limit triggered on any axis
bool limits_any_triggered(void) {
    for (int i = 0; i < 3; i++) {
        if (limits_min_triggered(i) || limits_max_triggered(i)) return true;
    }
    return false;
}

bool limits_axis_triggered(int axis, bool* min_t, bool* max_t) {
    if (min_t) *min_t = false;
    if (max_t) *max_t = false;
    if (axis < 0 || axis > 2) return false;
    limits_read(axis);
    if (min_t) *min_t = g_limits[axis].triggered_min;
    if (max_t) *max_t = g_limits[axis].triggered_max;
    return g_limits[axis].triggered_min || g_limits[axis].triggered_max;
}

// Get limit config
LimitConfig limits_get_config(int axis) {
    if (axis < 0 || axis > 2) {
        LimitConfig cfg;
        memset(&cfg, 0, sizeof(cfg));
        return cfg;
    }
    return g_limits[axis];
}

// Set limit config (gpio_min, gpio_max, active_low polarities)
void limits_set_config(int axis, int gpio_min, int gpio_max,
                       bool min_active_low, bool max_active_low) {
    if (axis < 0 || axis > 2) return;

    g_limits[axis].gpio_min = gpio_min;
    g_limits[axis].gpio_max = gpio_max;
    g_limits[axis].min_active_low = min_active_low;
    g_limits[axis].max_active_low = max_active_low;
    g_min_cnt[axis] = 0;
    g_max_cnt[axis] = 0;
    g_limits[axis].triggered_min = false;
    g_limits[axis].triggered_max = false;

    // Re-initialize GPIO directions
    gpio_hal_set_input_pullup(gpio_min);
    gpio_hal_set_input_pullup(gpio_max);

    printf("Limit config updated for axis %d: MIN=GPIO%d, MAX=GPIO%d, min_active_low=%d, max_active_low=%d\n",
           axis, gpio_min, gpio_max, min_active_low, max_active_low);
}

// Homing real por eje: busca el final de carrera, retrocede apenas lo detecta
// y fija el cero del eje, sin volver a empujar el tope.
bool limits_homming_axis(int axis) {
    if (axis < 0 || axis > 2) return false;

    HomingParams params = g_homing_defaults[axis];
    g_homed[axis] = false;
    g_all_homed = false;

    float max_mm = cnf.x_max_travel;
    if (axis == 1) max_mm = cnf.y_max_travel;
    else if (axis == 2) max_mm = cnf.z_max_travel;

    bool toward_min = params.use_min_limit;
    int dir = toward_min ? -1 : 1;

    printf("Homing eje %d (%s), recorrido max %.1f mm\n",
           axis, toward_min ? "min" : "max", max_mm);

    // Los motores se habilitan dentro de stepper_move_raw_* solo despues de
    // verificar estop y finales de carrera.
    g_homing_state[axis] = HOMING_SEEK;

    // 1) Aproximacion rapida hasta el interruptor. Se revisa el sensor en
    // cada paso y se detiene en cuanto se activa (timeout por distancia).
    bool found = false;
    bool error = false;
    float limit_dist = max_mm + params.pull_off_distance + 10.0f;
    found = stepper_move_raw_until_limit(axis, dir * limit_dist,
                                         params.speed_seek, NULL, &error);
    if (error) {
        printf("Homing eje %d: ERROR, final inesperado o paro de emergencia\n", axis);
        g_homing_state[axis] = HOMING_IDLE;
        stepper_set_enable(false);
        return false;
    }
    if (!found) {
        printf("Homing eje %d: timeout (no se encontro el interruptor)\n", axis);
        g_homing_state[axis] = HOMING_IDLE;
        stepper_set_enable(false);
        return false;
    }

    // 2) Retroceso inmediato (pull-off) para salir del interruptor.
    // No se vuelve a empujar el tope: apenas se detecta, se separa.
    g_homing_state[axis] = HOMING_PULLOFF;
    bool pull_error = false;
    stepper_move_raw_mm(axis, -dir * params.pull_off_distance,
                        params.speed_locate, &pull_error);
    if (pull_error) {
        printf("Homing eje %d: ERROR al retroceder del interruptor\n", axis);
        g_homing_state[axis] = HOMING_IDLE;
        stepper_set_enable(false);
        return false;
    }

    // Verificar que el interruptor quedo libre tras el primer retroceso.
    bool min_t = false, max_t = false;
    limits_axis_triggered(axis, &min_t, &max_t);
    if (toward_min ? min_t : max_t) {
        printf("Homing eje %d: ERROR, el final sigue activo tras el retroceso\n", axis);
        g_homing_state[axis] = HOMING_IDLE;
        stepper_set_enable(false);
        return false;
    }

    // 3) Aproximacion lenta (locate) para repetir el disparo con precision.
    // Recorre como maximo el pull-off mas 2 mm; si no encuentra el final,
    // no se aborta: el retroceso final vuelve a separar el eje del tope.
    g_homing_state[axis] = HOMING_LOCATE;
    bool locate_error = false;
    float locate_dist = params.pull_off_distance + 2.0f;
    float locate_moved = 0.0f;
    bool located = stepper_move_raw_until_limit(axis, dir * locate_dist,
                                                params.speed_locate, &locate_moved,
                                                &locate_error);
    if (locate_error) {
        printf("Homing eje %d: ERROR en aproximacion lenta (final inesperado o estop)\n", axis);
        g_homing_state[axis] = HOMING_IDLE;
        stepper_set_enable(false);
        return false;
    }
    if (!located) {
        printf("Homing eje %d: AVISO, no se re-detecto el final en aproximacion lenta "
               "(recorrido %.1f mm); se usa el retroceso final\n", axis, locate_moved);
    }

    // 4) Retroceso final (pull-off) para quedar despegado del interruptor.
    g_homing_state[axis] = HOMING_PULLOFF;
    pull_error = false;
    stepper_move_raw_mm(axis, -dir * params.pull_off_distance,
                        params.speed_locate, &pull_error);
    if (pull_error) {
        printf("Homing eje %d: ERROR al retroceder del interruptor\n", axis);
        g_homing_state[axis] = HOMING_IDLE;
        stepper_set_enable(false);
        return false;
    }

    // 5) Verificar que el interruptor quedo libre tras el retroceso final.
    min_t = false;
    max_t = false;
    limits_axis_triggered(axis, &min_t, &max_t);
    if (toward_min ? min_t : max_t) {
        printf("Homing eje %d: ERROR, el final sigue activo tras el retroceso\n", axis);
        g_homing_state[axis] = HOMING_IDLE;
        stepper_set_enable(false);
        return false;
    }

    // Coordenada de maquina: 0 en MIN (coordenadas crecen hacia MAX) o
    // recorrido completo en MAX (coordenadas crecen hacia MIN).
    CncPosition p = stepper_get_position();
    const float coord = toward_min ? 0.0f : max_mm;
    switch (axis) {
        case 0: p.x = coord; break;
        case 1: p.y = coord; break;
        default: p.z = coord; break;
    }
    stepper_set_position(p.x, p.y, p.z);
    gcode_sync_position();

    g_homing_state[axis] = HOMING_DONE;
    g_homed[axis] = true;
    g_all_homed = g_homed[0] && g_homed[1] && g_homed[2];

    printf("Eje %d homed OK en limite %s\n", axis, toward_min ? "min" : "max");
    return true;
}

// Home all axes on startup
bool limits_home_all(void) {
    printf("Homing all axes...\n");
    bool ok = true;
    bool result[3] = { false, false, false };

    // Home Z first (raise up), then X, then Y. Si un eje falla se continua
    // con los demas para informar el estado de cada uno; el ciclo termina
    // con error si alguno fallo. Solo el estop detiene el ciclo completo.
    const int order[3] = { 2, 0, 1 };
    const char* names[3] = { "X", "Y", "Z" };
    for (int k = 0; k < 3; k++) {
        int axis = order[k];
        if (stepper_estop_triggered()) {
            printf("Homing detenido por PARO DE EMERGENCIA\n");
            ok = false;
            break;
        }
        result[axis] = limits_homming_axis(axis);
        if (result[axis]) {
            printf("%s axis homed\n", names[axis]);
        } else {
            printf("%s axis homing failed\n", names[axis]);
            ok = false;
        }
        if (k < 2) gpio_hal_delay_ms(500);
    }

    printf("Resultado homing: X=%s Y=%s Z=%s\n",
           result[0] ? "OK" : "FALLO",
           result[1] ? "OK" : "FALLO",
           result[2] ? "OK" : "FALLO");
    gcode_sync_position();
    stepper_set_enable(false);   // liberar drivers al terminar el homing
    printf(ok ? "All axes homed\n" : "Homing con errores\n");
    return ok;
}

// Get homing state
HomingState limits_get_homing_state(void) {
    // Return state of first axis (or combine all)
    return g_homing_state[0];
}

// Set homing state
void limits_set_homing_state(HomingState state) {
    for (int i = 0; i < 3; i++) {
        g_homing_state[i] = state;
    }
}

// Check if all axes are homed
bool limits_are_all_homed(void) {
    return g_all_homed;
}

// Get homing parameters for an axis
HomingParams limits_get_homing_params(int axis) {
    if (axis < 0 || axis > 2) {
        HomingParams params;
        memset(&params, 0, sizeof(params));
        return params;
    }
    return g_homing_defaults[axis];
}

// Set homing parameters for an axis
void limits_set_homing_params(int axis, float speed_seek,
                              float speed_locate,
                              float pull_off_distance,
                              bool use_min_limit,
                              bool limit_active_low) {
    if (axis < 0 || axis > 2) return;

    g_homing_defaults[axis].speed_seek = speed_seek;
    g_homing_defaults[axis].speed_locate = speed_locate;
    g_homing_defaults[axis].pull_off_distance = pull_off_distance;
    g_homing_defaults[axis].use_min_limit = use_min_limit;

    // Apply active-low to both min and max
    g_limits[axis].min_active_low = limit_active_low;
    g_limits[axis].max_active_low = limit_active_low;

    printf("Homing params set for axis %d: seek=%.1f, locate=%.1f, pull-off=%.1f, min_limit=%d\n",
           axis, speed_seek, speed_locate, pull_off_distance, use_min_limit);
}

// Report homing status to OLED
void limits_report_status(void) {
    printf("Homing status:\n");
    for (int i = 0; i < 3; i++) {
        printf("  Axis %d: %s\n", i,
               g_homing_state[i] == HOMING_DONE ? "HOMING_DONE" :
               g_homing_state[i] == HOMING_IDLE ? "HOMING_IDLE" :
               g_homing_state[i] == HOMING_SEEK ? "HOMING_SEEK" :
               g_homing_state[i] == HOMING_LOCATE ? "HOMING_LOCATE" :
               g_homing_state[i] == HOMING_PULLOFF ? "HOMING_PULLOFF" : "UNKNOWN");
    }
    printf("All homed: %s\n", g_all_homed ? "true" : "false");
}