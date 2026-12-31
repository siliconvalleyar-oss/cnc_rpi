#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdarg.h>

// Configuracion en tiempo de ejecucion: cnc.conf (clave = valor).
// Los valores de config.h son los predeterminados; el archivo los sobreescribe.

void config_axis_mm_range(int axis, double* lo, double* hi) {
    float travel = axis == 0 ? cnf.x_max_travel
                            : (axis == 1 ? cnf.y_max_travel : cnf.z_max_travel);
    int home_dir = axis == 0 ? cnf.x_home_dir
                             : (axis == 1 ? cnf.y_home_dir : cnf.z_home_dir);
    if (home_dir > 0) {
        // Home en MAX: 0 en el home, recorrido negativo hacia MIN.
        if (lo) *lo = -(double)travel;
        if (hi) *hi = 0.0;
    } else {
        // Home en MIN: 0 en el home, recorrido positivo hacia MAX.
        if (lo) *lo = 0.0;
        if (hi) *hi = (double)travel;
    }
}

void config_set_defaults(CncConfig* c) {
    if (!c) return;
    memset(c, 0, sizeof(*c));

    c->x_steps_per_mm = X_STEPS_PER_MM;
    c->y_steps_per_mm = Y_STEPS_PER_MM;
    c->z_steps_per_mm = Z_STEPS_PER_MM;
    c->x_max_travel = X_MAX_TRAVEL;
    c->y_max_travel = Y_MAX_TRAVEL;
    c->z_max_travel = Z_MAX_TRAVEL;
    c->default_feed = DEFAULT_FEED_RATE;
    c->arc_tolerance = 0.01f;
    c->start_speed = 60.0f;      // mm/min
    c->x_accel = 300.0f;         // mm/s^2
    c->y_accel = 300.0f;
    c->z_accel = 300.0f;
    c->x_max_rate = 1000.0f;
    c->y_max_rate = 1000.0f;
    c->z_max_rate = 1000.0f;

    c->soft_limits = true;
    c->alarm_enabled = true;
    c->require_homing = true;
    c->auto_home_on_start = false;
    c->zero_after_home = false;
    c->limit_active_low = false;   // NC (normalmente cerrado): pulsado lee HIGH
    // -1 = heredar limit_active_low; 1 = NO (activo en bajo), 0 = NC (activo en alto)
    c->x_min_active_low = -1;
    c->x_max_active_low = -1;
    c->y_min_active_low = -1;
    c->y_max_active_low = -1;
    c->z_min_active_low = -1;
    c->z_max_active_low = -1;

    c->x_invert_dir = false;
    c->y_invert_dir = false;
    c->z_invert_dir = false;
    c->x_en_level = 0;   // TB6600 activo-bajo (LOW = habilitado)
    c->y_en_level = 0;
    c->z_en_level = 0;
    c->x_home_dir = -1;  // X hacia MIN
    c->y_home_dir = -1;  // Y hacia MIN
    c->z_home_dir = +1;  // Z hacia MAX (arriba)
    c->x_pulloff = 5.0f;
    c->y_pulloff = 5.0f;
    c->z_pulloff = 10.0f;

    // Sonda en GPIO18, activa en bajo (igual que cnc.conf).
    c->probe_pin = 18;
    c->probe_active_low = true;
    c->probe_timeout_ms = 5000;

    c->spindle_pin = SPINDLE_PIN;
    c->coolant_pin = COOLANT_PIN;
    c->spindle_level = 1;  // activo en alto
    c->coolant_level = 1;

    c->beep_pin = BEEP_PIN;
    c->beep_level = 1;  // activo en alto

    c->estop_pin = -1;          // sin paro de emergencia por defecto
    c->estop_active_low = true;

    snprintf(c->gcode_dir, sizeof(c->gcode_dir), "%s", GCODE_DIR);
    snprintf(c->serial_port, sizeof(c->serial_port), "%s", "ttyAMA0");
    c->tcp_port = 2323;   // servidor GRBL TCP para ncSender
}

// ---------------------- utilidades de parseo --------------------------------

static char* trim(char* s) {
    while (*s && isspace((unsigned char)*s)) s++;
    size_t n = strlen(s);
    while (n > 0 && isspace((unsigned char)s[n - 1])) s[--n] = '\0';
    return s;
}

static void lower(char* s) {
    for (; *s; s++) *s = (char)tolower((unsigned char)*s);
}

static bool parse_bool(const char* v) {
    char b[16];
    snprintf(b, sizeof b, "%s", v);
    lower(b);
    return strcmp(b, "1") == 0 || strcmp(b, "true") == 0 ||
           strcmp(b, "on") == 0 || strcmp(b, "yes") == 0 ||
           strcmp(b, "si") == 0 || strcmp(b, "s") == 0;
}

enum KeyType { K_F, K_B, K_I, K_S };

struct Key {
    const char* name;
    KeyType type;
    void* ptr;
    size_t size;
};

static size_t build_table(CncConfig* c, Key* t) {
    size_t n = 0;
#define ADD_F(name, field) t[n++] = { name, K_F, &c->field, 0 }
#define ADD_B(name, field) t[n++] = { name, K_B, &c->field, 0 }
#define ADD_I(name, field) t[n++] = { name, K_I, &c->field, 0 }
#define ADD_S(name, field) t[n++] = { name, K_S, c->field, sizeof(c->field) }
    ADD_F("x_steps_per_mm", x_steps_per_mm);
    ADD_F("y_steps_per_mm", y_steps_per_mm);
    ADD_F("z_steps_per_mm", z_steps_per_mm);
    ADD_F("x_max_travel", x_max_travel);
    ADD_F("x_travel", x_max_travel);
    ADD_F("y_max_travel", y_max_travel);
    ADD_F("y_travel", y_max_travel);
    ADD_F("z_max_travel", z_max_travel);
    ADD_F("z_travel", z_max_travel);
    ADD_F("default_feed", default_feed);
    ADD_F("arc_tolerance", arc_tolerance);
    ADD_F("start_speed", start_speed);
    ADD_F("x_accel", x_accel);
    ADD_F("y_accel", y_accel);
    ADD_F("z_accel", z_accel);
    ADD_F("x_max_rate", x_max_rate);
    ADD_F("y_max_rate", y_max_rate);
    ADD_F("z_max_rate", z_max_rate);
    ADD_B("soft_limits", soft_limits);
    ADD_B("alarm_enabled", alarm_enabled);
    ADD_B("require_homing", require_homing);
    ADD_B("auto_home_on_start", auto_home_on_start);
    ADD_B("zero_after_home", zero_after_home);
    ADD_B("limit_active_low", limit_active_low);
    ADD_I("x_min_active_low", x_min_active_low);
    ADD_I("x_max_active_low", x_max_active_low);
    ADD_I("y_min_active_low", y_min_active_low);
    ADD_I("y_max_active_low", y_max_active_low);
    ADD_I("z_min_active_low", z_min_active_low);
    ADD_I("z_max_active_low", z_max_active_low);
    ADD_B("x_invert_dir", x_invert_dir);
    ADD_B("y_invert_dir", y_invert_dir);
    ADD_B("z_invert_dir", z_invert_dir);
    ADD_I("x_en_level", x_en_level);
    ADD_I("y_en_level", y_en_level);
    ADD_I("z_en_level", z_en_level);
    ADD_I("x_home_dir", x_home_dir);
    ADD_I("y_home_dir", y_home_dir);
    ADD_I("z_home_dir", z_home_dir);
    ADD_F("x_pulloff", x_pulloff);
    ADD_F("y_pulloff", y_pulloff);
    ADD_F("z_pulloff", z_pulloff);
    ADD_I("probe_pin", probe_pin);
    ADD_B("probe_active_low", probe_active_low);
    ADD_I("probe_timeout_ms", probe_timeout_ms);
    ADD_I("spindle_pin", spindle_pin);
    ADD_I("coolant_pin", coolant_pin);
    ADD_I("spindle_level", spindle_level);
    ADD_I("coolant_level", coolant_level);
    ADD_I("beep_pin", beep_pin);
    ADD_I("beep_level", beep_level);
    ADD_I("estop_pin", estop_pin);
    ADD_B("estop_active_low", estop_active_low);
    ADD_S("gcode_dir", gcode_dir);
    ADD_S("serial_port", serial_port);
    ADD_I("tcp_port", tcp_port);
#undef ADD_F
#undef ADD_B
#undef ADD_I
#undef ADD_S
    return n;
}

bool config_load(const char* path, CncConfig* c) {
    if (!path || !c) return false;
    FILE* f = fopen(path, "r");
    if (!f) return false;

    Key table[64];
    size_t nkeys = build_table(c, table);
    char buf[512];
    int ln = 0;
    while (fgets(buf, sizeof buf, f)) {
        ln++;
        char* hash = strchr(buf, '#');
        if (hash) *hash = '\0';
        char* s = trim(buf);
        if (!*s) continue;
        char* eq = strchr(s, '=');
        if (!eq) {
            printf("cnc.conf:%d: falta '='\n", ln);
            continue;
        }
        *eq = '\0';
        char* k = trim(s);
        char* v = trim(eq + 1);
        lower(k);
        bool found = false;
        for (size_t i = 0; i < nkeys; i++) {
            if (strcmp(k, table[i].name) != 0) continue;
            found = true;
            switch (table[i].type) {
                case K_F: *(float*)table[i].ptr = (float)atof(v); break;
                case K_B: *(bool*)table[i].ptr = parse_bool(v); break;
                case K_I: *(int*)table[i].ptr = (int)strtol(v, NULL, 0); break;
                case K_S: snprintf((char*)table[i].ptr, table[i].size, "%s", v); break;
            }
            break;
        }
        if (!found) printf("cnc.conf:%d: clave desconocida '%s'\n", ln, k);
    }
    fclose(f);

    // Saneamiento basico
    if (c->arc_tolerance < 0.001f) c->arc_tolerance = 0.01f;
    if (c->x_steps_per_mm <= 0) c->x_steps_per_mm = X_STEPS_PER_MM;
    if (c->y_steps_per_mm <= 0) c->y_steps_per_mm = Y_STEPS_PER_MM;
    if (c->z_steps_per_mm <= 0) c->z_steps_per_mm = Z_STEPS_PER_MM;
    if (c->x_max_travel <= 0) c->x_max_travel = X_MAX_TRAVEL;
    if (c->y_max_travel <= 0) c->y_max_travel = Y_MAX_TRAVEL;
    if (c->z_max_travel <= 0) c->z_max_travel = Z_MAX_TRAVEL;
    if (c->default_feed <= 0) c->default_feed = DEFAULT_FEED_RATE;
    if (c->x_pulloff < 0) c->x_pulloff = 5.0f;
    if (c->y_pulloff < 0) c->y_pulloff = 5.0f;
    if (c->z_pulloff < 0) c->z_pulloff = 10.0f;
    if (c->probe_timeout_ms < 0) c->probe_timeout_ms = 5000;
    if (c->tcp_port < -1 || c->tcp_port > 65535) c->tcp_port = 2323;
    if (c->start_speed <= 0) c->start_speed = 60.0f;
    if (c->x_accel <= 0) c->x_accel = 300.0f;
    if (c->y_accel <= 0) c->y_accel = 300.0f;
    if (c->z_accel <= 0) c->z_accel = 300.0f;
    if (c->x_max_rate <= 0) c->x_max_rate = 1000.0f;
    if (c->y_max_rate <= 0) c->y_max_rate = 1000.0f;
    if (c->z_max_rate <= 0) c->z_max_rate = 1000.0f;

    // GPIO14/15 son TXD/RXD del UART (ttyAMA0/ttyS0). Si el servidor serie
    // esta habilitado no se pueden usar como salidas/entradas: reclamarlos
    // como GPIO deja el puerto serie sin comunicacion.
    if (strcmp(c->serial_port, "-1") != 0) {
        struct { const char* name; int* pin; } uart_pins[] = {
            { "spindle_pin", &c->spindle_pin },
            { "coolant_pin", &c->coolant_pin },
            { "probe_pin",   &c->probe_pin },
            { "beep_pin",    &c->beep_pin },
            { "estop_pin",   &c->estop_pin },
        };
        for (const auto& up : uart_pins) {
            if (*up.pin == 14 || *up.pin == 15) {
                printf("AVISO cnc.conf: %s = GPIO%d es el UART (%s); se deshabilita (use -1 u otro GPIO)\n",
                       up.name, *up.pin, c->serial_port);
                *up.pin = -1;
            }
        }
    }
    config_validate(c);
    return true;
}

bool config_validate(const CncConfig* c) {
    if (!c) return false;
    int warns = 0;
    auto warn = [&](const char* fmt, ...) {
        va_list ap;
        va_start(ap, fmt);
        printf("AVISO cnc.conf: ");
        vprintf(fmt, ap);
        printf("\n");
        va_end(ap);
        warns++;
    };

    // Valores numericos
    if (c->x_steps_per_mm <= 0 || c->y_steps_per_mm <= 0 || c->z_steps_per_mm <= 0)
        warn("pasos/mm debe ser > 0");
    if (c->x_max_travel <= 0 || c->y_max_travel <= 0 || c->z_max_travel <= 0)
        warn("recorrido maximo debe ser > 0");
    if (c->default_feed <= 0) warn("default_feed debe ser > 0");
    if (c->arc_tolerance <= 0) warn("arc_tolerance debe ser > 0");
    if (c->start_speed <= 0) warn("start_speed debe ser > 0");
    if (c->x_accel <= 0 || c->y_accel <= 0 || c->z_accel <= 0)
        warn("aceleracion (x/y/z_accel) debe ser > 0");
    if (c->x_home_dir != -1 && c->x_home_dir != 1) warn("x_home_dir debe ser -1 o +1");
    if (c->y_home_dir != -1 && c->y_home_dir != 1) warn("y_home_dir debe ser -1 o +1");
    if (c->z_home_dir != -1 && c->z_home_dir != 1) warn("z_home_dir debe ser -1 o +1");
    if (c->x_pulloff < 0 || c->y_pulloff < 0 || c->z_pulloff < 0)
        warn("pulloff no puede ser negativo");
    if (c->probe_timeout_ms < 0) warn("probe_timeout_ms no puede ser negativo");
    if (c->x_en_level != 0 && c->x_en_level != 1) warn("x_en_level debe ser 0 o 1");
    if (c->y_en_level != 0 && c->y_en_level != 1) warn("y_en_level debe ser 0 o 1");
    if (c->z_en_level != 0 && c->z_en_level != 1) warn("z_en_level debe ser 0 o 1");
    if (c->spindle_level != 0 && c->spindle_level != 1) warn("spindle_level debe ser 0 o 1");
    if (c->coolant_level != 0 && c->coolant_level != 1) warn("coolant_level debe ser 0 o 1");
    if (c->beep_level != 0 && c->beep_level != 1) warn("beep_level debe ser 0 o 1");
    if (c->tcp_port != -1 && (c->tcp_port < 1 || c->tcp_port > 65535))
        warn("tcp_port debe ser -1 o 1..65535");

    // Puerto serie: -1 deshabilitado, cualquier otro valor habilita la comunicacion serial
    if (strcmp(c->serial_port, "-1") == 0) {
        // Asegurar que valga "-1"
    }

    // Pines configurables: -1 (sin uso) o 0..27
    struct Pin { const char* name; int pin; } cfg_pins[] = {
        { "probe_pin", c->probe_pin },
        { "spindle_pin", c->spindle_pin },
        { "coolant_pin", c->coolant_pin },
        { "beep_pin", c->beep_pin },
        { "estop_pin", c->estop_pin },
    };
    for (const Pin& p : cfg_pins) {
        if (p.pin != -1 && (p.pin < 0 || p.pin > 27))
            warn("%s = %d fuera de rango (use -1 o 0..27)", p.name, p.pin);
    }

    // Pines duplicados entre salidas/entradas configuradas y pines fijos.
    struct Used { const char* name; int pin; } used[32];
    int nused = 0;
    auto add = [&](const char* name, int pin) {
        if (pin < 0 || pin > 27) return;
        for (int i = 0; i < nused; i++) {
            if (used[i].pin == pin) {
                warn("pin GPIO%d repetido: %s y %s", pin, used[i].name, name);
                return;
            }
        }
        if (nused < 32) used[nused++] = { name, pin };
    };
    add("STEP_X", STEP_PIN_X); add("DIR_X", DIR_PIN_X); add("EN_X", EN_PIN_X);
    add("STEP_Y", STEP_PIN_Y); add("DIR_Y", DIR_PIN_Y); add("EN_Y", EN_PIN_Y);
    add("STEP_Z", STEP_PIN_Z); add("DIR_Z", DIR_PIN_Z); add("EN_Z", EN_PIN_Z);
    add("LIMIT_X_MIN", LIMIT_X_MIN); add("LIMIT_X_MAX", LIMIT_X_MAX);
    add("LIMIT_Y_MIN", LIMIT_Y_MIN); add("LIMIT_Y_MAX", LIMIT_Y_MAX);
    add("LIMIT_Z_MIN", LIMIT_Z_MIN); add("LIMIT_Z_MAX", LIMIT_Z_MAX);
    for (const Pin& p : cfg_pins) add(p.name, p.pin);
    return warns == 0;
}

bool config_save(const char* path, const CncConfig* c) {
    if (!path || !c) return false;
    FILE* f = fopen(path, "w");
    if (!f) {
        printf("No se pudo escribir %s\n", path);
        return false;
    }
    CncConfig copy = *c;   // la tabla necesita punteros no-const
    Key table[64];
    size_t nkeys = build_table(&copy, table);
    fprintf(f, "# cnc.conf - generado por el firmware (v%s)\n", VERSION);
    fprintf(f, "# clave = valor\n");
    for (size_t i = 0; i < nkeys; i++) {
        // Evitar escribir los alias x_travel/y_travel/z_travel (solo canonicos).
        if (strstr(table[i].name, "_travel") && !strstr(table[i].name, "max_travel"))
            continue;
        switch (table[i].type) {
            case K_F: fprintf(f, "%s = %g\n", table[i].name, *(float*)table[i].ptr); break;
            case K_B: fprintf(f, "%s = %d\n", table[i].name, *(bool*)table[i].ptr ? 1 : 0); break;
            case K_I: fprintf(f, "%s = %d\n", table[i].name, *(int*)table[i].ptr); break;
            case K_S: fprintf(f, "%s = %s\n", table[i].name, (char*)table[i].ptr); break;
        }
    }
    fclose(f);
    return true;
}
