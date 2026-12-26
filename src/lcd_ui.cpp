#include "lcd_ui.hpp"
#include "st7920_lcd.hpp"
#include "config.h"
#include "stepper.h"
#include "cnc_limits.h"
#include "gcode.h"
#include <dirent.h>
#include <strings.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include <mutex>
#include <algorithm>

namespace {

enum Screen { SC_STATUS, SC_MENU, SC_FILES };

enum Action {
    ACT_STATUS,
    ACT_HOME_ALL,
    ACT_HOME_X,
    ACT_HOME_Y,
    ACT_HOME_Z,
    ACT_SET_ORIGIN,
    ACT_GOTO_ORIGIN,
    ACT_JOG_XM,
    ACT_JOG_XP,
    ACT_JOG_YM,
    ACT_JOG_YP,
    ACT_JOG_ZM,
    ACT_JOG_ZP,
    ACT_FILES
};

struct MenuItem {
    const char* label;
    Action action;
};

static const MenuItem kItems[] = {
    { "Estado",       ACT_STATUS },
    { "Home todos",   ACT_HOME_ALL },
    { "Home X",       ACT_HOME_X },
    { "Home Y",       ACT_HOME_Y },
    { "Home Z",       ACT_HOME_Z },
    { "Fijar origen", ACT_SET_ORIGIN },
    { "Ir al origen", ACT_GOTO_ORIGIN },
    { "Jog X -1mm",   ACT_JOG_XM },
    { "Jog X +1mm",   ACT_JOG_XP },
    { "Jog Y -1mm",   ACT_JOG_YM },
    { "Jog Y +1mm",   ACT_JOG_YP },
    { "Jog Z -1mm",   ACT_JOG_ZM },
    { "Jog Z +1mm",   ACT_JOG_ZP },
    { "Archivos",     ACT_FILES },
};
static const int kItemCount = (int)(sizeof(kItems) / sizeof(kItems[0]));

static St7920Lcd* g_lcd = nullptr;
static std::mutex g_mutex;
static Screen g_screen = SC_STATUS;
static int g_cursor = 0;
static int g_file_cursor = 0;
static std::vector<std::string> g_files;

static bool has_gcode_extension(const char* name) {
    const char* dot = strrchr(name, '.');
    if (!dot) return false;
    static const char* exts[] = { ".txt", ".nc", ".gcode", ".ngc", ".tap" };
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); i++) {
        if (strcasecmp(dot, exts[i]) == 0) return true;
    }
    return false;
}

static void scan_files_locked() {
    g_files.clear();
    DIR* dir = opendir(cnf.gcode_dir);
    if (!dir) return;
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        if (!has_gcode_extension(ent->d_name)) continue;
        if (g_files.size() >= 64) break;
        g_files.push_back(std::string(ent->d_name));
    }
    closedir(dir);
    std::sort(g_files.begin(), g_files.end(),
              [](const std::string& a, const std::string& b) {
                  return strcasecmp(a.c_str(), b.c_str()) < 0;
              });
}

static void sync_parser_to_stepper() {
    CncPosition p = stepper_get_position();
    gcode_parser_set_position(p.x, p.y, p.z);
}

static void do_home_all() {
    bool ok = limits_home_all();
    if (ok && cnf.zero_after_home) gcode_set_origin_after_home();
    sync_parser_to_stepper();
}

static void do_home_axis(int axis) {
    limits_homming_axis(axis);
    sync_parser_to_stepper();
}

static void do_set_origin() {
    gcode_set_origin_here();
    sync_parser_to_stepper();
}

static void do_goto_origin() {
    CncPosition p = stepper_get_position();
    float o[3];
    gcode_get_wco(o);
    for (int a = 0; a < 3; a++) {
        float max_mm = a == 0 ? cnf.x_max_travel
                     : (a == 1 ? cnf.y_max_travel : cnf.z_max_travel);
        if (o[a] < -1e-4f || o[a] > max_mm + 1e-4f) return;
    }
    float zup = p.z > o[2] ? p.z : o[2];
    bool ok = stepper_move_linear_mm(0.0f, 0.0f, zup - p.z, cnf.default_feed);
    if (ok) ok = stepper_move_linear_mm(o[0] - p.x, o[1] - p.y, 0.0f, cnf.default_feed);
    if (ok) ok = stepper_move_linear_mm(0.0f, 0.0f, o[2] - zup, cnf.default_feed);
    stepper_set_enable(false);
    sync_parser_to_stepper();
}

static void do_jog(int axis, float dist) {
    float dx = 0.0f, dy = 0.0f, dz = 0.0f;
    if (axis == 0) dx = dist;
    else if (axis == 1) dy = dist;
    else dz = dist;
    stepper_move_linear_mm(dx, dy, dz, cnf.default_feed);
    stepper_set_enable(false);
    sync_parser_to_stepper();
}

static void do_run_file(const std::string& name) {
    char path[512];
    snprintf(path, sizeof(path), "%s%s", cnf.gcode_dir, name.c_str());
    gcode_parser_process_file(path);
    sync_parser_to_stepper();
}

static void render_status_locked(char rows[4][32]) {
    CncPosition p = stepper_get_position();
    GcodeProgress pr = gcode_parser_get_progress();
    float feed = stepper_any_moving() ? stepper_actual_feed_mm_min()
                                      : stepper_get_feed_rate();

    if (stepper_estop_triggered()) {
        snprintf(rows[0], 32, "CNC ALARMA");
    } else if (pr.paused) {
        snprintf(rows[0], 32, "CNC HOLD");
    } else if (pr.running) {
        snprintf(rows[0], 32, "CNC RUN %d/%d", pr.line, pr.total_lines);
    } else if (stepper_any_moving()) {
        snprintf(rows[0], 32, "CNC MOVIENDO");
    } else {
        snprintf(rows[0], 32, "CNC IDLE");
    }
    snprintf(rows[1], 32, "X:%7.2f", p.x);
    snprintf(rows[2], 32, "Y:%7.2f", p.y);
    snprintf(rows[3], 32, "Z:%7.2f F%4.0f", p.z, feed);
}

static void render_menu_locked(char rows[4][32]) {
    snprintf(rows[0], 32, "MENU %d/%d", g_cursor + 1, kItemCount);
    int start = (g_cursor / 3) * 3;
    for (int i = 0; i < 3; i++) {
        int idx = start + i;
        if (idx < kItemCount) {
            snprintf(rows[i + 1], 32, "%c%.14s",
                     idx == g_cursor ? '>' : ' ', kItems[idx].label);
        } else {
            snprintf(rows[i + 1], 32, "%16s", "");
        }
    }
}

static void render_files_locked(char rows[4][32]) {
    int total = 1 + (int)g_files.size();
    snprintf(rows[0], 32, "ARCHIVOS %d", (int)g_files.size());
    int start = (g_file_cursor / 3) * 3;
    for (int i = 0; i < 3; i++) {
        int idx = start + i;
        if (idx < total) {
            const char* label = (idx == 0) ? ".. Volver" : g_files[idx - 1].c_str();
            snprintf(rows[i + 1], 32, "%c%.14s",
                     idx == g_file_cursor ? '>' : ' ', label);
        } else {
            snprintf(rows[i + 1], 32, "%16s", "");
        }
    }
}

} // namespace

void lcd_ui_init(St7920Lcd* lcd) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_lcd = lcd;
    g_screen = SC_STATUS;
    g_cursor = 0;
    g_file_cursor = 0;
    g_files.clear();
}

void lcd_ui_render() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_lcd || !g_lcd->ready()) return;

    char rows[4][32] = {};
    if (g_screen == SC_STATUS) render_status_locked(rows);
    else if (g_screen == SC_MENU) render_menu_locked(rows);
    else render_files_locked(rows);

    for (int r = 0; r < 4; r++) g_lcd->write_row(r, rows[r]);
    g_lcd->update();
}

void lcd_ui_input(int delta, bool click) {
    Action pending = ACT_STATUS;
    bool run_action = false;
    bool run_file = false;
    std::string file_to_run;

    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_lcd || !g_lcd->ready()) return;

        if (g_screen == SC_STATUS) {
            if (delta != 0 || click) {
                g_screen = SC_MENU;
                g_cursor = 0;
            }
        } else if (g_screen == SC_MENU) {
            if (delta != 0) {
                g_cursor = (g_cursor + delta) % kItemCount;
                if (g_cursor < 0) g_cursor += kItemCount;
            }
            if (click) {
                Action act = kItems[g_cursor].action;
                if (act == ACT_STATUS) {
                    g_screen = SC_STATUS;
                } else if (act == ACT_FILES) {
                    scan_files_locked();
                    g_screen = SC_FILES;
                    g_file_cursor = 0;
                } else {
                    g_screen = SC_STATUS;
                    pending = act;
                    run_action = true;
                }
            }
        } else { // SC_FILES
            int total = 1 + (int)g_files.size();
            if (delta != 0) {
                g_file_cursor = (g_file_cursor + delta) % total;
                if (g_file_cursor < 0) g_file_cursor += total;
            }
            if (click) {
                if (g_file_cursor == 0 || g_files.empty()) {
                    g_screen = SC_MENU;
                    g_cursor = 0;
                } else {
                    int idx = g_file_cursor - 1;
                    if (idx >= 0 && idx < (int)g_files.size()) {
                        file_to_run = g_files[idx];
                        g_screen = SC_STATUS;
                        run_file = true;
                    }
                }
            }
        }
    }

    if (run_action) {
        switch (pending) {
            case ACT_HOME_ALL: do_home_all(); break;
            case ACT_HOME_X: do_home_axis(0); break;
            case ACT_HOME_Y: do_home_axis(1); break;
            case ACT_HOME_Z: do_home_axis(2); break;
            case ACT_SET_ORIGIN: do_set_origin(); break;
            case ACT_GOTO_ORIGIN: do_goto_origin(); break;
            case ACT_JOG_XM: do_jog(0, -1.0f); break;
            case ACT_JOG_XP: do_jog(0, 1.0f); break;
            case ACT_JOG_YM: do_jog(1, -1.0f); break;
            case ACT_JOG_YP: do_jog(1, 1.0f); break;
            case ACT_JOG_ZM: do_jog(2, -1.0f); break;
            case ACT_JOG_ZP: do_jog(2, 1.0f); break;
            default: break;
        }
    } else if (run_file) {
        do_run_file(file_to_run);
    }

    lcd_ui_render();
}
