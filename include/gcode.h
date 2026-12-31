#ifndef _GCODE_H_
#define _GCODE_H_

#include <stdint.h>
#include <stdbool.h>
#include "config.h"

// Configuracion modal de estado actual del interprete (posicion de maquina)
typedef struct {
    float x;
    float y;
    float z;
    bool initialized;
    bool absolute;
    bool feed_valid;
    bool inches;
} GcodeParserState;

// Inicializa el interprete: salidas de husillo/refrigerante y estado modal.
void gcode_parser_init(void);

// Apaga husillo y refrigerante (usar al cerrar la aplicacion).
void gcode_parser_shutdown(void);

// Ejecuta un archivo G-code linea a linea (bloqueante).
// Respeta limites blandos y se detiene si un final de carrera se activa.
bool gcode_parser_process_file(const char* filename);

// Ejecuta una sola linea (MDI). Devuelve false si hubo error.
bool gcode_exec_line(const char* line);

// Fija la posicion de maquina actual (sin mover motores).
void gcode_parser_set_position(float x, float y, float z);

// Obtiene la posicion de maquina actual del interprete.
void gcode_parser_get_position(float* x, float* y, float* z);

// Recarga la posicion del interprete desde el stepper.
void gcode_sync_position(void);

// Coordenadas de trabajo (G5x + G92)
void gcode_set_origin_here(void);          // cero de trabajo = posicion actual
void gcode_set_origin_after_home(void);    // fija X/Y/Z en la posicion actual (Z=0 en el homing)
void gcode_get_wco(float out[3]);          // offset activo
void gcode_mpos_to_wpos(const float m[3], float w[3]);

// Estado modal actual
GcodeParserState gcode_parser_get_state(void);

// Reporta la posicion actual por consola (M114 / menu)
void gcode_parser_report_position(void);

// Reporte de estado estilo grblHAL: <Idle|MPos:...|FS:...>
void gcode_report_status(void);

// Progreso de ejecucion de archivo (para OLED y menu).
typedef struct {
    bool running;
    bool paused;
    char file[128];
    int line;
    int total_lines;
    double elapsed_s;
    double eta_s;       // tiempo restante estimado (s)
} GcodeProgress;
GcodeProgress gcode_parser_get_progress(void);

// Origenes de trabajo G54..G59 (cs = 54..59) y G54.1 P0..P20 (cs = 100+P).
void gcode_get_wcs(int cs, float out[3]);
int gcode_get_active_wcs(void);
// Formatea la cuenta activa como texto: "G54" o "G54.1 P3".
void gcode_wcs_format(int cs, char* out, int n);

// --- Interfaz serial/TCP GRBL (ncSender) ---
// Modo no interactivo: no pausa en M0/M1/M6 y usa los flags de hold/stop.
void gcode_set_serial_mode(bool enabled);
void gcode_request_hold(bool hold);
void gcode_request_stop(void);
void gcode_soft_reset(void);
// Alarma enclavada (final de carrera, estop o aborto en movimiento).
// Mientras esta activa se rechaza el movimiento hasta $H o $X.
bool gcode_in_alarm(void);
int gcode_alarm_code(void);
bool gcode_take_alarm_event(int* code);
void gcode_alarm_set(int code);
void gcode_clear_alarm(void);
// Resultado del ultimo G38.x (mm). Devuelve true una sola vez por palpado.
bool gcode_take_probe_result(float pos[3], bool* success);
// Formatea modos modales: "[GC:G0 G54 G17 G21 G90 G94 M5 M9 T0 F0 S0]"
void gcode_format_gc(char* out, int n);
// Formatea parametros $#: lineas [G54:...]...[PRB:...] con \r\n
void gcode_format_params(char* out, int n);
int gcode_get_tool(void);
// Estado de husillo/refrigerante para el reporte de estado.
void gcode_get_io(bool* spindle_on, bool* coolant_on, float* spindle_speed);
// $13=1: $# informa longitudes en pulgadas (como GRBL).
void gcode_set_report_inch(bool inch);

#endif // _GCODE_H_
