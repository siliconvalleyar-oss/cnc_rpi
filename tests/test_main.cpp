// Pruebas host-side del firmware (no requieren Raspberry Pi ni GPIO real).
// Ejecutar con: make test
#include "config.h"
#include "gcode.h"
#include "stepper.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

CncConfig cnf;

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        g_fails++; \
        printf("[FALLO] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

#define CHECK_NEAR(a, b, tol) CHECK(fabs((double)(a) - (double)(b)) <= (tol))

static void reset_all(void) {
    remove("wcs.conf");
    config_set_defaults(&cnf);
    cnf.soft_limits = true;
    cnf.arc_tolerance = 1.0f;   // arcos en un solo tramo para velocidad del test
    cnf.probe_pin = -1;
    stepper_set_position(0.0f, 0.0f, 0.0f);
    gcode_parser_init();
    gcode_parser_set_position(0.0f, 0.0f, 0.0f);
}

static void test_config(void) {
    CncConfig a, b;
    config_set_defaults(&a);
    CHECK_NEAR(a.x_steps_per_mm, X_STEPS_PER_MM, 1e-6);
    CHECK_NEAR(a.y_steps_per_mm, Y_STEPS_PER_MM, 1e-6);
    CHECK_NEAR(a.z_steps_per_mm, Z_STEPS_PER_MM, 1e-6);
    CHECK(a.soft_limits == true);
    CHECK(a.probe_pin == -1);

    a.x_max_travel = 123.5f;
    a.y_max_travel = 77.25f;
    a.z_max_travel = 44.5f;
    a.x_steps_per_mm = 160.0f;
    a.default_feed = 432.0f;
    a.x_home_dir = -1;
    a.z_home_dir = 1;
    a.x_min_active_low = 1;
    a.probe_timeout_ms = 1234;
    a.soft_limits = false;
    snprintf(a.gcode_dir, sizeof a.gcode_dir, "./otro/");

    CHECK(config_save("test_cnf.conf", &a));

    config_set_defaults(&b);
    CHECK(config_load("test_cnf.conf", &b));
    CHECK_NEAR(b.x_max_travel, 123.5, 1e-4);
    CHECK_NEAR(b.y_max_travel, 77.25, 1e-4);
    CHECK_NEAR(b.z_max_travel, 44.5, 1e-4);
    CHECK_NEAR(b.x_steps_per_mm, 160.0, 1e-4);
    CHECK_NEAR(b.default_feed, 432.0, 1e-4);
    CHECK(b.x_home_dir == -1);
    CHECK(b.z_home_dir == 1);
    CHECK(b.x_min_active_low == 1);
    CHECK(b.probe_timeout_ms == 1234);
    CHECK(b.soft_limits == false);
    CHECK(strcmp(b.gcode_dir, "./otro/") == 0);

    // Alias x_travel/y_travel/z_travel y saneamiento de valores invalidos.
    FILE* f = fopen("test_alias.conf", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("x_travel = 150\ny_travel = 160\nz_travel = 170\n"
              "x_steps_per_mm = 0\ny_steps_per_mm = -1\nz_steps_per_mm = 0\n", f);
        fclose(f);
    }
    config_set_defaults(&b);
    CHECK(config_load("test_alias.conf", &b));
    CHECK_NEAR(b.x_max_travel, 150.0, 1e-4);
    CHECK_NEAR(b.y_max_travel, 160.0, 1e-4);
    CHECK_NEAR(b.z_max_travel, 170.0, 1e-4);
    CHECK_NEAR(b.x_steps_per_mm, X_STEPS_PER_MM, 1e-6);
    CHECK_NEAR(b.y_steps_per_mm, Y_STEPS_PER_MM, 1e-6);
    CHECK_NEAR(b.z_steps_per_mm, Z_STEPS_PER_MM, 1e-6);

    // Recorridos <= 0 se sanean a los valores por defecto.
    f = fopen("test_invalid.conf", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("x_max_travel = 0\ny_max_travel = -5\nz_max_travel = 0\n", f);
        fclose(f);
    }
    config_set_defaults(&b);
    CHECK(config_load("test_invalid.conf", &b));
    CHECK_NEAR(b.x_max_travel, X_MAX_TRAVEL, 1e-4);
    CHECK_NEAR(b.y_max_travel, Y_MAX_TRAVEL, 1e-4);
    CHECK_NEAR(b.z_max_travel, Z_MAX_TRAVEL, 1e-4);

    // Aceleracion y velocidad de arranque: round-trip y validacion.
    config_set_defaults(&a);
    a.start_speed = 45.0f;
    a.x_accel = 150.0f;
    a.y_accel = 200.0f;
    a.z_accel = 250.0f;
    CHECK(config_save("test_accel.conf", &a));
    config_set_defaults(&b);
    CHECK(config_load("test_accel.conf", &b));
    CHECK_NEAR(b.start_speed, 45.0, 1e-4);
    CHECK_NEAR(b.x_accel, 150.0, 1e-4);
    CHECK_NEAR(b.y_accel, 200.0, 1e-4);
    CHECK_NEAR(b.z_accel, 250.0, 1e-4);
    remove("test_accel.conf");

    // Validacion de configuracion: defaults validos; pines invalidos o repetidos no.
    config_set_defaults(&a);
    CHECK(config_validate(&a) == true);
    a.probe_pin = 99;
    CHECK(config_validate(&a) == false);
    config_set_defaults(&a);
    a.coolant_pin = a.spindle_pin;
    CHECK(config_validate(&a) == false);
    config_set_defaults(&a);
    a.estop_pin = 18;
    a.probe_pin = 18;
    CHECK(config_validate(&a) == false);
    config_set_defaults(&a);
    a.x_accel = 0.0f;
    CHECK(config_validate(&a) == false);

    CHECK(config_load("no_existe.conf", &b) == false);
    remove("test_cnf.conf");
    remove("test_alias.conf");
    remove("test_invalid.conf");
}

static void test_parser_modal(void) {
    reset_all();
    GcodeParserState s = gcode_parser_get_state();
    CHECK(s.absolute == true);
    CHECK(s.inches == false);

    CHECK(gcode_exec_line("G20"));
    CHECK(gcode_parser_get_state().inches == true);
    CHECK(gcode_exec_line("G21"));
    CHECK(gcode_parser_get_state().inches == false);

    CHECK(gcode_exec_line("G91"));
    CHECK(gcode_parser_get_state().absolute == false);
    CHECK(gcode_exec_line("G90"));
    CHECK(gcode_parser_get_state().absolute == true);

    // Linea vacia / solo comentario no es error.
    CHECK(gcode_exec_line("   "));
    CHECK(gcode_exec_line("(comentario) ; otro comentario"));
}

static void test_parser_wcs(void) {
    reset_all();
    float o[3], m[3], w[3];

    CHECK(gcode_exec_line("G10 L2 P1 X10 Y20 Z30"));
    gcode_get_wco(o);
    CHECK_NEAR(o[0], 10.0, 1e-4);
    CHECK_NEAR(o[1], 20.0, 1e-4);
    CHECK_NEAR(o[2], 30.0, 1e-4);

    m[0] = 15.0f; m[1] = 25.0f; m[2] = 35.0f;
    gcode_mpos_to_wpos(m, w);
    CHECK_NEAR(w[0], 5.0, 1e-4);
    CHECK_NEAR(w[1], 5.0, 1e-4);
    CHECK_NEAR(w[2], 5.0, 1e-4);

    // G55 con su propio offset.
    CHECK(gcode_exec_line("G10 L2 P2 X-5"));
    CHECK(gcode_exec_line("G55"));
    gcode_get_wco(o);
    CHECK_NEAR(o[0], -5.0, 1e-4);
    CHECK_NEAR(o[1], 0.0, 1e-4);

    CHECK(gcode_exec_line("G54"));
    gcode_get_wco(o);
    CHECK_NEAR(o[0], 10.0, 1e-4);

    // G59 usa el offset P6.
    CHECK(gcode_exec_line("G10 L2 P6 Y7"));
    CHECK(gcode_exec_line("G59"));
    gcode_get_wco(o);
    CHECK_NEAR(o[1], 7.0, 1e-4);

    // G10 L20 fija el offset para que la posicion actual lea el valor dado.
    reset_all();
    gcode_parser_set_position(100.0f, 50.0f, 10.0f);
    CHECK(gcode_exec_line("G10 L20 P3 X1 Y2 Z3"));
    CHECK(gcode_exec_line("G56"));
    gcode_get_wco(o);
    CHECK_NEAR(o[0], 99.0, 1e-4);
    CHECK_NEAR(o[1], 48.0, 1e-4);
    CHECK_NEAR(o[2], 7.0, 1e-4);

    // G92 fija el cero de trabajo; G92.1 lo cancela.
    reset_all();
    gcode_parser_set_position(10.0f, 20.0f, 30.0f);
    CHECK(gcode_exec_line("G92 X0 Y0 Z0"));
    gcode_get_wco(o);
    CHECK_NEAR(o[0], 10.0, 1e-4);
    CHECK_NEAR(o[1], 20.0, 1e-4);
    CHECK_NEAR(o[2], 30.0, 1e-4);
    CHECK(gcode_exec_line("G92.1"));
    gcode_get_wco(o);
    CHECK_NEAR(o[0], 0.0, 1e-4);
    CHECK_NEAR(o[1], 0.0, 1e-4);
    CHECK_NEAR(o[2], 0.0, 1e-4);

    // G43.1 / G49: offset de longitud de herramienta.
    CHECK(gcode_exec_line("G43.1 Z-12.5"));
    gcode_get_wco(o);
    CHECK_NEAR(o[2], -12.5, 1e-4);
    CHECK(gcode_exec_line("G49"));
    gcode_get_wco(o);
    CHECK_NEAR(o[2], 0.0, 1e-4);

    // Unidades en G10 (G20 = pulgadas).
    reset_all();
    CHECK(gcode_exec_line("G20"));
    CHECK(gcode_exec_line("G10 L2 P4 X1"));
    CHECK(gcode_exec_line("G57"));
    gcode_get_wco(o);
    CHECK_NEAR(o[0], 25.4, 1e-3);
}

static void test_parser_errors(void) {
    reset_all();
    CHECK(gcode_exec_line("G93") == false);
    CHECK(gcode_exec_line("G28.1") == false);
    CHECK(gcode_exec_line("G43") == false);
    CHECK(gcode_exec_line("G38.2 Z-1") == false);   // sonda deshabilitada
    CHECK(gcode_exec_line("G999") == false);
    CHECK(gcode_exec_line("G92") == false);         // sin ejes

    // Limites blandos: rechaza antes de mover.
    reset_all();
    CHECK(gcode_exec_line("G0 Z300") == false);
    CHECK(gcode_exec_line("G0 X-1") == false);
    float x, y, z;
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 0.0, 1e-4);
    CHECK_NEAR(z, 0.0, 1e-4);

    CHECK(gcode_exec_line("G91"));
    CHECK(gcode_exec_line("G0 X-0.1") == false);
    CHECK(gcode_exec_line("G90"));
}

static void test_parser_arcs(void) {
    reset_all();   // arc_tolerance = 1.0 -> un solo tramo

    CHECK(gcode_exec_line("G2 X5 Y0") == false);          // sin I/J/K/R
    CHECK(gcode_exec_line("G2 X5 Y5 R1") == false);       // radio imposible
    CHECK(gcode_exec_line("G2 X0 Y0 I0 J0") == false);    // radio cero

    // Semicirculo valido: centro (1,0), radio 1, fin (2,0).
    CHECK(gcode_exec_line("G2 X2 Y0 I1 J0 F6000"));
    float x, y, z;
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 2.0, 0.02);
    CHECK_NEAR(y, 0.0, 0.02);
    CHECK_NEAR(z, 0.0, 0.02);

    // G90.1: centro I/J absoluto en el sistema de trabajo (con offset G54).
    reset_all();
    CHECK(gcode_exec_line("G10 L2 P1 X10"));
    stepper_set_position(10.0f, 0.0f, 0.0f);
    gcode_parser_set_position(10.0f, 0.0f, 0.0f);
    CHECK(gcode_exec_line("G90.1"));
    CHECK(gcode_exec_line("G2 X2 Y0 I1 J0 F6000"));
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 12.0, 0.02);
    CHECK_NEAR(y, 0.0, 0.02);
    // G91.1 vuelve a centro incremental: centro = inicio + (I,J).
    CHECK(gcode_exec_line("G91.1"));
    CHECK(gcode_exec_line("G2 X2 Y2 I0 J1 F6000"));
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 12.0, 0.02);
    CHECK_NEAR(y, 2.0, 0.02);
}

static void test_parser_canned(void) {
    reset_all();
    CHECK(gcode_exec_line("G81 X1 Y1") == false);   // faltan R/Z

    // G54 con Z=10: G81 con R1 Z-1 -> maquina R=11, Z=9.
    // Z inicial en maquina 20 (WPos 10) para verificar retraccion G98.
    CHECK(gcode_exec_line("G10 L2 P1 Z10"));
    stepper_set_position(0.0f, 0.0f, 20.0f);
    gcode_parser_set_position(0.0f, 0.0f, 20.0f);
    CHECK(gcode_exec_line("G81 X2 Y2 Z-1 R1 F6000"));
    float x, y, z;
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 2.0, 0.02);
    CHECK_NEAR(y, 2.0, 0.02);
    CHECK_NEAR(z, 20.0, 0.02);   // retracta a la Z anterior (G98)
}

static void test_probe(void) {
    reset_all();
    cnf.probe_pin = 18;
    cnf.probe_active_low = true;
    cnf.probe_timeout_ms = 5000;
    stepper_probe_sim_enable(true);

    // Contacto despues de 5 pasos: G38.2 corta y devuelve OK.
    stepper_probe_sim_set_trigger_after_steps(5);
    stepper_set_position(0.0f, 0.0f, 20.0f);
    gcode_parser_set_position(0.0f, 0.0f, 20.0f);
    CHECK(gcode_exec_line("G38.2 Z19 F6000"));
    float x, y, z;
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(z, 20.0 - 5.0 / 400.0, 0.01);

    // Resultado detallado: eje, pasos y posicion registrados.
    stepper_set_position(0.0f, 0.0f, 20.0f);
    gcode_parser_set_position(0.0f, 0.0f, 20.0f);
    stepper_probe_sim_set_trigger_after_steps(10);
    ProbeResult pr = stepper_probe_move_result(0.0f, 0.0f, -1.0f, 6000.0f, true);
    CHECK(pr.status == 1);
    CHECK(pr.axis == 2);
    CHECK(pr.steps[2] == 20L * 400L - 10L);
    CHECK_NEAR(pr.pos[2], 20.0 - 10.0 / 400.0, 0.01);

    // G38.2 sin contacto = error; G38.3 sin contacto = OK.
    stepper_probe_sim_set_trigger_after_steps(-1);
    stepper_set_position(0.0f, 0.0f, 20.0f);
    gcode_parser_set_position(0.0f, 0.0f, 20.0f);
    CHECK(gcode_exec_line("G38.2 Z19 F6000") == false);
    stepper_set_position(0.0f, 0.0f, 20.0f);
    gcode_parser_set_position(0.0f, 0.0f, 20.0f);
    CHECK(gcode_exec_line("G38.3 Z19 F6000") == true);

    // Timeout: movimiento largo con timeout corto.
    cnf.probe_timeout_ms = 50;
    stepper_set_position(0.0f, 0.0f, 20.0f);
    gcode_parser_set_position(0.0f, 0.0f, 20.0f);
    CHECK(gcode_exec_line("G38.2 Z10 F100") == false);
    stepper_set_position(0.0f, 0.0f, 20.0f);
    gcode_parser_set_position(0.0f, 0.0f, 20.0f);
    CHECK(gcode_exec_line("G38.3 Z10 F100") == false);
    pr = stepper_probe_move_result(0.0f, 0.0f, -10.0f, 100.0f, true);
    CHECK(pr.status == -2);

    // Sonda activa antes de mover = error.
    cnf.probe_timeout_ms = 5000;
    stepper_probe_sim_set_trigger_after_steps(0);
    stepper_set_position(0.0f, 0.0f, 20.0f);
    gcode_parser_set_position(0.0f, 0.0f, 20.0f);
    CHECK(gcode_exec_line("G38.2 Z19 F6000") == false);

    // Limite de recorrido de maquina.
    stepper_probe_sim_set_trigger_after_steps(-1);
    CHECK(gcode_exec_line("G38.2 Z-1 F6000") == false);

    stepper_probe_sim_enable(false);
    reset_all();
}

static void test_new_features(void) {
    // M61: selecciona herramienta sin pausa (no bloquea esperando Enter).
    reset_all();
    CHECK(gcode_exec_line("T2"));
    CHECK(gcode_exec_line("M61"));

    // G54.1 P<n>: cuenta de trabajo parametrica y formato.
    CHECK(gcode_exec_line("G54.1 P3"));
    CHECK(gcode_get_active_wcs() == 103);
    char name[24];
    gcode_wcs_format(gcode_get_active_wcs(), name, sizeof name);
    CHECK(strcmp(name, "G54.1 P3") == 0);
    CHECK(gcode_exec_line("G54.1 P21") == false);
    CHECK(gcode_exec_line("G54"));
    CHECK(gcode_get_active_wcs() == 54);
    gcode_wcs_format(54, name, sizeof name);
    CHECK(strcmp(name, "G54") == 0);

    // M98/M99 fuera de archivo: error claro.
    CHECK(gcode_exec_line("M98 P100") == false);
    CHECK(gcode_exec_line("M99") == false);

    // M98/M99 con subrutina O100 en el mismo archivo (L3 -> 3 mm en X).
    reset_all();
    FILE* f = fopen("sub.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\nG90\nG54\nO100 SUB\nG91\nG0 X1\nG90\nM99\nO100 ENDSUB\n"
              "M98 P100 L3\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("sub.nc") == true);
    float x = 0, y = 0, z = 0;
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 3.0, 0.05);

    // M98 P<n> llama a archivo <n>.nc en el mismo directorio.
    reset_all();
    f = fopen("200.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G91\nG0 Y2\nG90\nM99\n", f);
        fclose(f);
    }
    f = fopen("main.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\nG90\nG54\nM98 P200 L2\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("main.nc") == true);
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(y, 4.0, 0.05);

    // Subprograma inexistente: error.
    reset_all();
    f = fopen("badsub.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\nM98 P999\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("badsub.nc") == false);

    // M99 en nivel principal: error.
    reset_all();
    f = fopen("m99.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\nM99\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("m99.nc") == false);

    // Limite de 79 caracteres por linea (GRBL).
    reset_all();
    f = fopen("long.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\n;1234567890123456789012345678901234567890123456789012345678901234567890123456789\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("long.nc") == false);

    remove("sub.nc");
    remove("200.nc");
    remove("main.nc");
    remove("badsub.nc");
    remove("m99.nc");
    remove("long.nc");
    reset_all();
}

static void test_vars_flow(void) {
    // Variables # y expresiones en MDI.
    reset_all();
    CHECK(gcode_exec_line("#1 = 10"));
    CHECK(gcode_exec_line("#2 = [#1 * 2 + 5]"));
    CHECK(gcode_exec_line("#3 = [#2 / 5]"));
    CHECK(gcode_exec_line("#4 = [#1 - 12]"));
    CHECK(gcode_exec_line("G91"));
    CHECK(gcode_exec_line("G0 X#2"));
    CHECK(gcode_exec_line("G90"));
    float x = 0, y = 0, z = 0;
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 25.0, 0.05);
    CHECK(gcode_exec_line("G0 X[#3 + #4]"));
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 3.0, 0.05);
    CHECK(gcode_exec_line("#0 = 1") == false);
    CHECK(gcode_exec_line("#5 =") == false);
    CHECK(gcode_exec_line("#6 = [1 / 0]") == false);
    CHECK(gcode_exec_line("#7 = [#1 LT 20]"));
    CHECK(gcode_exec_line("G0 X#7"));
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 1.0, 0.05);

    // IF verdadero ejecuta la rama IF.
    reset_all();
    FILE* f = fopen("if1.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\nG90\nG54\n#1 = 1\nO100 IF [#1 EQ 1]\n"
              "G91\nG0 X5\nG90\nO100 ELSE\nG91\nG0 X9\nG90\nO100 ENDIF\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("if1.nc") == true);
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 5.0, 0.05);

    // IF falso con ELSE ejecuta la rama ELSE (con IF anidado).
    reset_all();
    f = fopen("if2.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\nG90\nG54\n#1 = 0\nO100 IF [#1]\nO101 IF [1]\n"
              "G0 X9\nO101 ENDIF\nO100 ELSE\nG91\nG0 X2\nG90\nO100 ENDIF\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("if2.nc") == true);
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 2.0, 0.05);

    // IF sin ELSE y falso no ejecuta el cuerpo.
    reset_all();
    f = fopen("if3.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\nG54\n#1 = 0\nO1 IF [#1]\nG0 X9\nO1 ENDIF\nG0 X1\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("if3.nc") == true);
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(x, 1.0, 0.05);

    // ENDIF sin IF e IF sin ENDIF: error.
    reset_all();
    f = fopen("ifbad.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\nO1 ENDIF\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("ifbad.nc") == false);

    reset_all();
    f = fopen("ifbad2.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\nO1 IF [1]\nG0 X1\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("ifbad2.nc") == false);

    remove("if1.nc");
    remove("if2.nc");
    remove("if3.nc");
    remove("ifbad.nc");
    remove("ifbad2.nc");
    reset_all();
}

static void test_origin_after_home(void) {
    reset_all();
    // Homing con Z hacia MAX: el cero de trabajo Z queda arriba.
    stepper_set_position(0.0f, 0.0f, cnf.z_max_travel);
    gcode_sync_position();
    gcode_set_origin_after_home();
    float m[3] = { 0.0f, 0.0f, cnf.z_max_travel };
    float w[3];
    gcode_mpos_to_wpos(m, w);
    CHECK_NEAR(w[0], 0.0, 1e-4);
    CHECK_NEAR(w[1], 0.0, 1e-4);
    CHECK_NEAR(w[2], 0.0, 1e-4);

    // G1 Z-1.5 baja 1.5 mm desde el tope y G0 Z0 vuelve al tope.
    CHECK(gcode_exec_line("G90"));
    CHECK(gcode_exec_line("G1 Z-1.5 F600"));
    float x, y, z;
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(z, cnf.z_max_travel - 1.5, 0.05);
    CHECK(gcode_exec_line("G0 Z0"));
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(z, cnf.z_max_travel, 0.05);

    // G0 Z5 (retraccion positiva) con Z=0 arriba se limita al tope, sin error.
    CHECK(gcode_exec_line("G0 Z5"));
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(z, cnf.z_max_travel, 0.05);
    CHECK(gcode_exec_line("G1 Z-2.0 F600"));
    gcode_parser_get_position(&x, &y, &z);
    CHECK_NEAR(z, cnf.z_max_travel - 2.0, 0.05);
    reset_all();
}

static void test_process_file(void) {
    reset_all();
    FILE* f = fopen("ok.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("; archivo de prueba\nG21\nG90\nG0 Z0\nM2\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("ok.nc") == true);

    // Progreso: al terminar ya no corre, conserva archivo y total de lineas.
    GcodeProgress pr = gcode_parser_get_progress();
    CHECK(pr.running == false);
    CHECK(pr.paused == false);
    CHECK(pr.total_lines == 5);
    CHECK(strstr(pr.file, "ok.nc") != NULL);

    f = fopen("malo.nc", "w");
    CHECK(f != NULL);
    if (f) {
        fputs("G21\nG0 Z300\n", f);
        fclose(f);
    }
    CHECK(gcode_parser_process_file("malo.nc") == false);

    CHECK(gcode_parser_process_file("no_existe.nc") == false);

    // Paro de emergencia simulado: detiene el movimiento sin avanzar.
    reset_all();
    stepper_estop_sim_set(true);
    CHECK(stepper_move_linear_mm(1.0f, 0.0f, 0.0f, 600.0f) == false);
    CncPosition p = stepper_get_position();
    CHECK_NEAR(p.x, 0.0, 1e-6);
    stepper_estop_sim_set(false);
    CHECK(stepper_move_linear_mm(1.0f, 0.0f, 0.0f, 600.0f) == true);
    p = stepper_get_position();
    CHECK_NEAR(p.x, 1.0, 0.01);

    remove("ok.nc");
    remove("malo.nc");
}

int main(void) {
    char dir[] = "/tmp/cnc_tests_XXXXXX";
    if (!mkdtemp(dir)) {
        printf("No se pudo crear directorio temporal\n");
        return 1;
    }
    if (chdir(dir) != 0) {
        printf("No se pudo entrar a %s\n", dir);
        return 1;
    }

    printf("== Pruebas host-side CNC ==\n");
    test_config();
    test_parser_modal();
    test_parser_wcs();
    test_parser_errors();
    test_parser_arcs();
    test_parser_canned();
    test_probe();
    test_new_features();
    test_vars_flow();
    test_origin_after_home();
    test_process_file();

    remove("wcs.conf");
    chdir("/");
    rmdir(dir);

    printf("Chequeos: %d | Fallos: %d\n", g_checks, g_fails);
    if (g_fails == 0) printf("TEST OK\n");
    return g_fails == 0 ? 0 : 1;
}
