#ifndef _MENU_H_
#define _MENU_H_

#include <stdint.h>
#include <stdbool.h>
#include "st7920display.hpp"
#include "stepper.h"
#include "cnc_limits.h"
#include "gcode.h"

// Inicializa el sistema de menu de consola.
void menu_init(void);

// Ejecuta el bucle del menu de consola hasta que el usuario elija Salir.
void menu_run(void);

// Consulta / cambia el estado de ejecucion del menu.
bool menu_is_running(void);
void menu_set_running(bool running);

// Limpieza (deja el menu detenido).
void menu_cleanup(void);

// Refresca el display con la posicion X/Y/Z (definido en main.cpp).
void app_refresh_display(void);

#endif // _MENU_H_
