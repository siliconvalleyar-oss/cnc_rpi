#include "gcode.h"
#include "config.h"
#include "stepper.h"
#include "cnc_limits.h"
#include "gpio_hal.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <poll.h>
#include <unistd.h>
#include <string>
#include <vector>
#include <map>
#include <fstream>
#include <mutex>

// Interprete G-code (RS274/NGC basico) para 3 ejes, basado en la semantica
// de grblHAL (ver docs/LEARNINGS.md).
// Soportado: G0 G1 G2 G3 G4 G17-19 G20 G21 G28 G30/G30.1 G38.2-38.5 G43.1/G49
//            G53 G54-59 G54.1 G80-83 G90 G91 G92 G92.1 G94 G98 G99
//            (no-op: G40 G61 G64 G91.1)
//            M0 M1 M2 M3 M4 M5 M6 M7 M8 M9 M10 M11 M18 M30 M61 M84 M98 M99 M114
//            Variables #n con expresiones y control O<num> IF/ELSE/ENDIF.
// No soportado (se informa como error): G43/G43.2 (sin tabla de herramientas),
//            G93/G95, G90.1.

namespace {

enum LineResult { LR_OK, LR_END, LR_ERR, LR_STOP, LR_RET };
enum Res { RS_OK, RS_STOP, RS_ERR };

struct Modal {
    int  motion = 800;            // G*10: 0,10,20,30,800,810,820,830
    int  plane = 17;
    bool metric = true, absolute = true, retract_old = true;
    bool arc_abs = false;              // G90.1 (centro IJK absoluto) / G91.1 (incremental)
    int  cs = 54;
    double feed = DEFAULT_FEED_RATE;   // mm/min
    double spindle_speed = 0;
    int  spindle = 0;                  // 0 off, 3 cw, 4 ccw
    bool coolant = false;
    int  tool = 0, loaded_tool = -1;
    double g5x[6 + 21][3] = {};        // G54..G59 + G54.1 P0..P20
    double g92[3] = {0, 0, 0};
    double tlo[3] = {0, 0, 0};         // offset de longitud de herramienta (G43.1)
    double g30[3] = {0, 0, 0};         // posicion segura secundaria (G30/G30.1)
    double pos[3] = {0, 0, 0};         // posicion de maquina (mm)
    double c_r = 0, c_z = 0, c_q = 0, c_p = 0;
    bool have_r = false, have_z = false;
};

Modal M;
int g_line = 0;
bool g_stop = false;
bool g_z_clamp_warned = false;

// Alarma enclavada: tras un final de carrera, paro de emergencia o aborto en
// movimiento, la maquina queda bloqueada hasta $H o $X.
volatile bool g_alarm = false;
volatile int g_alarm_code = 0;
volatile bool g_alarm_event = false;

// Serializa el uso del interprete entre el menu y el ejecutor de ncSender.
std::mutex g_exec_mu;
// Margen (mm) por encima del tope de Z que se limita al tope en vez de fallar,
// para alturas de retraccion positivas (p.ej. G0 Z5) con Z=0 arriba.
constexpr double Z_CLAMP_MARGIN_MM = 10.0;

// Señales de subprogramas M98/M99 entre el interprete y el ejecutor de archivo.
bool g_sub_return = false;
bool g_pending_call = false;
int g_call_p = 0;
long g_call_l = 1;

constexpr int WCS_G54_1_COUNT = 21;    // G54.1 P0..P20
constexpr int WCS_G54_1_BASE = 100;    // M.cs = 100 + P para G54.1

// Variables #n (persisten durante la sesion).
std::map<int, double> g_vars;
std::string clean_line(const std::string& raw);

// Progreso de ejecucion (leido por el hilo del OLED).
volatile bool g_running = false;
volatile bool g_paused = false;
char g_file_name[128] = "";
volatile int g_total_lines = 0;
volatile int64_t g_start_ns = 0;

// Modo serial/TCP: sin pausas interactivas; hold y stop por flags.
volatile bool g_serial_mode = false;
volatile bool g_hold_req = false;
volatile bool g_stop_req = false;

// Ultimo palpado (para [PRB:...]).
double g_prb[3] = { 0.0, 0.0, 0.0 };
bool g_prb_ok = false;
volatile bool g_prb_pending = false;

// Pausa/parada pedidas desde el teclado.
bool g_console_hold = false;
bool g_console_quit = false;

struct Words {
    bool has[26];
    double v[26];
    std::vector<int> g;      // G*10
    std::vector<int> m;      // M
    Words() { memset(has, 0, sizeof has); memset(v, 0, sizeof v); }
};

inline bool H(const Words& w, char c) { return w.has[c - 'A']; }
inline double V(const Words& w, char c) { return w.v[c - 'A']; }

// Indice de la cuenta de trabajo activa en M.g5x[].
int wcs_index(void) {
    if (M.cs >= 54 && M.cs <= 59) return M.cs - 54;
    if (M.cs >= WCS_G54_1_BASE && M.cs < WCS_G54_1_BASE + WCS_G54_1_COUNT)
        return 6 + (M.cs - WCS_G54_1_BASE);
    return 0;
}

// Offset total activo: WPos = MPos - g5x - g92 - TLO (igual que grblHAL).
double wco(int a) { return M.g5x[wcs_index()][a] + M.g92[a] + M.tlo[a]; }

// Persistencia de cuentas de trabajo G54..G59 en wcs.conf (como grblHAL las
// guarda en EEPROM; aqui en un archivo junto a cnc.conf).
void wcs_save(void) {
    FILE* f = fopen("wcs.conf", "w");
    if (!f) return;
    fprintf(f, "# wcs.conf - offsets de trabajo G54..G59 y posicion G30 (mm)\n");
    for (int i = 0; i < 6; i++)
        fprintf(f, "G%d %.6f %.6f %.6f\n", 54 + i,
                M.g5x[i][0], M.g5x[i][1], M.g5x[i][2]);
    for (int p = 0; p < WCS_G54_1_COUNT; p++)
        fprintf(f, "G54.1 P%d %.6f %.6f %.6f\n", p,
                M.g5x[6 + p][0], M.g5x[6 + p][1], M.g5x[6 + p][2]);
    fprintf(f, "G30 %.6f %.6f %.6f\n", M.g30[0], M.g30[1], M.g30[2]);
    fclose(f);
}

void wcs_load(void) {
    FILE* f = fopen("wcs.conf", "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n') continue;
        char name[16];
        double x, y, z;
        if (sscanf(line, "%15s", name) != 1) continue;
        if (name[0] != 'G') continue;
        if (strcmp(name, "G54.1") == 0) {
            int p = -1;
            if (sscanf(line, "%*s P%d %lf %lf %lf", &p, &x, &y, &z) != 4) continue;
            if (p < 0 || p >= WCS_G54_1_COUNT) continue;
            M.g5x[6 + p][0] = x;
            M.g5x[6 + p][1] = y;
            M.g5x[6 + p][2] = z;
            continue;
        }
        if (sscanf(line, "%*s %lf %lf %lf", &x, &y, &z) != 3) continue;
        int cs = atoi(name + 1);
        if (cs == 30) {
            M.g30[0] = x;
            M.g30[1] = y;
            M.g30[2] = z;
            continue;
        }
        if (cs < 54 || cs > 59) continue;
        M.g5x[cs - 54][0] = x;
        M.g5x[cs - 54][1] = y;
        M.g5x[cs - 54][2] = z;
    }
    fclose(f);
}

// ------------------------- control de consola --------------------------------
int read_ctrl_nb(void) {
    struct pollfd pfd = { STDIN_FILENO, POLLIN, 0 };
    if (poll(&pfd, 1, 0) <= 0 || !(pfd.revents & POLLIN)) return -1;
    char c = 0;
    if (read(STDIN_FILENO, &c, 1) != 1) return -1;
    return (unsigned char)c;
}

void drain_line(void) {
    while (read_ctrl_nb() >= 0) {}
}

// Espera Enter/'r' para seguir; 'q' cancela. Devuelve false si se cancelo.
bool wait_user(const char* msg) {
    if (g_serial_mode) {              // esperar Resume (~) de ncSender
        printf("%s (pulse Resume en ncSender)\n", msg);
        g_hold_req = true;
        g_paused = true;
        while (g_hold_req && !g_stop_req) gpio_hal_delay_ms(10);
        g_paused = false;
        return !g_stop_req;
    }
    printf("\n%s\n", msg);
    fflush(stdout);
    drain_line();
    g_paused = true;
    bool ok = false;
    for (;;) {
        struct pollfd pfd = { STDIN_FILENO, POLLIN, 0 };
        if (poll(&pfd, 1, 200) > 0 && (pfd.revents & POLLIN)) {
            char c = 0;
            if (read(STDIN_FILENO, &c, 1) == 1) {
                if (c == 'q' || c == 'Q') { ok = false; break; }
                if (c == 'r' || c == 'R' || c == '\n' || c == '\r' || c == ' ') {
                    drain_line();
                    ok = true;
                    break;
                }
            }
        }
    }
    g_paused = false;
    return ok;
}

// Lee el teclado sin bloquear: 'p' pausa, 'r'/Enter reanuda, 'q' detiene.
// Se llama entre lineas y tambien durante cada movimiento.
void console_poll(void) {
    if (g_serial_mode) return;
    int c = read_ctrl_nb();
    if (c < 0) return;
    if (c == 'q' || c == 'Q') {
        g_console_quit = true;
        stepper_request_stop();
    } else if ((c == 'p' || c == 'P') && !g_console_hold) {
        drain_line();
        g_console_hold = true;
        g_paused = true;
        stepper_set_hold(true);
        printf("\n[PAUSA] Enter/r = reanudar, q = detener.\n");
        fflush(stdout);
    } else if (g_console_hold && (c == 'r' || c == 'R' || c == '\n' || c == ' ')) {
        drain_line();
        g_console_hold = false;
        g_paused = false;
        stepper_set_hold(false);
        printf("[REANUDAR]\n");
        fflush(stdout);
    }
}

// Devuelve 1 = continuar, -1 = cancelar.
int console_control_check(void) {
    if (g_serial_mode) {
        if (g_stop_req) return -1;
        if (g_hold_req) {
            g_paused = true;
            while (g_hold_req && !g_stop_req) gpio_hal_delay_ms(10);
            g_paused = false;
            if (g_stop_req) return -1;
        }
        return 1;
    }
    console_poll();
    while (g_console_hold && !g_console_quit && !g_stop) {
        gpio_hal_delay_ms(20);
        console_poll();
    }
    return g_console_quit ? -1 : 1;
}

LineResult fail(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
LineResult fail(const char* fmt, ...) {
    char b[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(b, sizeof b, fmt, ap);
    va_end(ap);
    if (g_line > 0) printf("*** ERROR L%d: %s\n", g_line, b);
    else printf("*** ERROR: %s\n", b);
    return LR_ERR;
}

void modal_reset(void) {
    M.motion = 800;
    M.plane = 17;
    M.metric = true;
    M.absolute = true;
    M.retract_old = true;
    M.arc_abs = false;
    M.feed = cnf.default_feed > 0 ? cnf.default_feed : DEFAULT_FEED_RATE;
    M.spindle_speed = 0;
    M.coolant = false;
    M.have_r = M.have_z = false;
    M.cs = 54;
}

// ------------------------- expresiones y variables # ---------------------------
struct ExprParser {
    std::string s;
    size_t p = 0;
    std::string err;
    bool ok = true;

    explicit ExprParser(std::string in) {
        for (char& c : in) s += (char)toupper((unsigned char)c);
    }
    void skip() { while (p < s.size() && isspace((unsigned char)s[p])) p++; }
    bool word(const char* kw) {
        skip();
        size_t n = strlen(kw);
        if (p + n <= s.size() && s.compare(p, n, kw) == 0) { p += n; return true; }
        return false;
    }
    double fail(const char* msg) {
        if (ok) { ok = false; err = msg; }
        return 0.0;
    }
    double parse_or() {
        double v = parse_and();
        while (ok && word("OR")) {
            double r = parse_and();
            v = (v != 0.0 || r != 0.0) ? 1.0 : 0.0;
        }
        return v;
    }
    double parse_and() {
        double v = parse_not();
        while (ok && word("AND")) {
            double r = parse_not();
            v = (v != 0.0 && r != 0.0) ? 1.0 : 0.0;
        }
        return v;
    }
    double parse_not() {
        if (word("NOT")) return parse_not() == 0.0 ? 1.0 : 0.0;
        return parse_cmp();
    }
    double parse_cmp() {
        double v = parse_add();
        for (;;) {
            skip();
            if (word("EQ")) { double r = parse_add(); v = (v == r) ? 1.0 : 0.0; }
            else if (word("NE")) { double r = parse_add(); v = (v != r) ? 1.0 : 0.0; }
            else if (word("LT")) { double r = parse_add(); v = (v < r) ? 1.0 : 0.0; }
            else if (word("LE")) { double r = parse_add(); v = (v <= r) ? 1.0 : 0.0; }
            else if (word("GT")) { double r = parse_add(); v = (v > r) ? 1.0 : 0.0; }
            else if (word("GE")) { double r = parse_add(); v = (v >= r) ? 1.0 : 0.0; }
            else break;
            if (!ok) break;
        }
        return v;
    }
    double parse_add() {
        double v = parse_mul();
        for (;;) {
            skip();
            if (p < s.size() && s[p] == '+') { p++; v += parse_mul(); }
            else if (p < s.size() && s[p] == '-') { p++; v -= parse_mul(); }
            else break;
            if (!ok) break;
        }
        return v;
    }
    double parse_mul() {
        double v = parse_unary();
        for (;;) {
            skip();
            if (p < s.size() && s[p] == '*') { p++; v *= parse_unary(); }
            else if (p < s.size() && s[p] == '/') {
                p++;
                double r = parse_unary();
                if (r == 0.0) return fail("division por cero");
                v /= r;
            } else if (word("MOD")) {
                double r = parse_unary();
                if (r == 0.0) return fail("modulo por cero");
                v = fmod(v, r);
            } else break;
            if (!ok) break;
        }
        return v;
    }
    double parse_unary() {
        if (word("NOT")) return parse_unary() == 0.0 ? 1.0 : 0.0;
        skip();
        if (p < s.size() && s[p] == '+') { p++; return parse_unary(); }
        if (p < s.size() && s[p] == '-') { p++; return -parse_unary(); }
        return parse_primary();
    }
    double parse_primary() {
        skip();
        if (p >= s.size()) return fail("expresion incompleta");
        char c = s[p];
        if (c == '[') {
            p++;
            double v = parse_or();
            skip();
            if (!ok) return 0.0;
            if (p >= s.size() || s[p] != ']') return fail("falta cerrar ]");
            p++;
            return v;
        }
        if (c == '#') {
            p++;
            size_t st = p;
            while (p < s.size() && isdigit((unsigned char)s[p])) p++;
            if (p == st) return fail("variable # sin numero");
            int n = atoi(s.substr(st, p - st).c_str());
            if (n == 0) return 0.0;
            auto it = g_vars.find(n);
            return it == g_vars.end() ? 0.0 : it->second;
        }
        if (isdigit((unsigned char)c) || c == '.') {
            size_t st = p;
            bool dot = false;
            while (p < s.size() && (isdigit((unsigned char)s[p]) || (s[p] == '.' && !dot))) {
                if (s[p] == '.') dot = true;
                p++;
            }
            return strtod(s.substr(st, p - st).c_str(), NULL);
        }
        return fail("expresion invalida");
    }
};

bool eval_expr(const std::string& in, double* out, std::string& err) {
    ExprParser ep(in);
    double v = ep.parse_or();
    ep.skip();
    if (ep.ok && ep.p < ep.s.size()) ep.fail("sobra texto en la expresion");
    if (!ep.ok) { err = ep.err; return false; }
    if (out) *out = v;
    return true;
}

// ------------------------- tokenizador ---------------------------------------
bool tokenize(const char* line, Words& w, std::string& err) {
    std::string s;
    for (const char* p = line; *p; p++) {
        if (*p == ';') break;
        if (*p == '(') {
            while (*p && *p != ')') p++;
            if (!*p) break;
            continue;
        }
        if (isspace((unsigned char)*p) || *p == '%') continue;
        s += (char)toupper((unsigned char)*p);
    }
    size_t i = 0;
    if (i < s.size() && s[i] == '/') i++;      // block delete: se ejecuta igual
    while (i < s.size()) {
        char L = s[i++];
        if (L < 'A' || L > 'Z') {
            char b[48];
            snprintf(b, sizeof b, "caracter invalido '%c'", L);
            err = b;
            return false;
        }
        size_t st = i;
        if (i < s.size() && (s[i] == '+' || s[i] == '-')) i++;
        double v = 0.0;
        if (i < s.size() && (s[i] == '#' || s[i] == '[')) {
            if (s[i] == '#') {
                i++;
                while (i < s.size() && isdigit((unsigned char)s[i])) i++;
            } else {
                int depth = 0;
                do {
                    if (s[i] == '[') { depth++; i++; }
                    else if (s[i] == ']') { depth--; i++; if (depth == 0) break; }
                    else i++;
                } while (i < s.size());
                if (depth != 0) {
                    err = "expresion sin cerrar ']'";
                    return false;
                }
            }
            std::string ex = s.substr(st, i - st);
            if (!eval_expr(ex, &v, err)) return false;
        } else {
            size_t digits = 0;
            while (i < s.size() && (isdigit((unsigned char)s[i]) || s[i] == '.')) {
                if (s[i] != '.') digits++;
                i++;
            }
            if (digits == 0) {
                char b[48];
                snprintf(b, sizeof b, "falta valor tras '%c'", L);
                err = b;
                return false;
            }
            v = strtod(s.substr(st, i - st).c_str(), NULL);
        }
        if (L == 'N') continue;
        if (L == 'G') w.g.push_back((int)lround(v * 10.0));
        else if (L == 'M') w.m.push_back((int)lround(v));
        else { w.has[L - 'A'] = true; w.v[L - 'A'] = v; }
    }
    return true;
}

// ------------------------- utilidades de ejecucion ---------------------------
void out_pin(int pin, int on_level, bool on) {
    if (pin >= 0) gpio_hal_write(pin, on ? (on_level != 0) : (on_level == 0));
}

void spindle_apply(bool on) { out_pin(cnf.spindle_pin, cnf.spindle_level, on); }
void coolant_apply(bool on) { out_pin(cnf.coolant_pin, cnf.coolant_level, on); }

// Activa la alarma enclavada: detiene el movimiento, apaga husillo y
// refrigerante y marca los ejes como no referenciados.
void alarm_trigger(int code, const char* msg) {
    g_alarm = true;
    g_alarm_code = code;
    g_alarm_event = true;
    g_stop = true;
    spindle_apply(false);
    coolant_apply(false);
    M.spindle = 0;
    M.coolant = false;
    limits_invalidate_homing();
    printf("*** ALARMA %d: %s\n", code, msg);
}

bool any_limit_toward(const double delta[3]) {
    for (int a = 0; a < 3; a++) {
        if (delta[a] == 0.0) continue;
        bool min_t = false, max_t = false;
        limits_axis_triggered(a, &min_t, &max_t);
        if (delta[a] > 0.0 ? max_t : min_t) return true;
    }
    return false;
}

Res motion_to(const double t_in[3], double feed, bool rapid) {
    double t[3] = { t_in[0], t_in[1], t_in[2] };
    if (cnf.require_homing && !limits_are_all_homed()) {
        fail("Haga HOME primero (require_homing=1 en cnc.conf)");
        return RS_ERR;
    }
    if (cnf.soft_limits) {
        for (int a = 0; a < 3; a++) {
            double min_mm = axis_min_pos(a);
            double max_mm = axis_max_pos(a);
            if (a == 2 && t[2] > max_mm + 1e-4 &&
                t[2] <= max_mm + Z_CLAMP_MARGIN_MM + 1e-4) {
                if (!g_z_clamp_warned) {
                    g_z_clamp_warned = true;
                    printf("Aviso: Z %.3f sobre el tope, limitado a %.3f. "
                           "Fije origen Z en la superficie (opcion 5) si necesita Z+.\n",
                           t[2], max_mm);
                }
                t[2] = max_mm;
                continue;
            }
            if (t[a] < min_mm - 1e-4 || t[a] > max_mm + 1e-4) {
                static const char* names[3] = { "X", "Y", "Z" };
                fail("Limite blando %s: %.3f (rango %.0f..%.0f maq.)%s", names[a], t[a], min_mm, max_mm,
                     (a == 2) ? " - Fije origen Z en la superficie (opcion 5)" : "");
                return RS_ERR;
            }
        }
    }
    double dx = t[0] - M.pos[0];
    double dy = t[1] - M.pos[1];
    double dz = t[2] - M.pos[2];
    bool moved;
    if (rapid) {
        // Aproximacion rapida: avance alto pero limitado por el driver actual.
        moved = stepper_move_linear_mm((float)dx, (float)dy, (float)dz, 0.0f);
    } else {
        moved = stepper_move_linear_mm((float)dx, (float)dy, (float)dz, (float)feed);
    }
    gcode_sync_position();
    if (!moved) {
        const double delta[3] = { dx, dy, dz };
        if (stepper_estop_triggered() || any_limit_toward(delta))
            alarm_trigger(1, "final de carrera o paro de emergencia");
        else
            alarm_trigger(3, "movimiento abortado");
        gcode_sync_position();
        return RS_STOP;
    }
    return RS_OK;
}

Res dwell(double secs) {
    int64_t left_ns = (int64_t)(secs * 1e9);
    int64_t last = gpio_hal_time_ns();
    while (left_ns > 0) {
        int ctrl = console_control_check();
        if (ctrl < 0 || g_stop) return RS_STOP;
        if (stepper_estop_triggered()) {
            alarm_trigger(1, "paro de emergencia");
            return RS_STOP;
        }
        int64_t now = gpio_hal_time_ns();
        left_ns -= now - last;
        last = now;
        gpio_hal_delay_ms(10);
    }
    return RS_OK;
}

void calc_target(const Words& w, bool g53, double unit, double t[3]) {
    for (int a = 0; a < 3; a++) {
        char L = (char)('X' + a);
        if (H(w, L)) {
            double v = V(w, L) * unit;
            if (g53) t[a] = v;
            else if (M.absolute) t[a] = v + wco(a);
            else t[a] = M.pos[a] + v;
        } else {
            t[a] = M.pos[a];
        }
    }
}

// ------------------------- arcos ---------------------------------------------
Res do_arc(const Words& w, const double t[3], bool cw, double unit) {
    int a0, a1, a2;
    char o0, o1;
    switch (M.plane) {
        case 17: a0 = 0; a1 = 1; a2 = 2; o0 = 'I'; o1 = 'J'; break;
        case 18: a0 = 2; a1 = 0; a2 = 1; o0 = 'K'; o1 = 'I'; break;
        default: a0 = 1; a1 = 2; a2 = 0; o0 = 'J'; o1 = 'K'; break;
    }
    double s[3] = { M.pos[0], M.pos[1], M.pos[2] };
    double off0, off1;
    if (H(w, 'R')) {
        double r = V(w, 'R') * unit;
        double x = t[a0] - s[a0], y = t[a1] - s[a1];
        double d = hypot(x, y);
        if (d < 1e-9) {
            fail("Arco con R sin desplazamiento (use I/J)");
            return RS_ERR;
        }
        double h2 = 4.0 * r * r - x * x - y * y;
        if (h2 < 0) {
            fail("Arco R imposible (radio < semicuerda)");
            return RS_ERR;
        }
        double h = -sqrt(h2) / d;
        if (!cw) h = -h;
        if (r < 0) h = -h;
        off0 = 0.5 * (x - y * h);
        off1 = 0.5 * (y + x * h);
    } else {
        if (!H(w, o0) && !H(w, o1)) {
            fail("Arco sin I/J/K ni R");
            return RS_ERR;
        }
        off0 = H(w, o0) ? V(w, o0) * unit : 0.0;
        off1 = H(w, o1) ? V(w, o1) * unit : 0.0;
    }
    // G90.1: centro I/J/K absoluto en el sistema de trabajo actual.
    // G91.1: centro relativo al punto de inicio (por defecto).
    const double c0 = M.arc_abs ? (off0 + wco(a0)) : (s[a0] + off0);
    const double c1 = M.arc_abs ? (off1 + wco(a1)) : (s[a1] + off1);
    const double r0 = -off0, r1 = -off1;
    const double rt0 = t[a0] - c0, rt1 = t[a1] - c1;
    const double radius = hypot(r0, r1);
    if (radius < 1e-6) {
        fail("Arco de radio cero");
        return RS_ERR;
    }
    const double dr = fabs(hypot(rt0, rt1) - radius);
    if (dr > 0.05 + 0.002 * radius) {
        fail("Arco: radio inicio/fin difiere %.3f mm", dr);
        return RS_ERR;
    }
    double ang = atan2(r0 * rt1 - r1 * rt0, r0 * rt0 + r1 * rt1);
    if (cw) { if (ang >= -5e-7) ang -= 2.0 * M_PI; }
    else    { if (ang <=  5e-7) ang += 2.0 * M_PI; }

    const double tol = cnf.arc_tolerance > 1e-4f ? (double)cnf.arc_tolerance : 0.01;
    int segs = 1;
    if (2.0 * radius > tol)
        segs = (int)floor(fabs(0.5 * ang * radius) / sqrt(tol * (2.0 * radius - tol)));
    if (segs < 1) segs = 1;
    if (segs > 20000) segs = 20000;
    const double a_start = atan2(r1, r0);
    const double dz = t[a2] - s[a2];
    for (int i = 1; i < segs; i++) {
        int ctrl = console_control_check();
        if (ctrl < 0 || g_stop) return RS_STOP;
        double th = a_start + ang * (double)i / (double)segs;
        double pt[3];
        pt[a0] = c0 + radius * cos(th);
        pt[a1] = c1 + radius * sin(th);
        pt[a2] = s[a2] + dz * (double)i / (double)segs;
        Res r = motion_to(pt, M.feed, false);
        if (r != RS_OK) return r;
    }
    return motion_to(t, M.feed, false);
}

// ------------------------- ciclos G81/G82/G83 --------------------------------
Res do_canned(const Words& w, double unit) {
    if (H(w, 'R')) { M.c_r = V(w, 'R'); M.have_r = true; }
    if (H(w, 'Z')) { M.c_z = V(w, 'Z'); M.have_z = true; }
    if (H(w, 'Q')) M.c_q = V(w, 'Q');
    if (H(w, 'P')) M.c_p = V(w, 'P');
    if (!M.have_r || !M.have_z) {
        fail("Ciclo de taladrado: faltan R/Z");
        return RS_ERR;
    }

    const bool inc = !M.absolute;
    const double cur_z = M.pos[2];
    const double zoff = wco(2);
    const double r_m = inc ? cur_z + M.c_r * unit : M.c_r * unit + zoff;
    const double z_m = inc ? r_m + M.c_z * unit : M.c_z * unit + zoff;
    if (z_m >= r_m) {
        fail("Ciclo: Z debe estar por debajo de R");
        return RS_ERR;
    }
    const double old_z = cur_z > r_m ? cur_z : r_m;

    double tx = M.pos[0], ty = M.pos[1];
    if (H(w, 'X')) tx = inc ? M.pos[0] + V(w, 'X') * unit : V(w, 'X') * unit + wco(0);
    if (H(w, 'Y')) ty = inc ? M.pos[1] + V(w, 'Y') * unit : V(w, 'Y') * unit + wco(1);

    Res r;
    double p[3];
    if (cur_z < r_m) {
        p[0] = M.pos[0]; p[1] = M.pos[1]; p[2] = r_m;
        if ((r = motion_to(p, M.feed, true)) != RS_OK) return r;
    }
    p[0] = tx; p[1] = ty; p[2] = M.pos[2];
    if ((r = motion_to(p, M.feed, true)) != RS_OK) return r;
    p[2] = r_m;
    if ((r = motion_to(p, M.feed, true)) != RS_OK) return r;

    if (M.motion == 830) {
        const double q = M.c_q * unit;
        if (q <= 0) {
            fail("G83 requiere Q > 0");
            return RS_ERR;
        }
        double depth = r_m;
        for (;;) {
            double next = z_m > depth - q ? z_m : depth - q;
            p[2] = next;
            if ((r = motion_to(p, M.feed, false)) != RS_OK) return r;
            if (next <= z_m + 1e-9) break;
            p[2] = r_m;
            if ((r = motion_to(p, M.feed, true)) != RS_OK) return r;
            depth = next;
            double back = depth + 0.5;
            p[2] = r_m < back ? r_m : back;
            if ((r = motion_to(p, M.feed, true)) != RS_OK) return r;
        }
    } else {
        p[2] = z_m;
        if ((r = motion_to(p, M.feed, false)) != RS_OK) return r;
        if (M.motion == 820 && M.c_p > 0) {
            if ((r = dwell(M.c_p)) != RS_OK) return r;
        }
    }
    p[2] = M.retract_old ? old_z : r_m;
    return motion_to(p, M.feed, true);
}

Res do_home(const Words& w) {
    bool any = H(w, 'X') || H(w, 'Y') || H(w, 'Z');
    static const int order[3] = { 2, 0, 1 };   // Z, X, Y
    bool ok = true;
    for (int i = 0; i < 3 && ok; i++) {
        int a = order[i];
        if (!any || H(w, (char)('X' + a))) {
            int ctrl = console_control_check();
            if (ctrl < 0 || g_stop) return RS_STOP;
            ok = limits_homming_axis(a);
        }
    }
    gcode_sync_position();
    if (!ok) return RS_STOP;
    return RS_OK;
}

LineResult to_lr(Res r) { return r == RS_OK ? LR_OK : (r == RS_STOP ? LR_STOP : LR_ERR); }

// ------------------------- linea completa ------------------------------------
LineResult exec_words(const Words& w) {
    bool g53 = false, g4 = false, g28 = false, g92 = false, g921 = false;
    bool g10 = false;
    bool g541 = false;
    bool goto_g30 = false, set_g30 = false;
    int tlo_mode = 0;              // 0 ninguno, -1 G49, +1 G43.1
    int probe_cmd = 0;
    int mot = -1;
    for (int g : w.g) {
        switch (g) {
            case 0: case 10: case 20: case 30:
            case 800: case 810: case 820: case 830: mot = g; break;
            case 100: g10 = true; break;
            case 382: case 383: case 384: case 385: probe_cmd = g; break;
            case 40: g4 = true; break;
            case 170: case 180: case 190: M.plane = g / 10; break;
            case 200: M.metric = false; break;
            case 210: M.metric = true; break;
            case 280: g28 = true; break;
            case 281: return fail("G28.1 no soportado: G28 hace homing, use G30.1 para posicion segura");
            case 300: goto_g30 = true; break;
            case 301: set_g30 = true; break;
            case 530: g53 = true; break;
            case 540: case 550: case 560: case 570: case 580: case 590:
                M.cs = g / 10; break;
            case 541: g541 = true; break;
            case 900: M.absolute = true; break;
            case 910: M.absolute = false; break;
            case 920: g92 = true; break;
            case 921: g921 = true; break;
            case 940: break;
            case 980: M.retract_old = true; break;
            case 990: M.retract_old = false; break;
            case 431: tlo_mode = 1; break;
            case 490: tlo_mode = -1; break;
            case 400: case 610: case 640: break;
            case 930: case 950: return fail("G%d no soportado (solo G94)", g / 10);
            case 901: M.arc_abs = true; break;
            case 911: M.arc_abs = false; break;
            case 430: case 432:
                return fail("G43/G43.2 no soportado (sin tabla de herramientas); use G43.1 Z<offset>");
            default: return fail("G%g no soportado", g / 10.0);
        }
    }
    const double unit = M.metric ? 1.0 : 25.4;

    // G54.1 P<n>: cuenta de trabajo parametrica (P0..P20).
    if (g541) {
        int P = H(w, 'P') ? (int)lround(V(w, 'P')) : 0;
        if (P < 0 || P >= WCS_G54_1_COUNT)
            return fail("G54.1: P debe estar entre 0 y %d", WCS_G54_1_COUNT - 1);
        M.cs = WCS_G54_1_BASE + P;
    }

    if (H(w, 'F')) {
        if (V(w, 'F') <= 0) return fail("F invalido");
        M.feed = V(w, 'F') * unit;
    }
    if (H(w, 'S')) M.spindle_speed = V(w, 'S');
    if (H(w, 'T')) M.tool = (int)V(w, 'T');

    // G10 L2 Pn: fija el offset de G54..G59 a los valores X/Y/Z dados.
    // G10 L20 Pn: fija el offset para que la posicion actual lea X/Y/Z.
    if (g10) {
        int L = H(w, 'L') ? (int)lround(V(w, 'L')) : 0;
        int P = H(w, 'P') ? (int)lround(V(w, 'P')) : 0;
        if (L != 2 && L != 20) return fail("G10: solo L2 y L20");
        if (P < 0 || P > 6) return fail("G10: P debe ser 0 (activo) o 1..6 (G54..G59)");
        const int idx = P == 0 ? wcs_index() : P - 1;
        for (int a = 0; a < 3; a++) {
            char Lc = (char)('X' + a);
            if (!H(w, Lc)) continue;
            double v = V(w, Lc) * unit;
            if (L == 2) M.g5x[idx][a] = v;
            else M.g5x[idx][a] = M.pos[a] - M.g92[a] - M.tlo[a] - v;
        }
        wcs_save();
        printf("G10 L%d P%d: X=%.3f Y=%.3f Z=%.3f\n", L, P,
               M.g5x[idx][0], M.g5x[idx][1], M.g5x[idx][2]);
        return LR_OK;
    }

    // M-codes: clasificar
    bool m6 = false, m61 = false, m98 = false, m99 = false, m_sp = false, m_cl = false;
    int sp = 0;
    bool cl = false;
    std::vector<int> post;
    for (int m : w.m) {
        switch (m) {
            case 6: m6 = true; break;
            case 61: m61 = true; break;
            case 98: m98 = true; break;
            case 99: m99 = true; break;
            case 3: case 4: m_sp = true; sp = m; break;
            case 5: m_sp = true; sp = 0; break;
            case 7: case 8: case 10: m_cl = true; cl = true; break;
            case 9: case 11: m_cl = true; cl = false; break;
            case 0: case 1: case 2: case 30: case 18: case 84: case 114:
                post.push_back(m); break;
            default: return fail("M%d no soportado", m);
        }
    }

    // M98 P<n> [L<reps>]: llama a subprograma (O<n> SUB en el archivo o
    // archivo <n>.nc). M99: regresa del subprograma.
    if (m98) {
        if (!H(w, 'P') || V(w, 'P') < 0) return fail("M98 requiere P<subprograma>");
        long reps = H(w, 'L') ? (long)lround(V(w, 'L')) : 1;
        if (reps < 1) return fail("M98: L debe ser >= 1");
        g_call_p = (int)lround(V(w, 'P'));
        g_call_l = reps;
        g_pending_call = true;
        return LR_OK;
    }
    if (m99) {
        g_sub_return = true;
        return LR_OK;
    }

    Res r = RS_OK;
    if (m6) {
        spindle_apply(false);
        M.spindle = 0;
        if (M.tool != M.loaded_tool) {
            char b[96];
            snprintf(b, sizeof b, "M6: Cambie a herramienta T%d. Enter=seguir, q=detener", M.tool);
            if (!wait_user(b)) return LR_STOP;
            M.loaded_tool = M.tool;
        }
    }
    if (m61) {
        M.loaded_tool = M.tool;
        printf("M61: herramienta T%d seleccionada (sin pausa)\n", M.tool);
    }
    if (m_sp) {
        M.spindle = sp;
        spindle_apply(sp != 0);
        if (cnf.spindle_pin < 0 && sp) printf("Aviso: M%d sin salida de husillo (spindle_pin=-1)\n", sp);
        else printf("M%d: husillo %s%s\n", sp, sp ? "ON" : "OFF", sp ? (sp == 4 ? " (CCW)" : " (CW)") : "");
    }
    if (m_cl) {
        M.coolant = cl;
        coolant_apply(cl);
        printf("Refrigerante %s\n", cl ? "ON" : "OFF");
    }
    if (g4) {
        double secs = H(w, 'P') ? V(w, 'P') : (H(w, 'S') ? V(w, 'S') : 0.0);
        if (secs < 0) return fail("G4: P negativo");
        if ((r = dwell(secs)) != RS_OK) return to_lr(r);
    }

    const bool ax = H(w, 'X') || H(w, 'Y') || H(w, 'Z');

    // G43.1 / G49: offset de longitud de herramienta (grblHAL).
    // WPos = MPos - G5x - G92 - TLO.
    if (tlo_mode) {
        if (tlo_mode > 0) {
            if (mot != -1 || probe_cmd) return fail("G43.1 no puede ir con movimiento en la misma linea");
            if (!ax) return fail("G43.1 requiere eje (ej. G43.1 Z-12.5)");
            for (int a = 0; a < 3; a++) {
                char L = (char)('X' + a);
                if (H(w, L)) M.tlo[a] = V(w, L) * unit;
            }
            printf("G43.1: offset de herramienta X=%.3f Y=%.3f Z=%.3f\n",
                   M.tlo[0], M.tlo[1], M.tlo[2]);
        } else {
            for (int a = 0; a < 3; a++) M.tlo[a] = 0;
            printf("G49: offset de herramienta cancelado\n");
        }
    }

    // G30.1 guarda la posicion de maquina actual como posicion segura;
    // G30 va a esa posicion (o solo a los ejes indicados).
    if (set_g30) {
        gcode_sync_position();
        for (int a = 0; a < 3; a++) M.g30[a] = M.pos[a];
        wcs_save();
        printf("G30.1: posicion segura guardada X=%.3f Y=%.3f Z=%.3f\n",
               M.g30[0], M.g30[1], M.g30[2]);
        return LR_OK;
    }
    if (goto_g30) {
        if (g53) return fail("G53 no permitido con G30");
        double t[3] = { M.g30[0], M.g30[1], M.g30[2] };
        if (ax) {
            for (int a = 0; a < 3; a++) {
                if (!H(w, (char)('X' + a))) t[a] = M.pos[a];
            }
        }
        if ((r = motion_to(t, 0.0, true)) != RS_OK) return to_lr(r);
        return LR_OK;
    }

    if (g921) {
        for (int a = 0; a < 3; a++) M.g92[a] = 0;
    }
    if (g92) {
        if (!ax) return fail("G92 sin ejes");
        for (int a = 0; a < 3; a++) {
            char L = (char)('X' + a);
            if (!H(w, L)) continue;
            M.g92[a] = M.pos[a] - M.g5x[wcs_index()][a] - M.tlo[a] - V(w, L) * unit;
        }
    }
    if (g28) {
        if ((r = do_home(w)) != RS_OK) return to_lr(r);
    }

    // Sonda G38.2..G38.5:
    //   38.2/38.3: esperan activacion (error / sin error si no toca).
    //   38.4/38.5: esperan liberacion (error / sin error si no se libera).
    if (probe_cmd) {
        const bool expect = (probe_cmd == 382 || probe_cmd == 383);
        const int sub = probe_cmd % 10;
        if (g53) return fail("G53 no permitido con sonda");
        if (cnf.require_homing && !limits_are_all_homed())
            return fail("Haga HOME primero (require_homing=1 en cnc.conf)");
        if (cnf.probe_pin < 0) return fail("Sonda no configurada (probe_pin = -1)");
        if (expect && stepper_probe_triggered()) return fail("Sonda activa antes de mover");
        if (!expect && !stepper_probe_triggered())
            return fail("G38.%d: la sonda no esta activa al inicio", sub);
        if (!ax) return fail("G38.%d sin ejes", sub);
        double t[3];
        calc_target(w, false, unit, t);
        // La sonda siempre respeta el recorrido maximo de maquina.
        for (int a = 0; a < 3; a++) {
            double min_mm = axis_min_pos(a);
            double max_mm = axis_max_pos(a);
            if (t[a] < min_mm - 1e-4 || t[a] > max_mm + 1e-4) {
                static const char* names[3] = { "X", "Y", "Z" };
                fail("Sonda: limite de recorrido %s: %.3f (rango %.0f..%.0f maq.)", names[a], t[a], min_mm, max_mm);
                return LR_ERR;
            }
        }
        gcode_sync_position();
        ProbeResult pr = stepper_probe_move_result((float)(t[0] - M.pos[0]),
                                                   (float)(t[1] - M.pos[1]),
                                                   (float)(t[2] - M.pos[2]),
                                                   (float)M.feed, expect);
        gcode_sync_position();
        for (int a = 0; a < 3; a++) g_prb[a] = M.pos[a];
        g_prb_ok = (pr.status == 1);
        g_prb_pending = true;
        if (pr.status == -5) {
            alarm_trigger(3, "palpado abortado");
            return fail("Sonda cancelada");
        }
        if (pr.status == -4) {
            alarm_trigger(1, "paro de emergencia en sonda");
            return fail("Sonda: paro de emergencia");
        }
        if (pr.status == -3) return fail("Sonda: no configurada u ocupada (probe_pin = %d)", cnf.probe_pin);
        if (pr.status == -2)
            return fail("G38.%d: timeout de sonda (%.0f ms)", sub, (double)cnf.probe_timeout_ms);
        if (pr.status == -1) {
            alarm_trigger(1, "final de carrera en sonda");
            return fail("Sonda: movimiento detenido por limite");
        }
        gcode_parser_report_position();
        if (pr.status == 1) return LR_OK;
        if (expect) {
            if (sub == 2) return fail("G38.2: la sonda no toco el material");
            printf("G38.3: sin contacto\n");
        } else {
            if (sub == 4) return fail("G38.4: la sonda no se libero");
            printf("G38.5: sin liberacion\n");
        }
        return LR_OK;
    }

    if (mot >= 0) M.motion = mot;
    const bool arcw = H(w, 'I') || H(w, 'J') || H(w, 'K') || H(w, 'R');
    const bool canned = (M.motion == 810 || M.motion == 820 || M.motion == 830);
    const bool arc = (M.motion == 20 || M.motion == 30);
    bool do_motion = false;
    if (!g28 && !g92) {
        if (ax) do_motion = true;
        if (arc && (arcw || mot >= 0)) do_motion = true;
        if (canned && mot >= 0) do_motion = true;
        if (M.motion == 800 && (ax || arcw) && !tlo_mode) return fail("Palabras de eje sin G0/G1/G2/G3");
    }
    if (g53 && M.motion != 0 && M.motion != 10) return fail("G53 solo con G0/G1");
    if (do_motion) {
        double t[3];
        calc_target(w, g53, unit, t);
        switch (M.motion) {
            case 0:  r = motion_to(t, 0.0, true); break;
            case 10: r = motion_to(t, M.feed, false); break;
            case 20: case 30: r = do_arc(w, t, M.motion == 20, unit); break;
            case 810: case 820: case 830: r = do_canned(w, unit); break;
            default: r = RS_OK; break;
        }
        if (r != RS_OK) return to_lr(r);
    }

    for (int m : post) {
        switch (m) {
            case 0: case 1: {
                const char* txt = m == 0 ? "M0: Pausa. Enter=seguir, q=detener"
                                         : "M1: Pausa. Enter=seguir, q=detener";
                if (!wait_user(txt)) return LR_STOP;
                break;
            }
            case 2: case 30:
                spindle_apply(false);
                coolant_apply(false);
                M.spindle = 0;
                M.coolant = false;
                return LR_END;
            case 18: case 84:
                stepper_set_enable(false);
                limits_invalidate_homing();
                printf("M%d: motores deshabilitados\n", m);
                break;
            case 114: {
                gcode_parser_report_position();
                gcode_report_status();
                break;
            }
        }
    }
    return LR_OK;
}

LineResult exec_text(const char* line) {
    // Asignacion de variable: #n = <expresion>
    std::string cl = clean_line(line);
    if (!cl.empty() && cl[0] == '#') {
        size_t eq = cl.find('=');
        if (eq == std::string::npos) return fail("variable #: falta '=' en la asignacion");
        std::string lhs = cl.substr(1, eq - 1);
        if (lhs.empty()) return fail("variable # sin numero");
        for (char c : lhs) {
            if (!isdigit((unsigned char)c)) return fail("variable #%s invalida", lhs.c_str());
        }
        int n = atoi(lhs.c_str());
        if (n <= 0) return fail("variable #%d invalida (use #1 o mayor)", n);
        std::string rhs = cl.substr(eq + 1);
        if (rhs.empty()) return fail("asignacion de #%d sin valor", n);
        double v = 0.0;
        std::string eerr;
        if (!eval_expr(rhs, &v, eerr)) return fail("#%d: %s", n, eerr.c_str());
        g_vars[n] = v;
        return LR_OK;
    }
    Words w;
    std::string err;
    if (!tokenize(line, w, err)) return fail("%s", err.c_str());
    if (w.g.empty() && w.m.empty()) {
        bool any = false;
        for (int i = 0; i < 26; i++) any |= w.has[i];
        if (!any) return LR_OK;                 // linea vacia o solo comentario
    }
    return exec_words(w);
}

// ------------------------- subprogramas M98/M99 ------------------------------
constexpr int MAX_SUB_DEPTH = 16;

struct IfInfo {
    int else_idx = -1;
    int end_idx = -1;
};

struct FileRun {
    std::string path;
    std::vector<std::string> lines;
    std::map<int, std::pair<int, int>> subs;   // O<num> SUB -> [inicio, fin)
    std::map<int, IfInfo> ifs;                 // linea IF -> info de ELSE/ENDIF
    std::map<int, int> else_to_end;            // linea ELSE -> linea ENDIF
};

// Quita comentarios y espacios y pasa a mayusculas.
std::string clean_line(const std::string& raw) {
    std::string s;
    for (size_t i = 0; i < raw.size(); i++) {
        char c = raw[i];
        if (c == ';') break;
        if (c == '(') {
            while (i < raw.size() && raw[i] != ')') i++;
            continue;
        }
        if (isspace((unsigned char)c)) continue;
        s += (char)toupper((unsigned char)c);
    }
    return s;
}

// Detecta una linea O<num> <PALABRA>[<arg>] (SUB, ENDSUB, IF, ELSE, ENDIF).
bool parse_oword_line(const std::string& raw, int* num, std::string* kw, std::string* arg) {
    std::string s = clean_line(raw);
    if (s.empty() || s[0] != 'O') return false;
    size_t i = 1;
    while (i < s.size() && isdigit((unsigned char)s[i])) i++;
    if (i == 1) return false;
    *num = atoi(s.substr(1, i - 1).c_str());
    size_t ks = i;
    while (i < s.size() && isalpha((unsigned char)s[i])) i++;
    *kw = s.substr(ks, i - ks);
    if (arg) *arg = s.substr(i);
    return true;
}

bool load_file_run(const char* filename, FileRun& fr) {
    std::ifstream in(filename);
    if (!in) return false;
    fr.path = filename;
    fr.lines.clear();
    fr.subs.clear();
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        fr.lines.push_back(line);
    }
    // Buscar definiciones O<num> SUB ... ENDSUB y O<num> IF/ELSE/ENDIF.
    bool open = false;
    int open_num = 0, open_line = 0;
    std::vector<int> if_stack;
    for (size_t i = 0; i < fr.lines.size(); i++) {
        int num = 0;
        std::string kw, arg;
        if (!parse_oword_line(fr.lines[i], &num, &kw, &arg)) continue;
        if (kw == "SUB") {
            if (open) {
                fail("O%d SUB dentro de O%d SUB (no se permite anidar)", num, open_num);
                return false;
            }
            if (fr.subs.count(num)) {
                fail("O%d SUB duplicado", num);
                return false;
            }
            open = true;
            open_num = num;
            open_line = (int)i + 1;
        } else if (kw == "ENDSUB") {
            if (!open || num != open_num) {
                fail("O%d ENDSUB sin SUB correspondiente", num);
                return false;
            }
            fr.subs[num] = { open_line, (int)i };
            open = false;
        } else if (kw == "IF") {
            if (arg.empty()) {
                fail("O%d IF sin condicion", num);
                return false;
            }
            if_stack.push_back((int)i);
            fr.ifs[(int)i] = IfInfo();
        } else if (kw == "ELSE") {
            if (if_stack.empty()) {
                fail("O%d ELSE sin IF", num);
                return false;
            }
            IfInfo& info = fr.ifs[if_stack.back()];
            if (info.else_idx >= 0) {
                fail("O%d ELSE duplicado", num);
                return false;
            }
            info.else_idx = (int)i;
        } else if (kw == "ENDIF") {
            if (if_stack.empty()) {
                fail("O%d ENDIF sin IF", num);
                return false;
            }
            int ifi = if_stack.back();
            if_stack.pop_back();
            IfInfo& info = fr.ifs[ifi];
            info.end_idx = (int)i;
            if (info.else_idx >= 0) fr.else_to_end[info.else_idx] = (int)i;
        }
    }
    if (open) {
        fail("O%d SUB sin ENDSUB", open_num);
        return false;
    }
    if (!if_stack.empty()) {
        fail("IF sin ENDIF");
        return false;
    }
    return true;
}

// Busca el archivo de un subprograma M98 P<n>.
std::string resolve_sub_file(const std::string& current, int p) {
    std::string base;
    size_t slash = current.find_last_of('/');
    if (slash != std::string::npos) base = current.substr(0, slash + 1);
    std::string num = std::to_string(p);
    std::string dir = cnf.gcode_dir;
    if (!dir.empty() && dir.back() != '/') dir += '/';
    std::string cand[8];
    cand[0] = base + num + ".nc";
    cand[1] = base + "O" + num + ".nc";
    cand[2] = base + num;
    cand[3] = dir + num + ".nc";
    cand[4] = dir + "O" + num + ".nc";
    cand[5] = num + ".nc";
    cand[6] = "O" + num + ".nc";
    cand[7] = num;
    for (int i = 0; i < 8; i++) {
        FILE* f = fopen(cand[i].c_str(), "r");
        if (f) { fclose(f); return cand[i]; }
    }
    return "";
}

LineResult exec_range(FileRun& fr, int start, int end, int depth);
LineResult run_program_file(const char* filename, int depth);

LineResult exec_range(FileRun& fr, int start, int end, int depth) {
    for (int i = start; i < end; i++) {
        g_line++;
        int ctrl = console_control_check();
        if (ctrl < 0 || g_stop) return LR_STOP;
        if (stepper_estop_triggered()) {
            alarm_trigger(1, "paro de emergencia");
            return LR_STOP;
        }
        if ((g_line % 50) == 0) gcode_report_status();
        const std::string& raw = fr.lines[i];
        int onum = 0;
        std::string okw, oarg;
        if (parse_oword_line(raw, &onum, &okw, &oarg)) {
            if (okw == "SUB") {
                auto it = fr.subs.find(onum);
                if (it == fr.subs.end()) return fail("O%d: falta ENDSUB", onum);
                i = it->second.second;      // saltar hasta la linea ENDSUB
                continue;
            }
            if (okw == "ENDSUB") return fail("O%d ENDSUB inesperado", onum);
            if (okw == "IF") {
                double cond = 0.0;
                std::string eerr;
                if (!eval_expr(oarg, &cond, eerr))
                    return fail("O%d IF: %s", onum, eerr.c_str());
                if (cond != 0.0) continue;
                auto it = fr.ifs.find(i);
                if (it == fr.ifs.end()) return fail("O%d IF sin ENDIF", onum);
                if (it->second.else_idx >= 0) i = it->second.else_idx;
                else i = it->second.end_idx;
                continue;
            }
            if (okw == "ELSE") {
                auto it = fr.else_to_end.find(i);
                if (it == fr.else_to_end.end()) return fail("O%d ELSE sin ENDIF", onum);
                i = it->second;
                continue;
            }
            if (okw == "ENDIF") continue;
            return fail("O%d: palabra O no soportada (use SUB/ENDSUB/IF/ELSE/ENDIF)", onum);
        }
        if (raw.size() > 79) return fail("linea de mas de 79 caracteres (limite GRBL)");
        LineResult r = exec_text(raw.c_str());
        if (r == LR_ERR || r == LR_STOP) return r;
        if (g_sub_return) {
            g_sub_return = false;
            if (depth == 0) return fail("M99 fuera de subprograma");
            return (r == LR_END) ? LR_END : LR_RET;
        }
        if (g_pending_call) {
            g_pending_call = false;
            int p = g_call_p;
            long reps = g_call_l;
            if (r != LR_OK) return r;
            if (depth >= MAX_SUB_DEPTH) return fail("M98: recursion demasiado profunda");
            LineResult cr = LR_OK;
            for (long k = 0; k < reps && cr == LR_OK; k++) {
                auto it = fr.subs.find(p);
                if (it != fr.subs.end()) {
                    cr = exec_range(fr, it->second.first, it->second.second, depth + 1);
                } else {
                    std::string pf = resolve_sub_file(fr.path, p);
                    if (pf.empty()) return fail("M98 P%d: subprograma no encontrado", p);
                    cr = run_program_file(pf.c_str(), depth + 1);
                }
                if (cr == LR_RET) cr = LR_OK;
            }
            if (cr != LR_OK) return cr;
            continue;
        }
        if (r == LR_END) return LR_END;
    }
    return LR_OK;
}

LineResult run_program_file(const char* filename, int depth) {
    FileRun fr;
    if (!load_file_run(filename, fr))
        return fail("No se pudo abrir/cargar archivo %s", filename);
    return exec_range(fr, 0, (int)fr.lines.size(), depth);
}

} // namespace

// ============================== API publica ==================================
void gcode_parser_init(void) {
    // Configurar salidas de husillo/refrigerante (si existen) apagadas.
    if (cnf.spindle_pin >= 0) {
        gpio_hal_set_output(cnf.spindle_pin);
        out_pin(cnf.spindle_pin, cnf.spindle_level, false);
    }
    if (cnf.coolant_pin >= 0) {
        gpio_hal_set_output(cnf.coolant_pin);
        out_pin(cnf.coolant_pin, cnf.coolant_level, false);
    }
    if (cnf.probe_pin >= 0) {
        gpio_hal_set_input(cnf.probe_pin, cnf.probe_active_low);
        printf("Sonda: GPIO%d (%s)\n", cnf.probe_pin,
               cnf.probe_active_low ? "activo-bajo" : "activo-alto");
    } else {
        printf("Sonda: deshabilitada (probe_pin = -1)\n");
    }
    modal_reset();
    memset(M.g5x, 0, sizeof M.g5x);
    memset(M.g92, 0, sizeof M.g92);
    memset(M.tlo, 0, sizeof M.tlo);
    // G30 por defecto: esquina de homing (cero de maquina en los tres ejes).
    M.g30[0] = M.g30[1] = M.g30[2] = 0.0;
    wcs_load();
    gcode_sync_position();
    g_line = 0;
    g_stop = false;
    g_running = false;
    g_paused = false;
    g_file_name[0] = '\0';
    g_total_lines = 0;
    g_start_ns = 0;
    printf("G-code parser initialized (abs mm)\n");
}

void gcode_parser_shutdown(void) {
    spindle_apply(false);
    coolant_apply(false);
    stepper_set_enable(false);
}

void gcode_sync_position(void) {
    CncPosition p = stepper_get_position();
    M.pos[0] = p.x;
    M.pos[1] = p.y;
    M.pos[2] = p.z;
}

void gcode_parser_set_position(float x, float y, float z) {
    M.pos[0] = x;
    M.pos[1] = y;
    M.pos[2] = z;
}

void gcode_parser_get_position(float* x, float* y, float* z) {
    if (x) *x = (float)M.pos[0];
    if (y) *y = (float)M.pos[1];
    if (z) *z = (float)M.pos[2];
}

void gcode_get_wco(float out[3]) {
    for (int a = 0; a < 3; a++) out[a] = (float)wco(a);
}

void gcode_mpos_to_wpos(const float m[3], float w[3]) {
    float o[3];
    gcode_get_wco(o);
    for (int a = 0; a < 3; a++) w[a] = m[a] - o[a];
}

void gcode_set_origin_here(void) {
    gcode_sync_position();
    for (int a = 0; a < 3; a++) {
        // WPos = MPos - G5x - G92 - TLO = 0 -> G5x = MPos - TLO (con G92 = 0)
        M.g92[a] = 0;
        M.g5x[wcs_index()][a] = M.pos[a] - M.tlo[a];
    }
    wcs_save();
}

void gcode_set_origin_after_home(void) {
    // Tras el homing se fija el cero de trabajo en la posicion de homing de
    // X, Y y Z. Con Z homing hacia MAX, Z=0 queda arriba y los G-code con
    // Z negativo (p.ej. G1 Z-1.5) bajan dentro del recorrido. Si el origen
    // de trabajo se fija en la superficie con la opcion 5, Z positivo sube.
    gcode_sync_position();
    for (int a = 0; a < 3; a++) {
        M.g92[a] = 0;
        M.g5x[wcs_index()][a] = M.pos[a] - M.tlo[a];
    }
    wcs_save();
}

GcodeParserState gcode_parser_get_state(void) {
    GcodeParserState s;
    s.x = (float)M.pos[0];
    s.y = (float)M.pos[1];
    s.z = (float)M.pos[2];
    s.initialized = true;
    s.absolute = M.absolute;
    s.feed_valid = true;
    s.inches = !M.metric;
    return s;
}

void gcode_parser_report_position(void) {
    float mp[3] = { (float)M.pos[0], (float)M.pos[1], (float)M.pos[2] };
    float wp[3];
    gcode_mpos_to_wpos(mp, wp);
    printf("MPos X=%.3f Y=%.3f Z=%.3f | WPos X=%.3f Y=%.3f Z=%.3f\n",
           mp[0], mp[1], mp[2], wp[0], wp[1], wp[2]);
}

void gcode_report_status(void) {
    gcode_sync_position();
    const char* st = g_paused ? "Hold" : (g_running ? "Run" : "Idle");
    float feed = stepper_any_moving() ? stepper_actual_feed_mm_min() : (float)M.feed;
    printf("<%s|MPos:%.3f,%.3f,%.3f|FS:%.0f,%.0f>\n",
           st, (float)M.pos[0], (float)M.pos[1], (float)M.pos[2],
           feed, (float)M.spindle_speed);
}

GcodeProgress gcode_parser_get_progress(void) {
    GcodeProgress p;
    memset(&p, 0, sizeof p);
    p.running = g_running;
    p.paused = g_paused;
    snprintf(p.file, sizeof p.file, "%s", g_file_name);
    p.line = g_line;
    p.total_lines = g_total_lines;
    if (g_running && g_start_ns > 0) {
        p.elapsed_s = (double)(gpio_hal_time_ns() - g_start_ns) / 1.0e9;
        if (p.line > 0 && p.total_lines > p.line)
            p.eta_s = p.elapsed_s / (double)p.line * (double)(p.total_lines - p.line);
    }
    return p;
}

void gcode_get_wcs(int cs, float out[3]) {
    if (!out) return;
    int idx = -1;
    if (cs >= 54 && cs <= 59) idx = cs - 54;
    else if (cs >= WCS_G54_1_BASE && cs < WCS_G54_1_BASE + WCS_G54_1_COUNT)
        idx = 6 + (cs - WCS_G54_1_BASE);
    if (idx < 0) { out[0] = out[1] = out[2] = 0.0f; return; }
    for (int a = 0; a < 3; a++) out[a] = (float)M.g5x[idx][a];
}

void gcode_wcs_format(int cs, char* out, int n) {
    if (!out || n <= 0) return;
    if (cs >= 54 && cs <= 59) snprintf(out, (size_t)n, "G%d", cs);
    else if (cs >= WCS_G54_1_BASE && cs < WCS_G54_1_BASE + WCS_G54_1_COUNT)
        snprintf(out, (size_t)n, "G54.1 P%d", cs - WCS_G54_1_BASE);
    else snprintf(out, (size_t)n, "G?");
}

int gcode_get_active_wcs(void) {
    return M.cs;
}

void gcode_set_serial_mode(bool enabled) {
    g_serial_mode = enabled;
}

void gcode_request_hold(bool hold) {
    g_hold_req = hold;
    stepper_set_hold(hold);
}

void gcode_request_stop(void) {
    g_stop_req = true;
    g_stop = true;
}

void gcode_soft_reset(void) {
    g_stop_req = false;
    if (!g_alarm) g_stop = false;
    g_z_clamp_warned = false;
    g_hold_req = false;
    stepper_set_hold(false);
    g_paused = false;
    g_running = false;
    g_sub_return = false;
    g_pending_call = false;
    modal_reset();
    spindle_apply(false);
    coolant_apply(false);
    M.spindle = 0;
    M.coolant = false;
    for (int a = 0; a < 3; a++) M.tlo[a] = 0;
    g_vars.clear();
    gcode_sync_position();
}

bool gcode_in_alarm(void) { return g_alarm; }

int gcode_alarm_code(void) { return g_alarm_code; }

bool gcode_take_alarm_event(int* code) {
    if (!g_alarm_event) return false;
    g_alarm_event = false;
    if (code) *code = g_alarm_code;
    return true;
}

void gcode_alarm_set(int code) {
    alarm_trigger(code, "alarma");
}

void gcode_clear_alarm(void) {
    g_alarm = false;
    g_alarm_code = 0;
    g_alarm_event = false;
    g_stop = false;
    g_stop_req = false;
}

bool gcode_take_probe_result(float pos[3], bool* success) {
    if (!g_prb_pending) return false;
    g_prb_pending = false;
    for (int a = 0; a < 3; a++) pos[a] = (float)g_prb[a];
    *success = g_prb_ok;
    return true;
}

int gcode_get_tool(void) {
    return M.loaded_tool >= 0 ? M.loaded_tool : M.tool;
}

void gcode_format_gc(char* out, int n) {
    if (!out || n <= 0) return;
    const char* motion = "G0";
    switch (M.motion) {
        case 800: motion = "G80"; break;
        case 810: motion = "G81"; break;
        case 820: motion = "G82"; break;
        case 830: motion = "G83"; break;
        case 0: motion = "G0"; break;
        case 10: motion = "G1"; break;
        case 20: motion = "G2"; break;
        case 30: motion = "G3"; break;
        default: motion = "G0"; break;
    }
    char wcs[24];
    gcode_wcs_format(M.cs, wcs, sizeof wcs);
    snprintf(out, (size_t)n,
             "[GC:%s %s G%d G%d G%d G94 M%d M%d T%d F%.0f S%.0f]",
             motion, wcs, M.plane, M.metric ? 21 : 20, M.absolute ? 90 : 91,
             M.spindle ? M.spindle : 5, M.coolant ? 8 : 9,
             gcode_get_tool(), M.feed, M.spindle_speed);
}

static bool g_report_inch_gcode = false;

void gcode_set_report_inch(bool inch) { g_report_inch_gcode = inch; }

void gcode_get_io(bool* spindle_on, bool* coolant_on, float* spindle_speed) {
    if (spindle_on) *spindle_on = (M.spindle != 0);
    if (coolant_on) *coolant_on = M.coolant;
    if (spindle_speed) *spindle_speed = (float)M.spindle_speed;
}

static double fmt_len(double v) {
    return g_report_inch_gcode ? v / 25.4 : v;
}

void gcode_format_params(char* out, int n) {
    if (!out || n <= 0) return;
    int len = 0;
    len += snprintf(out + len, (size_t)(n - len), "[G54:%.3f,%.3f,%.3f]\r\n",
                    fmt_len(M.g5x[0][0]), fmt_len(M.g5x[0][1]), fmt_len(M.g5x[0][2]));
    for (int i = 1; i < 6 && len < n; i++) {
        len += snprintf(out + len, (size_t)(n - len), "[G%d:%.3f,%.3f,%.3f]\r\n",
                        54 + i, fmt_len(M.g5x[i][0]), fmt_len(M.g5x[i][1]), fmt_len(M.g5x[i][2]));
    }
    if (len < n)
        len += snprintf(out + len, (size_t)(n - len), "[G28:0.000,0.000,0.000]\r\n");
    if (len < n)
        len += snprintf(out + len, (size_t)(n - len), "[G30:%.3f,%.3f,%.3f]\r\n",
                        fmt_len(M.g30[0]), fmt_len(M.g30[1]), fmt_len(M.g30[2]));
    if (len < n)
        len += snprintf(out + len, (size_t)(n - len), "[G92:%.3f,%.3f,%.3f]\r\n",
                        fmt_len(M.g92[0]), fmt_len(M.g92[1]), fmt_len(M.g92[2]));
    if (len < n)
        len += snprintf(out + len, (size_t)(n - len), "[TLO:%.3f]\r\n", fmt_len(M.tlo[2]));
    if (len < n)
        snprintf(out + len, (size_t)(n - len), "[PRB:%.3f,%.3f,%.3f:%d]\r\n",
                 fmt_len(g_prb[0]), fmt_len(g_prb[1]), fmt_len(g_prb[2]), g_prb_ok ? 1 : 0);
}

bool gcode_exec_line(const char* line) {
    std::lock_guard<std::mutex> lk(g_exec_mu);
    if (g_alarm) {
        printf("ALARMA activa: haga HOME ($H) o desbloquee ($X)\n");
        return false;
    }
    g_line = 0;
    g_stop = false;
    g_sub_return = false;
    g_pending_call = false;
    LineResult r = exec_text(line);
    if (g_sub_return) {
        g_sub_return = false;
        fail("M99 fuera de subprograma");
        r = LR_ERR;
    }
    if (g_pending_call) {
        g_pending_call = false;
        fail("M98 solo funciona dentro de un archivo G-code");
        r = LR_ERR;
    }
    return r != LR_ERR;
}

bool gcode_parser_process_file(const char* filename) {
    std::lock_guard<std::mutex> lk(g_exec_mu);
    if (!filename) return false;
    if (g_alarm) {
        printf("ALARMA activa: haga HOME ($H) o desbloquee ($X)\n");
        return false;
    }
    if (cnf.require_homing && !limits_are_all_homed()) {
        printf("Haga HOME primero (require_homing=1 en cnc.conf)\n");
        return false;
    }
    FILE* chk = fopen(filename, "r");
    if (!chk) {
        printf("Error: Cannot open file %s\n", filename);
        return false;
    }
    fclose(chk);
    printf("Processing file: %s\n", filename);
    printf("Controles durante la ejecucion: 'p'=pausar, 'q'=detener\n");

    FileRun fr;
    if (!load_file_run(filename, fr)) return false;
    int total_lines = (int)fr.lines.size();

    stepper_set_enable(true);
    modal_reset();
    gcode_sync_position();
    spindle_apply(false);
    M.spindle = 0;

    g_stop = false;
    g_z_clamp_warned = false;
    g_line = 0;
    g_running = true;
    g_paused = false;
    g_sub_return = false;
    g_pending_call = false;
    g_total_lines = total_lines;
    g_start_ns = gpio_hal_time_ns();
    snprintf(g_file_name, sizeof g_file_name, "%s", filename);

    g_console_hold = g_console_quit = false;
    stepper_set_poll_hook(console_poll);
    LineResult r = exec_range(fr, 0, total_lines, 0);
    stepper_set_poll_hook(NULL);
    if (g_console_hold) stepper_set_hold(false);
    if (g_console_quit) {
        stepper_clear_stop_request();
        r = LR_STOP;
    }
    g_console_hold = g_console_quit = false;
    bool completed = (r == LR_OK || r == LR_END);
    bool stopped = (r == LR_STOP);
    bool had_error = (r == LR_ERR);
    if (!completed && !stopped && !had_error) completed = true;

    spindle_apply(false);
    coolant_apply(false);
    M.spindle = 0;
    M.coolant = false;
    gcode_sync_position();
    g_running = false;
    g_paused = false;
    gcode_report_status();
    if (completed) printf("Fin del archivo: %s\n", filename);
    else if (stopped) printf("Ejecucion detenida en la linea %d\n", g_line);
    else printf("Archivo con errores en la linea %d\n", g_line);
    return completed;
}
