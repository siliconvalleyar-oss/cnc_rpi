#ifndef _GRBL_SERVER_H_
#define _GRBL_SERVER_H_

#include <stdbool.h>

// Servidor GRBL 1.1 compatible con ncSender.
// Atiende por TCP (cnf.tcp_port, por defecto 2323) y por el puerto serie
// configurado (cnf.serial_port, por ejemplo ttyAMA0).
// Comandos: soft reset 0x18, ? y 0x87 (status), !, ~, jog cancel 0x85,
// feed override 0x90..0x94, $G, $#, $I, $$, $H, $J=, $X, $N, $13,
// y lineas G-code con respuesta "ok" / "error:N".
void grbl_server_start(void);
void grbl_server_stop(void);
bool grbl_server_running(void);

#endif // _GRBL_SERVER_H_
