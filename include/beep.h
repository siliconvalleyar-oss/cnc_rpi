#ifndef _BEEP_H_
#define _BEEP_H_

#include <stdbool.h>

// Beep/buzzer para avisos del menu (GPIO configurable, por defecto GPIO0).
void beep_init(void);
void beep_tone(int ms);      // tono generico en ms
void beep_ok(void);          // confirmacion (corto)
void beep_error(void);       // error (dos tonos cortos)
void beep_exit(void);        // salida (tono largo)
void beep_startup(void);     // melodia de arranque

#endif // _BEEP_H_
