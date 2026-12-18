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
void gcode_set_origin_after_home(void);    // fija X/Y en la posicion actual; Z queda en maquina
void gcode_get_wco(float out[3]);          // offset activo
void gcode_mpos_to_wpos(const float m[3], float w[3]);

// Estado modal actual
GcodeParserState gcode_parser_get_state(void);

// Reporta la posicion actual por consola (M114 / menu)
void gcode_parser_report_position(void);

#endif // _GCODE_H_
