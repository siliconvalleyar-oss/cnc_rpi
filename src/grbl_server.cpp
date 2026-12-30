#include "grbl_server.h"
#include "config.h"
#include "gcode.h"
#include "stepper.h"
#include "cnc_limits.h"
#include "gpio_hal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <poll.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

const char* kGreeting = "Grbl 1.1h ['$' for help]\r\n";
const char* kStatusIdle = "<Idle|MPos:0.000,0.000,0.000|FS:0,0|WCO:0.000,0.000,0.000|Ov:100,100,100>\r\n";

struct Conn {
    int fd;
    bool is_socket;
    std::mutex wlock;

    Conn(int f, bool s) : fd(f), is_socket(s) {}

    void send(const std::string& s) {
        std::lock_guard<std::mutex> lk(wlock);
        size_t off = 0;
        while (off < s.size()) {
            ssize_t n = ::write(fd, s.data() + off, s.size() - off);
            if (n < 0) {
                if (errno == EINTR) continue;
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    gpio_hal_delay_ms(1);
                    continue;
                }
                break;
            }
            if (n == 0) break;
            off += (size_t)n;
        }
    }
    void send_line(const char* s) {
        send(std::string(s) + "\r\n");
    }
};

struct Cmd {
    std::shared_ptr<Conn> conn;
    std::string line;
    bool reset = false;
};

std::atomic<bool> g_running{false};
std::atomic<bool> g_hold{false};
std::atomic<bool> g_homing{false};
std::atomic<bool> g_jog_active{false};
std::atomic<bool> g_jog_cancel{false};
std::atomic<bool> g_report_inch{false};

std::mutex g_qmu;
std::condition_variable g_qcv;
std::deque<Cmd> g_q;

std::thread g_tcp_thread;
std::thread g_exec_thread;
std::mutex g_conns_mu;
std::vector<std::thread> g_conn_threads;
int g_listen_fd = -1;
int g_serial_fd = -1;

void connection_reader(std::shared_ptr<Conn> c);

void spawn_reader(const std::shared_ptr<Conn>& conn) {
    std::lock_guard<std::mutex> lk(g_conns_mu);
    g_conn_threads.emplace_back(connection_reader, conn);
}

std::string trim_ws(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && isspace((unsigned char)s[a])) a++;
    while (b > a && isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

// ---------------------- reportes ---------------------------------------------

void build_status(std::string& out) {
    CncPosition p = stepper_get_position();
    float mp[3] = { p.x, p.y, p.z };
    float wco[3] = { 0.0f, 0.0f, 0.0f };
    float w[3];
    gcode_get_wco(wco);
    gcode_mpos_to_wpos(mp, w);

    float scale = g_report_inch.load() ? (1.0f / 25.4f) : 1.0f;
    GcodeProgress pr = gcode_parser_get_progress();

    const char* st = "Idle";
    if (g_homing.load()) st = "Home";
    else if (stepper_estop_triggered()) st = "Alarm";
    else if (g_hold.load() || pr.paused) st = "Hold";
    else if (g_jog_active.load()) st = "Jog";
    else if (pr.running || stepper_any_moving()) st = "Run";

    float feed = stepper_any_moving() ? stepper_actual_feed_mm_min()
                                      : stepper_get_feed_rate();
    if (g_report_inch.load()) feed /= 25.4f;
    int ov = stepper_get_feed_override();

    char b[256];
    snprintf(b, sizeof b,
             "<%s|MPos:%.3f,%.3f,%.3f|FS:%.0f,0|WCO:%.3f,%.3f,%.3f|Ov:%d,100,100>\r\n",
             st,
             mp[0] * scale, mp[1] * scale, mp[2] * scale,
             feed,
             wco[0] * scale, wco[1] * scale, wco[2] * scale,
             ov);
    out += b;
    if (cnf.probe_pin >= 0 && stepper_probe_triggered())
        out.insert(out.rfind('>'), "|Pn:P");
}

void send_status(const std::shared_ptr<Conn>& c) {
    if (!c) return;
    std::string s;
    build_status(s);
    if (s.empty()) s = kStatusIdle;
    c->send(s);
}

void send_settings(const std::shared_ptr<Conn>& c) {
    std::string s;
    char b[128];
    const int fixed[][2] = {
        {0, 10}, {1, 25}, {2, 0}, {4, 0}, {5, 0}, {6, 0},
        {10, 1}, {20, 0}, {21, 0}, {22, 1},
        {24, 25}, {25, 500}, {26, 250}, {27, 1},
        {30, 1000}, {31, 0}, {32, 0}
    };
    for (size_t i = 0; i < sizeof(fixed) / sizeof(fixed[0]); i++) {
        snprintf(b, sizeof b, "$%d=%d\r\n", fixed[i][0], fixed[i][1]);
        s += b;
    }
    // $3: mascara de inversion de sentido (X=1, Y=2, Z=4).
    int dir_mask = 0;
    for (int a = 0; a < 3; a++) {
        bool inv = (a == 0) ? cnf.x_invert_dir : (a == 1 ? cnf.y_invert_dir : cnf.z_invert_dir);
        if (inv) dir_mask |= 1 << a;
    }
    snprintf(b, sizeof b, "$3=%d\r\n", dir_mask);
    s += b;
    // $23: bit activo = el eje hace homing hacia MIN (X=1, Y=2, Z=4).
    int home_mask = 0;
    for (int a = 0; a < 3; a++)
        if (!axis_homes_to_max(a)) home_mask |= 1 << a;
    snprintf(b, sizeof b, "$23=%d\r\n", home_mask);
    s += b;
    snprintf(b, sizeof b, "$11=0.010\r\n$12=0.010\r\n$13=%d\r\n",
             g_report_inch.load() ? 1 : 0);
    s += b;
    snprintf(b, sizeof b, "$100=%.3f\r\n$101=%.3f\r\n$102=%.3f\r\n",
             cnf.x_steps_per_mm, cnf.y_steps_per_mm, cnf.z_steps_per_mm);
    s += b;
    float maxrate = cnf.default_feed > 0 ? cnf.default_feed : DEFAULT_FEED_RATE;
    snprintf(b, sizeof b, "$110=%.0f\r\n$111=%.0f\r\n$112=%.0f\r\n",
             maxrate, maxrate, maxrate);
    s += b;
    snprintf(b, sizeof b, "$120=%.0f\r\n$121=%.0f\r\n$122=%.0f\r\n",
             cnf.x_accel, cnf.y_accel, cnf.z_accel);
    s += b;
    snprintf(b, sizeof b, "$130=%.3f\r\n$131=%.3f\r\n$132=%.3f\r\n",
             cnf.x_max_travel, cnf.y_max_travel, cnf.z_max_travel);
    s += b;
    c->send(s);
}

// ---------------------- comandos $ -------------------------------------------

bool is_jog_line(const std::string& line) {
    if (line.size() < 3) return false;
    return line[0] == '$' && toupper((unsigned char)line[1]) == 'J' && line[2] == '=';
}

void handle_jog(const std::shared_ptr<Conn>& c, const std::string& line) {
    g_jog_cancel = false;
    // G90/G91 y G20/G21: en $J solo valen para este jog. Por defecto el jog
    // es relativo en mm (G91/G21), como en GRBL: ncSender envia $J=Y-5 F200
    // sin G91 y no debe heredar el modo modal del interprete.
    bool absolute = false, inches = false, machine = false;
    bool has[3] = { false, false, false };
    double val[3] = { 0.0, 0.0, 0.0 }, feed = 0.0;
    const char* p = line.c_str() + 3;   // saltar "$J="
    while (*p) {
        if (isspace((unsigned char)*p)) { p++; continue; }
        char L = (char)toupper((unsigned char)*p++);
        char* end = NULL;
        double v = strtod(p, &end);
        if (end == p) { c->send("error:2\r\n"); return; }
        p = end;
        switch (L) {
            case 'G':
                switch ((int)(v * 10.0 + 0.5)) {
                    case 200: inches = true; break;
                    case 210: inches = false; break;
                    case 530: machine = true; break;
                    case 900: absolute = true; break;
                    case 910: absolute = false; break;
                    default: c->send("error:16\r\n"); return;
                }
                break;
            case 'X': case 'Y': case 'Z':
                has[L - 'X'] = true; val[L - 'X'] = v; break;
            case 'F': feed = v; break;
            case 'N': break;
            default: c->send("error:16\r\n"); return;
        }
    }
    const double unit = inches ? 25.4 : 1.0;
    feed = feed > 0.0 ? feed * unit : cnf.default_feed;

    gcode_sync_position();
    CncPosition cur = stepper_get_position();
    const double pos[3] = { cur.x, cur.y, cur.z };
    float wco[3];
    gcode_get_wco(wco);
    double d[3] = { 0.0, 0.0, 0.0 };
    for (int a = 0; a < 3; a++) {
        if (!has[a]) continue;
        const double mm = val[a] * unit;
        if (machine) d[a] = mm - pos[a];
        else if (absolute) d[a] = mm + wco[a] - pos[a];
        else d[a] = mm;
    }
    const double dx = d[0], dy = d[1], dz = d[2];
    g_jog_active = true;
    bool ok = stepper_move_linear_mm((float)dx, (float)dy, (float)dz, (float)feed);
    g_jog_active = false;
    gcode_sync_position();
    if (stepper_stop_requested()) {
        if (g_jog_cancel.exchange(false)) {
            // Cancelacion de jog (0x85): GRBL responde ok al jog cancelado.
            stepper_clear_stop_request();
            c->send("ok\r\n");
        }
        return;
    }
    if (ok) c->send("ok\r\n");
    else c->send("error:1\r\n");
}

void handle_homing(const std::shared_ptr<Conn>& c, const std::string& line) {
    int mask = 7;   // X=1, Y=2, Z=4
    if (line.find('=') != std::string::npos) {
        mask = 0;
        for (size_t i = line.find('=') + 1; i < line.size(); i++) {
            char ch = (char)toupper((unsigned char)line[i]);
            if (ch == 'X') mask |= 1;
            else if (ch == 'Y') mask |= 2;
            else if (ch == 'Z') mask |= 4;
        }
        if (mask == 0) mask = 7;
    }
    bool all = (mask == 7);
    g_homing = true;
    g_hold = false;
    gcode_request_hold(false);
    bool ok = true;
    if (all) {
        ok = limits_home_all();
    } else {
        const int order[3] = { 2, 0, 1 };   // Z, X, Y
        for (int i = 0; i < 3 && ok; i++) {
            int a = order[i];
            if (mask & (1 << a)) ok = limits_homming_axis(a);
        }
    }
    if (ok && all && cnf.zero_after_home) gcode_set_origin_after_home();
    gcode_sync_position();
    g_homing = false;
    if (!ok) c->send("[MSG:Homing failed]\r\n");
    if (stepper_stop_requested()) return;
    c->send(ok ? "ok\r\n" : "error:1\r\n");
}

void handle_dollar(const std::shared_ptr<Conn>& c, const std::string& line) {
    if (line == "$I") {
        c->send("[VER:1.1h.20190825:]\r\n");
        c->send("[OPT:V,15,128]\r\n");
        c->send("[NEWOPT:ENUMS,RT+,HOME,ES,REBOOT,EXPR,TC,SED,RTC,ETH,YM]\r\n");
        c->send("[FIRMWARE:grblHAL]\r\n");
        c->send("ok\r\n");
        return;
    }
    if (line == "$G") {
        char b[256];
        gcode_format_gc(b, sizeof b);
        c->send_line(b);
        c->send("ok\r\n");
        return;
    }
    if (line == "$#") {
        char* b = (char*)malloc(2048);
        if (b) {
            gcode_format_params(b, 2048);
            c->send(b);
            free(b);
        }
        c->send("ok\r\n");
        return;
    }
    if (line == "$$") {
        send_settings(c);
        c->send("ok\r\n");
        return;
    }
    if (line == "$X") {
        c->send("[MSG:Caution: Unlocked]\r\n");
        c->send("ok\r\n");
        return;
    }
    if (line.compare(0, 2, "$H") == 0 &&
        (line.size() == 2 || line[2] == '=')) {
        handle_homing(c, line);
        return;
    }
    if (is_jog_line(line)) {
        handle_jog(c, line);
        return;
    }
    if (line.compare(0, 4, "$13=") == 0) {
        int v = atoi(line.c_str() + 4);
        g_report_inch = (v != 0);
        c->send("ok\r\n");
        return;
    }
    if (line == "$13") {
        char b[32];
        snprintf(b, sizeof b, "$13=%d\r\n", g_report_inch.load() ? 1 : 0);
        c->send(b);
        c->send("ok\r\n");
        return;
    }
    if (line.compare(0, 3, "$3=") == 0) {
        // Mascara de inversion de sentido (X=1, Y=2, Z=4), igual que GRBL.
        int v = atoi(line.c_str() + 3);
        cnf.x_invert_dir = (v & 1) != 0;
        cnf.y_invert_dir = (v & 2) != 0;
        cnf.z_invert_dir = (v & 4) != 0;
        c->send("ok\r\n");
        return;
    }
    if (line == "$3") {
        int dir_mask = 0;
        if (cnf.x_invert_dir) dir_mask |= 1;
        if (cnf.y_invert_dir) dir_mask |= 2;
        if (cnf.z_invert_dir) dir_mask |= 4;
        char b[32];
        snprintf(b, sizeof b, "$3=%d\r\n", dir_mask);
        c->send(b);
        c->send("ok\r\n");
        return;
    }
    if (line.compare(0, 4, "$23=") == 0) {
        // Bit activo = homing hacia MIN (X=1, Y=2, Z=4), igual que GRBL.
        int v = atoi(line.c_str() + 4);
        cnf.x_home_dir = (v & 1) ? -1 : 1;
        cnf.y_home_dir = (v & 2) ? -1 : 1;
        cnf.z_home_dir = (v & 4) ? -1 : 1;
        limits_init();
        c->send("ok\r\n");
        return;
    }
    if (line == "$23") {
        int home_mask = 0;
        for (int a = 0; a < 3; a++)
            if (!axis_homes_to_max(a)) home_mask |= 1 << a;
        char b[32];
        snprintf(b, sizeof b, "$23=%d\r\n", home_mask);
        c->send(b);
        c->send("ok\r\n");
        return;
    }
    if (strcasecmp(line.c_str(), "$pinstate") == 0) {
        c->send("ok\r\n");
        return;
    }
    if (strcasecmp(line.c_str(), "$#=_tool_offset") == 0) {
        c->send("[PARAM:_TOOL_OFFSET=0]\r\n");
        c->send("ok\r\n");
        return;
    }
    if (line.compare(0, 2, "$N") == 0) {
        if (line.find('=') == std::string::npos) {
            c->send("$N0=\r\n$N1=\r\n");
        }
        c->send("ok\r\n");
        return;
    }
    if (line == "$L") {
        c->send("ok\r\n");
        return;
    }
    if (line == "$" || line == "$ ") {
        c->send("[HLP:$$ $# $G $I $N $H $X $J= $13=]\r\n");
        c->send("ok\r\n");
        return;
    }
    if (line.find('=') != std::string::npos) {
        // Escritura de ajustes ($n=valor): se acepta.
        c->send("ok\r\n");
        return;
    }
    c->send("error:3\r\n");
}

// ---------------------- hilo de lectura de cada conexion ----------------------

void enqueue(const std::shared_ptr<Conn>& c, const std::string& line, bool reset) {
    {
        std::lock_guard<std::mutex> lk(g_qmu);
        if (reset) g_q.clear();
        Cmd cmd;
        cmd.conn = c;
        cmd.line = line;
        cmd.reset = reset;
        g_q.push_back(cmd);
    }
    g_qcv.notify_all();
}

void jog_cancel(const std::shared_ptr<Conn>& c) {
    // Detener el jog activo y descartar los que estan en la cola.
    if (g_jog_active.load()) {
        g_jog_cancel = true;
        stepper_request_stop();
    }
    std::deque<Cmd> cancelados;
    {
        std::lock_guard<std::mutex> lk(g_qmu);
        for (auto it = g_q.begin(); it != g_q.end(); ) {
            if (is_jog_line(trim_ws(it->line))) {
                cancelados.push_back(*it);
                it = g_q.erase(it);
            } else {
                ++it;
            }
        }
    }
    for (auto& cmd : cancelados) {
        if (cmd.conn) cmd.conn->send("ok\r\n");
    }
    (void)c;
}

void handle_realtime_byte(const std::shared_ptr<Conn>& c, unsigned char b,
                          std::string& line) {
    if (b == 0x18) {
        line.clear();
        g_hold = false;
        gcode_request_stop();
        stepper_request_stop();
        gcode_request_hold(false);
        enqueue(c, "", true);
    } else if (b == '?' || b == 0x87) {
        send_status(c);
    } else if (b == '!') {
        if (g_jog_active.load()) {     // como GRBL: ! durante jog lo cancela
            jog_cancel(c);
        } else {
            g_hold = true;
            gcode_request_hold(true);
        }
    } else if (b == '~') {
        g_hold = false;
        gcode_request_hold(false);
    } else if (b == 0x85) {
        jog_cancel(c);
    } else if (b == 0x90) {
        stepper_set_feed_override(100);
    } else if (b == 0x91) {
        int v = stepper_get_feed_override() + 10;
        if (v > 200) v = 200;
        stepper_set_feed_override(v);
    } else if (b == 0x92) {
        int v = stepper_get_feed_override() - 10;
        if (v < 10) v = 10;
        stepper_set_feed_override(v);
    } else if (b == 0x93) {
        int v = stepper_get_feed_override() + 1;
        if (v > 200) v = 200;
        stepper_set_feed_override(v);
    } else if (b == 0x94) {
        int v = stepper_get_feed_override() - 1;
        if (v < 10) v = 10;
        stepper_set_feed_override(v);
    }
}

void connection_reader(std::shared_ptr<Conn> c) {
    std::string line;
    unsigned char buf[256];
    while (g_running.load()) {
        struct pollfd pfd;
        pfd.fd = c->fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, 100);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) continue;
        if (pfd.revents & (POLLERR | POLLNVAL | POLLHUP)) {
            if (!(pfd.revents & POLLIN)) break;
        }
        ssize_t n = ::read(c->fd, buf, sizeof buf);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                continue;
            break;
        }
        if (n == 0) {
            if (c->is_socket) break;
            continue;
        }
        for (ssize_t i = 0; i < n; i++) {
            unsigned char b = buf[i];
            if (b == 0x18 || b == '?' || b == '!' || b == '~' ||
                (b >= 0x85 && b <= 0x94)) {
                handle_realtime_byte(c, b, line);
                continue;
            }
            if (b == '\n' || b == '\r') {
                if (!line.empty()) {
                    enqueue(c, line, false);
                    line.clear();
                }
            } else if (line.size() < 1024) {
                line.push_back((char)b);
            }
        }
    }
    if (c->fd >= 0) {
        if (c->is_socket) shutdown(c->fd, SHUT_RDWR);
        ::close(c->fd);
        c->fd = -1;
    }
}

// ---------------------- ejecutor de comandos ----------------------------------

void exec_loop() {
    for (;;) {
        Cmd cmd;
        {
            std::unique_lock<std::mutex> lk(g_qmu);
            g_qcv.wait(lk, [] { return !g_q.empty() || !g_running.load(); });
            if (g_q.empty()) {
                if (!g_running.load()) break;
                continue;
            }
            cmd = std::move(g_q.front());
            g_q.pop_front();
        }
        if (!cmd.conn) continue;

        if (cmd.reset) {
            stepper_clear_stop_request();
            gcode_soft_reset();
            g_homing = false;
            g_hold = false;
            gcode_request_hold(false);
            cmd.conn->send(kGreeting);
            continue;
        }

        // Feed hold entre lineas: se reanuda con ~ (o se cancela con reset).
        while (g_hold.load() && g_running.load() && !stepper_stop_requested()) {
            gpio_hal_delay_ms(10);
        }
        if (!g_running.load()) break;

        std::string line = trim_ws(cmd.line);
        if (line.empty()) {
            cmd.conn->send("ok\r\n");
            continue;
        }
        if (line[0] == '$') {
            handle_dollar(cmd.conn, line);
            continue;
        }

        gcode_set_serial_mode(true);
        bool ok = gcode_exec_line(line.c_str());
        gcode_set_serial_mode(false);
        float prb[3];
        bool prb_ok = false;
        if (gcode_take_probe_result(prb, &prb_ok)) {
            const float k = g_report_inch.load() ? (1.0f / 25.4f) : 1.0f;
            char b[96];
            snprintf(b, sizeof b, "[PRB:%.3f,%.3f,%.3f:%d]\r\n",
                     prb[0] * k, prb[1] * k, prb[2] * k, prb_ok ? 1 : 0);
            cmd.conn->send(b);
        }
        if (stepper_stop_requested()) continue;
        cmd.conn->send(ok ? "ok\r\n" : "error:20\r\n");
    }
}

// ---------------------- transporte TCP y serie -------------------------------

void tcp_server_loop() {
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) {
        printf("GRBL TCP: no se pudo crear socket (%s)\n", strerror(errno));
        return;
    }
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons((uint16_t)cnf.tcp_port);
    if (bind(lfd, (struct sockaddr*)&addr, sizeof addr) < 0) {
        printf("GRBL TCP: no se pudo abrir puerto %d (%s)\n",
               cnf.tcp_port, strerror(errno));
        close(lfd);
        return;
    }
    if (listen(lfd, 4) < 0) {
        printf("GRBL TCP: listen fallo (%s)\n", strerror(errno));
        close(lfd);
        return;
    }
    g_listen_fd = lfd;
    printf("GRBL TCP: escuchando en puerto %d\n", cnf.tcp_port);

    while (g_running.load()) {
        struct pollfd pfd;
        pfd.fd = lfd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int pr = poll(&pfd, 1, 200);
        if (pr <= 0) continue;
        struct sockaddr_in cli;
        socklen_t clen = sizeof cli;
        int cfd = accept(lfd, (struct sockaddr*)&cli, &clen);
        if (cfd < 0) {
            if (errno == EINTR) continue;
            if (!g_running.load()) break;
            continue;
        }
        setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
        printf("GRBL TCP: cliente conectado %s\n", inet_ntoa(cli.sin_addr));
        auto conn = std::make_shared<Conn>(cfd, true);
        spawn_reader(conn);
    }
    if (g_listen_fd >= 0) {
        close(g_listen_fd);
        g_listen_fd = -1;
    }
}

int open_serial_raw(const char* dev) {
    int fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        printf("GRBL serie: no se pudo abrir %s (%s)\n", dev, strerror(errno));
        return -1;
    }
    struct termios tty;
    if (tcgetattr(fd, &tty) != 0) {
        close(fd);
        return -1;
    }
    cfmakeraw(&tty);
    cfsetispeed(&tty, B115200);
    cfsetospeed(&tty, B115200);
    tty.c_cflag |= (CLOCAL | CREAD);
    tty.c_cflag &= ~CRTSCTS;
    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;
    if (tcsetattr(fd, TCSANOW, &tty) != 0) {
        close(fd);
        return -1;
    }
    tcflush(fd, TCIOFLUSH);
    return fd;
}

} // namespace

// ============================== API publica ==================================

void grbl_server_start(void) {
    if (g_running.load()) return;
    g_running = true;

    g_exec_thread = std::thread(exec_loop);

    if (cnf.tcp_port > 0) {
        g_tcp_thread = std::thread(tcp_server_loop);
    } else {
        printf("GRBL TCP: deshabilitado (tcp_port = %d)\n", cnf.tcp_port);
    }

    if (cnf.serial_port[0] != '\0' && strcmp(cnf.serial_port, "-1") != 0) {
        char path[64];
        if (cnf.serial_port[0] == '/')
            snprintf(path, sizeof path, "%s", cnf.serial_port);
        else
            snprintf(path, sizeof path, "/dev/%s", cnf.serial_port);
        int fd = open_serial_raw(path);
        if (fd >= 0) {
            g_serial_fd = fd;
            printf("GRBL serie: usando %s a 115200\n", path);
            auto conn = std::make_shared<Conn>(fd, false);
            conn->send(kGreeting);
            spawn_reader(conn);
        }
    }
}

void grbl_server_stop(void) {
    if (!g_running.load()) return;
    g_running = false;
    g_hold = false;
    g_jog_cancel = false;
    gcode_request_hold(false);
    gcode_request_stop();
    stepper_request_stop();
    g_qcv.notify_all();
    if (g_listen_fd >= 0) {
        shutdown(g_listen_fd, SHUT_RDWR);
    }
    // Los hilos lectores cierran sus propios descriptores (TCP y serie).
    // Solo se espera a que terminen para evitar doble close.
    if (g_tcp_thread.joinable()) g_tcp_thread.join();
    std::vector<std::thread> readers;
    {
        std::lock_guard<std::mutex> lk(g_conns_mu);
        readers.swap(g_conn_threads);
    }
    for (auto& t : readers) {
        if (t.joinable()) t.join();
    }
    g_serial_fd = -1;
    if (g_exec_thread.joinable()) g_exec_thread.join();
    {
        std::lock_guard<std::mutex> lk(g_qmu);
        g_q.clear();
    }
    stepper_clear_stop_request();
}

bool grbl_server_running(void) {
    return g_running.load();
}
