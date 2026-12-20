#include "menu.h"
#include "config.h"
#include "beep.h"
#include "serial_comm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/select.h>
#include <sys/types.h>
#include <dirent.h>

// Estado del menu
static bool g_menu_running = false;

// Declaración externa del objeto serial (definido en main.cpp)
extern SerialComm serial;

// Lista de archivos del directorio GCODE_DIR (maximo 64)
#define MAX_FILES 64
static char* g_files[MAX_FILES];
static int g_file_count = 0;

// Nombres y punteros de configuracion por eje (escalable a mas ejes anadiendo entradas)
#define N_AXES_CONFIG 3
static const char* g_axis_names[N_AXES_CONFIG] = { "X", "Y", "Z" };

static float* axis_steps_ptr(int axis) {
    switch (axis) {
        case 0: return &cnf.x_steps_per_mm;
        case 1: return &cnf.y_steps_per_mm;
        default: return &cnf.z_steps_per_mm;
    }
}

static float* axis_travel_ptr(int axis) {
    switch (axis) {
        case 0: return &cnf.x_max_travel;
        case 1: return &cnf.y_max_travel;
        default: return &cnf.z_max_travel;
    }
}

static void trim_newline(char* s) {
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r' ||
                     s[n - 1] == ' '  || s[n - 1] == '\t')) {
        s[--n] = '\0';
    }
}

// Lee una linea de stdin. Devuelve false si no hay entrada (EOF).
static bool read_line(const char* prompt, char* buf, size_t size) {
    printf("%s", prompt);
    fflush(stdout);
    if (!fgets(buf, (int)size, stdin)) {
        buf[0] = '\0';
        return false;
    }
    trim_newline(buf);
    return true;
}

static bool ask_float(const char* prompt, float current, float* result) {
    char buf[64];
    if (!read_line(prompt, buf, sizeof(buf))) return false;
    if (buf[0] == '\0') {
        *result = current;  // Enter mantiene el valor actual
        return true;
    }
    char* end = NULL;
    float v = strtof(buf, &end);
    if (end == buf || v <= 0.0f) {
        printf("Valor invalido. Se mantiene %.3f\n", current);
        return false;
    }
    *result = v;
    return true;
}

static int ask_int(const char* prompt, int current) {
    char buf[64];
    if (!read_line(prompt, buf, sizeof(buf))) return current;
    if (buf[0] == '\0') return current;
    char* end = NULL;
    long v = strtol(buf, &end, 10);
    if (end == buf) return current;
    return (int)v;
}

// --- Lista de archivos G-code ------------------------------------------------

static bool has_gcode_extension(const char* name) {
    const char* dot = strrchr(name, '.');
    if (!dot) return false;
    static const char* exts[] = { ".txt", ".nc", ".gcode", ".ngc", ".tap" };
    for (size_t i = 0; i < sizeof(exts) / sizeof(exts[0]); i++) {
        if (strcasecmp(dot, exts[i]) == 0) return true;
    }
    return false;
}

static int cmp_files(const void* a, const void* b) {
    return strcasecmp(*(const char* const*)a, *(const char* const*)b);
}

static void free_file_list(void) {
    for (int i = 0; i < g_file_count; i++) {
        free(g_files[i]);
        g_files[i] = NULL;
    }
    g_file_count = 0;
}

static void scan_gcode_files(void) {
    free_file_list();

    DIR* dir = opendir(cnf.gcode_dir);
    if (!dir) {
        printf("No se puede abrir el directorio %s\n", cnf.gcode_dir);
        return;
    }
    struct dirent* ent;
    while ((ent = readdir(dir)) != NULL && g_file_count < MAX_FILES) {
        if (ent->d_name[0] == '.') continue;
        if (!has_gcode_extension(ent->d_name)) continue;
        g_files[g_file_count] = strdup(ent->d_name);
        if (g_files[g_file_count]) g_file_count++;
    }
    closedir(dir);

    qsort(g_files, (size_t)g_file_count, sizeof(char*), cmp_files);
}

// --- Pantallas y acciones ----------------------------------------------------

static void sync_parser_to_stepper(void) {
    CncPosition p = stepper_get_position();
    gcode_parser_set_position(p.x, p.y, p.z);
}

static void show_status(void) {
    CncPosition p = stepper_get_position();
    float mp[3] = { p.x, p.y, p.z };
    float wp[3];
    gcode_mpos_to_wpos(mp, wp);
    printf("\n--- ESTADO CNC ---\n");
    printf("Posicion maquina (MPos): X=%.3f  Y=%.3f  Z=%.3f mm\n", p.x, p.y, p.z);
    printf("Posicion trabajo (WPos): X=%.3f  Y=%.3f  Z=%.3f mm\n", wp[0], wp[1], wp[2]);
    printf("Homing: %s\n", limits_are_all_homed() ? "completo" : "pendiente");
    char wname[24];
    gcode_wcs_format(gcode_get_active_wcs(), wname, sizeof wname);
    printf("Origen activo: %s\n", wname);
    printf("Paro de emergencia: %s\n",
           cnf.estop_pin < 0 ? "sin configurar" :
           (stepper_estop_triggered() ? "ACTIVADO" : "ok"));
    printf("Feed por defecto: %.1f mm/min | Override: %d%% | Real: %.0f mm/min\n",
           cnf.default_feed, stepper_get_feed_override(),
           stepper_actual_feed_mm_min());
    gcode_report_status();
    printf("Pasos/mm: X=%.1f Y=%.1f Z=%.1f\n",
           cnf.x_steps_per_mm, cnf.y_steps_per_mm, cnf.z_steps_per_mm);
    printf("Recorridos: X=%.1f Y=%.1f Z=%.1f mm\n",
           cnf.x_max_travel, cnf.y_max_travel, cnf.z_max_travel);
    printf("Finales de carrera (MIN/MAX):\n");
    for (int a = 0; a < N_AXES_CONFIG; a++) {
        printf("  %s: min=%s max=%s\n", g_axis_names[a],
               limits_min_triggered(a) ? "TRIG" : "ok",
               limits_max_triggered(a) ? "TRIG" : "ok");
    }
    app_refresh_display();
}

static void action_home_all(void) {
    printf("Haciendo homing de todos los ejes...\n");
    bool ok = limits_home_all();
    if (ok && cnf.zero_after_home) gcode_set_origin_after_home();
    sync_parser_to_stepper();
    if (ok)
        printf("Homing terminado. Origen de trabajo XY fijado en la posicion actual (Z en maquina).\n");
    else
        printf("ERROR: homing incompleto. Revise los finales de carrera y la configuracion.\n");
    app_refresh_display();
}

static void action_home_axis(void) {
    int a = ask_int("Eje a homing (0=X, 1=Y, 2=Z): ", -1);
    if (a < 0 || a >= N_AXES_CONFIG) {
        printf("Eje invalido.\n");
        return;
    }
    printf("Homing eje %s...\n", g_axis_names[a]);
    bool ok = limits_homming_axis(a);
    stepper_set_enable(false);
    sync_parser_to_stepper();
    printf("Homing eje %s: %s\n", g_axis_names[a], ok ? "OK" : "TIMEOUT");
    app_refresh_display();
}

static void action_jog(void) {
    CncPosition p = stepper_get_position();
    printf("Posicion actual: X=%.2f Y=%.2f Z=%.2f mm\n", p.x, p.y, p.z);

    int a = ask_int("Eje (0=X, 1=Y, 2=Z): ", -1);
    if (a < 0 || a >= N_AXES_CONFIG) {
        printf("Eje invalido.\n");
        return;
    }
    char buf[64];
    if (!read_line("Distancia en mm (negativo = retroceder): ", buf, sizeof(buf))) return;
    char* end = NULL;
    float dist = strtof(buf, &end);
    if (end == buf || dist == 0.0f) {
        printf("Distancia invalida.\n");
        return;
    }

    float dx = 0.0f, dy = 0.0f, dz = 0.0f;
    switch (a) {
        case 0: dx = dist; break;
        case 1: dy = dist; break;
        default: dz = dist; break;
    }
    if (!stepper_move_linear_mm(dx, dy, dz, cnf.default_feed)) {
        printf("Movimiento detenido por final de carrera.\n");
    }
    stepper_set_enable(false);
    sync_parser_to_stepper();

    p = stepper_get_position();
    printf("Posicion nueva: X=%.2f Y=%.2f Z=%.2f mm\n", p.x, p.y, p.z);
    app_refresh_display();
}

static void action_set_origin(void) {
    printf("Fijando origen de trabajo (WPos=0) en la posicion actual...\n");
    gcode_set_origin_here();   // Ajusta solo el offset de trabajo, no mueve ni pisa MPos
    sync_parser_to_stepper();
    printf("Origen de trabajo fijado (la posicion de maquina no cambia).\n");
    app_refresh_display();
}

static void action_goto_origin(void) {
    CncPosition p = stepper_get_position();
    float o[3];
    gcode_get_wco(o);   // posicion de maquina donde esta el cero de trabajo
    for (int a = 0; a < N_AXES_CONFIG; a++) {
        float max_mm = a == 0 ? cnf.x_max_travel : (a == 1 ? cnf.y_max_travel : cnf.z_max_travel);
        if (o[a] < -1e-4f || o[a] > max_mm + 1e-4f) {
            printf("Origen de trabajo fuera de recorrido en %s (%.2f mm).\n", g_axis_names[a], o[a]);
            return;
        }
    }
    printf("Yendo al origen de trabajo X=%.2f Y=%.2f Z=%.2f (MPos)...\n", o[0], o[1], o[2]);
    // Primero subir Z, luego XY, luego bajar Z
    float zup = p.z > o[2] ? p.z : o[2];
    bool ok = stepper_move_linear_mm(0.0f, 0.0f, zup - p.z, cnf.default_feed);
    if (ok) ok = stepper_move_linear_mm(o[0] - p.x, o[1] - p.y, 0.0f, cnf.default_feed);
    if (ok) ok = stepper_move_linear_mm(0.0f, 0.0f, o[2] - zup, cnf.default_feed);
    stepper_set_enable(false);
    sync_parser_to_stepper();
    printf(ok ? "En origen de trabajo.\n" : "Movimiento detenido por final de carrera.\n");
    app_refresh_display();
}

static void action_run_file(void) {
    scan_gcode_files();
    if (g_file_count == 0) {
        printf("Sin archivos G-code en %s\n", cnf.gcode_dir);
        return;
    }
    printf("\nArchivos en %s:\n", cnf.gcode_dir);
    for (int i = 0; i < g_file_count; i++) {
        printf("  %2d) %s\n", i + 1, g_files[i]);
    }
    int idx = ask_int("Numero de archivo a ejecutar (0 = cancelar): ", 0);
    if (idx < 1 || idx > g_file_count) {
        printf("Cancelado.\n");
        return;
    }

    char path[512];
    snprintf(path, sizeof(path), "%s%s", cnf.gcode_dir, g_files[idx - 1]);
    printf("Ejecutando %s ...\n", path);
    app_refresh_display();

    bool ok = gcode_parser_process_file(path);
    sync_parser_to_stepper();
    printf("Archivo %s: %s\n", g_files[idx - 1], ok ? "OK" : "con errores");
    app_refresh_display();
}

static void action_wcs(void) {
    int active = gcode_get_active_wcs();
    char wname[24];
    gcode_wcs_format(active, wname, sizeof wname);
    printf("\n--- ORIGENES DE TRABAJO (G54-G59) ---\n");
    for (int cs = 54; cs <= 59; cs++) {
        float o[3];
        gcode_get_wcs(cs, o);
        printf(" %s G%d: X=%.3f Y=%.3f Z=%.3f\n", cs == active ? "*" : " ", cs,
               o[0], o[1], o[2]);
    }
    printf(" Origen activo: %s\n", wname);
    printf(" 1-6) Activar G54..G59\n");
    printf(" 7) Fijar origen de trabajo en la posicion actual\n");
    printf(" 8) Editar offset del origen activo (%s)\n", wname);
    printf(" 0) Volver\n");
    int opt = ask_int("Opcion: ", 0);
    if (opt >= 1 && opt <= 6) {
        char cmd[16];
        snprintf(cmd, sizeof(cmd), "G%d", 53 + opt);
        if (gcode_exec_line(cmd)) {
            sync_parser_to_stepper();
            gcode_wcs_format(gcode_get_active_wcs(), wname, sizeof wname);
            printf("Origen activo: %s\n", wname);
        }
    } else if (opt == 7) {
        gcode_set_origin_here();
        sync_parser_to_stepper();
        gcode_wcs_format(gcode_get_active_wcs(), wname, sizeof wname);
        printf("Origen de trabajo fijado en %s.\n", wname);
    } else if (opt == 8) {
        if (active < 54 || active > 59) {
            printf("Edicion de offset solo para G54..G59 (activo: %s).\n", wname);
            return;
        }
        float o[3];
        gcode_get_wcs(active, o);
        char buf[64];
        for (int a = 0; a < 3; a++) {
            char prompt[64];
            snprintf(prompt, sizeof(prompt), "Offset %s (Enter = %.3f): ", g_axis_names[a], o[a]);
            if (!read_line(prompt, buf, sizeof(buf))) return;
            if (buf[0] == '\0') continue;
            char* end = NULL;
            float v = strtof(buf, &end);
            if (end != buf) o[a] = v;
        }
        char cmd[128];
        snprintf(cmd, sizeof(cmd), "G10 L2 P%d X%.4f Y%.4f Z%.4f",
                 active - 53, o[0], o[1], o[2]);
        if (gcode_exec_line(cmd)) {
            sync_parser_to_stepper();
            printf("Offset %s actualizado.\n", wname);
        }
    }
    app_refresh_display();
}

static void action_limits(void) {
    printf("\n--- FINALES DE CARRERA ---\n");
    for (int a = 0; a < N_AXES_CONFIG; a++) {
        LimitConfig lc = limits_get_config(a);
        printf("  %s: min=%s (GPIO%d) max=%s (GPIO%d)\n",
               g_axis_names[a],
               limits_min_triggered(a) ? "TRIG" : "ok", lc.gpio_min,
               limits_max_triggered(a) ? "TRIG" : "ok", lc.gpio_max);
    }
}

static void config_edit_axis_value(const char* title, float* (*ptr_fn)(int)) {
    printf("\n--- %s ---\n", title);
    for (int a = 0; a < N_AXES_CONFIG; a++) {
        printf("  %s = %.3f\n", g_axis_names[a], *ptr_fn(a));
    }
    int a = ask_int("Eje (0=X, 1=Y, 2=Z): ", -1);
    if (a < 0 || a >= N_AXES_CONFIG) {
        printf("Eje invalido.\n");
        return;
    }
    float* field = ptr_fn(a);
    float v;
    char prompt[64];
    snprintf(prompt, sizeof(prompt), "Nuevo valor para %s (Enter = %.3f): ", g_axis_names[a], *field);
    if (ask_float(prompt, *field, &v)) {
        if (v > 0.0f) {
            *field = v;
            printf("%s actualizado a %.3f\n", g_axis_names[a], v);
            if (strcmp(title, "PASOS POR MM") == 0) {
                // Recalcular pasos internos manteniendo posicion en mm actual.
                CncPosition p = stepper_get_position();
                stepper_set_position(p.x, p.y, p.z);
            }
        }
    }
    app_refresh_display();
}

static void action_config(void) {
    bool back = false;
    while (!back && g_menu_running) {
        printf("\n--- CONFIGURACION ---\n");
        printf(" 1) Pasos/mm por eje\n");
        printf(" 2) Recorrido maximo por eje (mm)\n");
        printf(" 3) Feed por defecto (%.1f mm/min)\n", cnf.default_feed);
        printf(" 4) Feed override (actual %d%%)\n", stepper_get_feed_override());
        printf(" 5) Guardar configuracion en cnc.conf\n");
        printf(" 6) Puerto serial ncSender\n");
        printf(" 0) Volver\n");

        char buf[32];
        if (!read_line("Opcion: ", buf, sizeof(buf))) return;
        int opt = atoi(buf);
        switch (opt) {
            case 1:
                config_edit_axis_value("PASOS POR MM", axis_steps_ptr);
                break;
            case 2:
                config_edit_axis_value("RECORRIDO MAXIMO", axis_travel_ptr);
                break;
            case 3: {
                float v;
                if (ask_float("Nuevo feed por defecto (mm/min): ", cnf.default_feed, &v)) {
                    cnf.default_feed = v;
                    stepper_set_feed_rate(v);
                    printf("Feed por defecto: %.1f mm/min\n", v);
                }
                break;
            }
            case 4: {
                printf(" 1) 50%%  2) 100%%  3) 150%%  4) Otro\n");
                int p = ask_int("Opcion: ", 2);
                int pct = 100;
                if (p == 1) pct = 50;
                else if (p == 2) pct = 100;
                else if (p == 3) pct = 150;
                else if (p == 4) pct = ask_int("Porcentaje (10-200): ", 100);
                stepper_set_feed_override(pct);
                printf("Feed override: %d%%\n", stepper_get_feed_override());
                app_refresh_display();
                break;
            }
            case 5: {
                if (config_save("cnc.conf", &cnf))
                    printf("Configuracion guardada en cnc.conf\n");
                else
                    printf("No se pudo guardar cnc.conf\n");
                break;
            }
            case 6: {
                printf("Puerto serial actual: %s\n", cnf.serial_port[0] == '\0' ? "no configurado" : cnf.serial_port);
                printf(" 1) ttyAMA0 (RPi 3/4/5)\n");
                printf(" 2) ttyS0 (compatibilidad)\n");
                printf(" 3) Deshabilitar\n");
                printf(" 4) Ingresar puerto personalizado\n");
                printf(" 0) Volver\n");
                int s = ask_int("Opcion: ", 0);
                if (s == 1) snprintf(cnf.serial_port, sizeof(cnf.serial_port), "ttyAMA0");
                else if (s == 2) snprintf(cnf.serial_port, sizeof(cnf.serial_port), "ttyS0");
                else if (s == 3) snprintf(cnf.serial_port, sizeof(cnf.serial_port), "-1");
                else if (s == 4) {
                    char port[32];
                    printf("Ingrese nombre de puerto (ej. ttyAMA0): ");
                    if (read_line("", port, sizeof(port)) && port[0] != '\0') {
                        snprintf(cnf.serial_port, sizeof(cnf.serial_port), "%s", port);
                    }
                }
                printf("Puerto serial configurado: %s\n", cnf.serial_port);
                app_refresh_display();
                break;
            }
            case 0:
                back = true;
                break;
            default:
                printf("Opcion invalida.\n");
                break;
        }
    }
}

static void print_main_menu(void) {
    CncPosition p = stepper_get_position();
    printf("\n=============================================\n");
    printf(" CNC CONTROLLER %s\n", VERSION);
    printf("=============================================\n");
    printf(" X:%9.2f  Y:%9.2f  Z:%9.2f mm\n", p.x, p.y, p.z);
    printf(" Estado: %s | Feed override: %d%%\n",
           stepper_any_moving() ? "MOVING" : "IDLE", stepper_get_feed_override());
    printf("---------------------------------------------\n");
    printf(" 1) Estado / posicion (X, Y, Z)\n");
    printf(" 2) Home todos los ejes\n");
    printf(" 3) Home de un eje (X/Y/Z)\n");
    printf(" 4) Jog manual (mover un eje +/- mm)\n");
    printf(" 5) Fijar origen de trabajo (Set Origin)\n");
    printf(" 6) Ir al origen (X0 Y0 Z0)\n");
    printf(" 7) Listar / ejecutar archivo G-code (p=pausar, q=detener)\n");
    printf(" 8) Configuracion (pasos/mm, recorridos, feed, guardar cnc.conf)\n");
    printf(" 9) Finales de carrera\n");
    printf(" 10) Origenes de trabajo G54-G59 (activar / editar offsets)\n");
    printf(" 0) Salir (apagar motores)\n");
    printf("---------------------------------------------\n");
}

void menu_init(void) {
    g_menu_running = false;
    printf("Menu de consola inicializado. Directorio G-code: %s\n", cnf.gcode_dir);
}

void menu_run(void) {
    g_menu_running = true;
    char buf[32];

    // Initialize serial ncSender protocol if configured
    if (cnf.serial_port[0] != '\0' && strcmp(cnf.serial_port, "-1") != 0) {
        // Open serial port
        char port[64];
        snprintf(port, sizeof(port), "/dev/%s", cnf.serial_port);
        serial.open(port, 115200);
        // Send soft reset as first ncSender command
        serial.writeByte(0x18);
        usleep(50000);  // 50ms delay
    }

    while (g_menu_running) {
        // Check if serial port is available using available()
        if (serial.isOpen() && serial.available(10)) {
            // Read available serial data
            uint8_t sbuf[256];
            int n = serial.read(sbuf, sizeof(sbuf));
            if (n > 0) {
                // Parse ncSender commands and send responses
                // Handle common ncSender commands
                if (strncmp((char*)sbuf, "$G", 2) == 0) {
                    // Report G-code mode settings
                    char response[128];
                    snprintf(response, sizeof(response),
                        "$G=G21 G17 G40 G80 G90 M03 S0\n");
                    serial.write(reinterpret_cast<const uint8_t*>(response), strlen(response));
                } else if (strncmp((char*)sbuf, "$#", 2) == 0) {
                    // Report parameter values
                    char response[128];
                    snprintf(response, sizeof(response),
                        "$#=X Steps:%.1f Y Steps:%.1f Z Steps:%.1f\n",
                        cnf.x_steps_per_mm, cnf.y_steps_per_mm, cnf.z_steps_per_mm);
                    serial.write(reinterpret_cast<const uint8_t*>(response), strlen(response));
                } else if (strncmp((char*)sbuf, "$$", 2) == 0) {
                    // Report all settings
                    char response[256];
                    snprintf(response, sizeof(response),
                        "$$=G21 G17 G40 G80 G90 X:%.1f Y:%.1f Z:%.1f F:1000\n",
                        cnf.x_steps_per_mm, cnf.y_steps_per_mm, cnf.z_steps_per_mm);
                    serial.write(reinterpret_cast<const uint8_t*>(response), strlen(response));
                } else if (strncmp((char*)sbuf, "$N", 2) == 0) {
                    // Line number setting - extract and process
                    // int line_num = atoi((char*)sbuf + 2);
                }
            }
        }

        // Check stdin (original menu handling) using select
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(0, &fds);
        struct timeval timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = 10000;  // 10ms timeout
        int activity = select(1, &fds, NULL, NULL, &timeout);

        if (activity > 0) {
            if (!read_line("CNC> ", buf, sizeof(buf))) {
                printf("\nFin de entrada (EOF). Saliendo del menu.\n");
                g_menu_running = false;
                break;
            }
            if (buf[0] == '\0') continue;

            int opt = atoi(buf);
            switch (opt) {
                case 1: show_status(); beep_ok(); break;
                case 2: action_home_all(); beep_ok(); break;
                case 3: action_home_axis(); beep_ok(); break;
                case 4: action_jog(); beep_ok(); break;
                case 5: action_set_origin(); beep_ok(); break;
                case 6: action_goto_origin(); beep_ok(); break;
                case 7: action_run_file(); beep_ok(); break;
                case 8: action_config(); beep_ok(); break;
                case 9: action_limits(); beep_ok(); break;
                case 10: action_wcs(); beep_ok(); break;
                case 0: {
                    beep_exit();
                    printf("Saliendo. Apagando motores...\n");
                    gcode_parser_shutdown();
                    stepper_set_enable(false);
                    oled.clear();
                    oled.update();
                    g_menu_running = false;
                    break;
                }
                default:
                    beep_error();
                    printf("Opcion invalida. Elija 0-10.\n");
                    break;
            }
        }
    }
}

bool menu_is_running(void) {
    return g_menu_running;
}

void menu_set_running(bool running) {
    g_menu_running = running;
}

void menu_cleanup(void) {
    g_menu_running = false;
    free_file_list();
    printf("Menu cleanup\n");
}
