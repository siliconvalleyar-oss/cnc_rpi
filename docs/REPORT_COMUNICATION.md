# Informe: comunicacion con ncSender (Ethernet y serial)

Fecha: 2026-12-21
Proyecto: `cnc_controller_rpi`
Referencia comparada: `/mnt/disk/src/raspberry_src/pick_and_place`

## 1. Resumen

ncSender se conecta al controlador por dos medios:

- Ethernet: TCP al puerto 2323 (servidor GRBL).
- Serial: UART a 115200 baudios (8N1) en `/dev/ttyS0` o `/dev/ttyAMA0`.

El codigo de comunicacion de nuestro proyecto es casi una copia exacta del de
`pick_and_place`:

- `src/grbl_server.cpp`: servidor TCP y lector serial. Nuestro archivo es igual
  al de referencia, mas 3 comandos `$` extra.
- `src/serial_comm.cpp`: cliente serial de pruebas. Igual al de referencia con
  un cambio menor en `open()`.
- `include/serial_comm.h` y `include/grbl_server.h`: identicos.
- `include/config.h`: identico mas las macros de LCD/display.

El problema no esta en el servidor GRBL. Esta en la integracion:

1. El proyecto no compila ahora (cambios sin commitear en `src/main.cpp` y
   `src/pcf8574.cpp`).
2. `src/main.cpp` no inicializa el LCD y tiene errores de compilacion, aunque
   ya llama a `grbl_server_start()`.
3. `SerialComm` no se usa en ninguna parte del proyecto.
4. La configuracion serial del repo apunta a `ttyS0`, la referencia usa
   `ttyAMA0`. Hay que confirmar cual existe en la Raspberry.
5. Faltan detalles del protocolo para ncSender: saludo al conectar, formato de
   reporte coherente, `$I` coherente con el saludo.

Tambien existe `docs/NCSENDER.md` (copia exacta de la referencia). Describe el
protocolo, pero hay partes que no coinciden con el codigo real (seccion 6).

## 2. Comparacion de archivos

| Archivo | Referencia | Nuestro proyecto | Diferencia |
|---|---|---|---|
| `src/grbl_server.cpp` | 639 lineas | 656 lineas | Agrega `#include <strings.h>`, `$13` consulta, `$pinstate`, `$#=_tool_offset` |
| `include/grbl_server.h` | 16 lineas | 16 lineas | Ninguna |
| `src/serial_comm.cpp` | 472 lineas | 472 lineas | `open()` sin `O_NDELAY` |
| `include/serial_comm.h` | 117 lineas | 117 lineas | Ninguna |
| `src/config.cpp` | - | - | Identico |
| `include/config.h` | - | - | Agrega `LCD_I2C_ADDR`, `DISPLAY_TYPE`, `LCD_ROWS`, `LCD_COLS` |
| `cnc.conf` | `serial_port = ttyAMA0` | `serial_port = ttyS0` | Valor distinto |
| `src/main.cpp` | 378 lineas, completo | 258 lineas, roto | Ver seccion 3 |
| `Makefile` | - | - | Igual; compila todos los `src/*.cpp` (incluye `grbl_server.cpp` y `serial_comm.cpp`) |

## 3. Estado actual de `src/main.cpp`

Version actual del archivo (sin commitear: `git status` muestra `M src/main.cpp`):

- Carga configuracion: `config_set_defaults(&cnf)` (linea 198), `config_load`
  (linea 206), y acepta `--conf`, `--no-home`, `--version`, `--help`.
- Bloquea doble instancia con `/tmp/cnc_app.lock` (`flock`).
- Inicializa GPIO, stepper, beep, limites y parser G-code.
- Inicia el servidor GRBL: `grbl_server_start()` (linea 237).
- Inicia el menu de consola: `menu_init()` (linea 241) y `menu_run()` (linea
  246).
- Al salir llama `grbl_server_stop()` (linea 249).

Pero el archivo **no compila** y le faltan piezas:

1. Faltan includes: `stepper.h`, `cnc_limits.h`, `gcode.h`, `beep.h`, `menu.h`,
   `pthread.h`, `<fcntl.h>`, `<sys/file.h>`, `<unistd.h>`, `<cstdlib>`.
   Resultado: `SYS_IDLE`, `CncPosition`, `stepper_init`, `beep_init`,
   `limits_init`, `gcode_parser_init`, `menu_is_running` y otros no estan
   declarados.
2. `CncConfig cnf` no esta definido en ningun archivo. Solo hay `extern
   CncConfig cnf;` en `include/config.h`, `src/menu.cpp` y `src/main.cpp`.
   Falta una definicion (en la referencia es `CncConfig cnf;` en `main.cpp`).
   Sin ella el enlazado falla.
3. `app_auto_home_start()` usa la variable `ok` sin declararla. Tampoco llama
   `limits_home_all()`. La variable no existe.
4. `app_display_thread_start()`, `app_display_thread_stop()` y
   `app_refresh_display()` estan declaradas o llamadas, pero no definidas.
5. El LCD no se inicializa. El comentario dice "el display se inicializa dentro
   de main() con try/catch", pero ese codigo no existe. `app_refresh_display()`
   no existe. El display queda apagado.
6. `handle_signal()` llama `pthread_cancel()` y `exit(0)` sin las cabeceras.

En la version anterior (commit `945d792`) `main.cpp` si compilaba, pero no
llamaba a `grbl_server_start()`: el servidor GRBL nunca arrancaba. Al agregar
la llamada se rompio el archivo.

Ademas `src/pcf8574.cpp` tambien falla al compilar ahora
(`i2cWriteByte_impl` y `i2cWriteByte` no declarados). `make` se detiene ahi.
No es parte de la comunicacion, pero impide construir el binario.

## 4. Que hace ya el servidor GRBL (`src/grbl_server.cpp`)

Implementa un controlador estilo GRBL 1.1h por dos transportes, con la misma
cola de comandos y el mismo hilo ejecutor (`exec_loop`, linea 467):

### Ethernet (TCP)

- `tcp_server_loop()` (linea 518) crea un socket TCP en `0.0.0.0` puerto
  `cnf.tcp_port` (`INADDR_ANY`, linea 529).
- `cnf.tcp_port` por defecto es 2323 (`src/config.cpp:72`). Con `-1` se
  deshabilita (`grbl_server_start`, linea 607).
- Acepta clientes, activa `TCP_NODELAY` y lanza un hilo lector por conexion.
- Imprime `GRBL TCP: escuchando en puerto 2323` y `GRBL TCP: cliente conectado <IP>`.

### Serial

- `open_serial_raw()` (linea 571) abre `/dev/<serial_port>` en modo raw,
  `O_NONBLOCK`, 115200 8N1, sin control de flujo (CRTSCTS apagado).
- Si `cnf.serial_port` esta vacio o es `"-1"`, no abre el puerto.
- Imprime `GRBL serie: usando /dev/ttyS0 a 115200`.

### Protocolo

- Saludo: `Grbl 1.1h ['$' for help]` (linea 33).
- Envia el saludo **solo** cuando llega `0x18` (soft reset) desde el cliente
  (linea 488). No lo envia al accept().
- Comandos `$` implementados (linea 244):
  `$I`, `$G`, `$#`, `$$`, `$X`, `$H` / `$H=X|Y|Z`, `$J=...`, `$13=n`, `$13`,
  `$pinstate`, `$#=_tool_offset`, `$N`, `$L`, `$` / `$ `.
- Escritura de ajustes `$n=valor`: responde `ok` sin guardar el valor.
- Comandos en tiempo real (linea 374): `0x18` reset, `?` estado, `!` hold,
  `~` reanudar, `0x85` cancelar jog, `0x90`..`0x94` override de feed.
- Lineas G-code: `gcode_exec_line()`; respuesta `ok` o `error:20`.
- Reporte de estado (linea 121):
  `<Idle|MPos:0.000,0.000,0.000|FS:0,0|WCO:0.000,0.000,0.000|Ov:100,100,100>`
  Estados posibles: `Idle`, `Home`, `Alarm`, `Hold`, `Jog`, `Run`.

### Extra de nuestro proyecto

- `$13` sin `=`: devuelve el valor actual en pulgadas/mm.
- `$pinstate`: responde `ok`.
- `$#=_tool_offset`: devuelve `[PARAM:_TOOL_OFFSET=0]`.

Estos extras son compatibles y no rompen ncSender.

## 5. Que falta para que ncSender funcione

### 5.1 Bloqueantes (sin esto no hay comunicacion)

1. **Arreglar el build**: `src/main.cpp` (includes, definicion de `cnf`,
   `ok` sin declarar, funciones de display, `#include <pthread.h>` etc.) y
   `src/pcf8574.cpp`. Hasta que `make` termine, no hay binario nuevo para
   probar. El binario `bin/App` puede ser viejo.
2. **Saludo al conectar (TCP)**: el servidor de referencia en Python
   (`ethernet_python/grbl_tcp_server6.py:55`) envia `Grbl 1.1h ['$' for help]`
   inmediatamente despues del `accept()`. Nuestro servidor C++ espera el
   `0x18`. ncSender primero envia `0x18` y luego lee el saludo, segun
   `docs/NCSENDER.md` seccion 11.3. Puede funcionar igual, pero para maxima
   compatibilidad conviene enviar el saludo al conectar y reenviarlo tras
   `0x18`. Cambio sugerido en `tcp_server_loop()`:
   ```cpp
   auto conn = std::make_shared<Conn>(cfd, true);
   conn->send(kGreeting);
   std::thread(connection_reader, conn).detach();
   ```
   Igual para el serial tras abrir el puerto.
3. **Definir `CncConfig cnf;`** en un solo archivo (por ejemplo `src/main.cpp`
   o `src/config.cpp`). Sin esto hay error de enlazado.
4. **Llamar `config_load("cnc.conf", &cnf)`** ya existe en `main.cpp` actual.
   Si se pierde en la reescritura, el servidor no lee `tcp_port` ni
   `serial_port` y queda apagado (`config_set_defaults` pone `serial_port =
   "-1"` y `tcp_port = 2323`). Verificar que `main()` siempre cargue defaults
   antes de `grbl_server_start()`.

### 5.2 Necesarios para serial

5. **Elegir el puerto correcto** en `cnc.conf`:
   - Nuestro repo: `serial_port = ttyS0`.
   - Referencia: `serial_port = ttyAMA0`.
   - En Raspberry Pi 3/4/5 con UART del header (GPIO14 TX, GPIO15 RX),
     normalmente es `/dev/ttyAMA0` si el Bluetooth esta en `/dev/ttyS0` o al
     reves si se usa `enable_uart=1` / `dtoverlay=miniuart-bt`. En Pi Zero 2W
     y Pi 4/5 lo comun es `/dev/ttyAMA0` en el header.
   - Verificar con `ls -l /dev/serial0 /dev/ttyAMA0 /dev/ttyS0` y usar el que
     exista. `/dev/serial0` es un enlace al UART del header y es la opcion mas
     segura. Se puede poner `serial_port = serial0` (el codigo agrega `/dev/`).
6. **Habilitar UART** en `/boot/firmware/config.txt` (o `config.txt`):
   `enable_uart=1`, `dtparam=uart0=on` segun modelo. Deshabilitar consola
   serie del kernel en ese puerto si molesta.
7. **Permisos**: usuario en grupo `dialout`, o ejecutar con `sudo`.
8. Decidir si se usa `ttyAMA0`/`ttyS0` o solo Ethernet.

### 5.3 Limpieza de codigo no usado

9. `SerialComm` (`src/serial_comm.cpp`, `include/serial_comm.h`) no la usa
   nadie. `src/menu.cpp:21` declara `extern SerialComm serial;` pero no hay
   definicion. Si el menu llegara a usar `serial`, el enlace fallaria. Hay dos
   opciones:
   - Eliminar `serial_comm.cpp/.h` y la linea `extern` del menu; el servidor
     `grbl_server` ya atiende TCP y serial.
   - O definir `SerialComm serial;` en `main.cpp` (como la referencia), pero
     no es necesario porque `grbl_server` hace el trabajo.
   Nota: `SerialComm` es un cliente que envia `$G`, `$#`, `$$`, `$N0` al abrir.
   No es un servidor, no sirve para que ncSender se conecte.

### 5.4 Ajustes de protocolo para ncSender

10. **Cambiar baud rate configurable**: `open_serial_raw()` fija `B115200` en
    duro. La referencia tambien. ncSender usa 115200 por defecto, asi que no
    es bloqueante, pero `docs/NCSENDER.md` menciona `serial_baud` y no existe
    el campo en `CncConfig`. Agregarlo o corregir la documentacion.
11. **Coherencia del firmware**: el saludo dice `Grbl 1.1h`, pero `$I`
    (linea 246) responde `[VER:1.1h.20190825:]` y `[FIRMWARE:grblHAL]`. ncSender
    elige el manejador segun el saludo (1.1 o grblHAL). Mezclar los dos puede
    causar traducciones incorrectas. Recomendado: decidir uno.
    - Si se simula Grbl 1.1: `[FIRMWARE:Grbl]` y quitar `[NEWOPT:...]` con
      `ETH`/`YM`/`RTC`.
    - Si se simula grblHAL: saludo `GrblHAL 1.1f ['$' for help]` y mantener
      `[OPT:...]`/`[NEWOPT:...]`.
12. **Formato de reporte de estado**: el codigo envia el formato clasico GRBL
    `<Idle|MPos:...|FS:...|WCO:...|Ov:...>`. `docs/NCSENDER.md` (seccion 5)
    describe un formato extendido `<Status:...|Homed:1|...|Ln:...>`. ncSender
    con Grbl 1.1 espera el formato clasico, y con grblHAL agrega campos como
    `Homed`/`T`/`Pn` si estan disponibles. No es bloqueante si se usa Grbl
    1.1, pero la documentacion no coincide con el codigo. Corregir la doc o
    agregar campos:
    - `Ov:100,100,100` ya esta.
    - `Homed` no se envia.
    - `T` (herramienta) no se envia.
    - `Pn` (pines) no se envia.
    - `Ln` (linea) no se envia.
13. **Alarmas**: el estado `Alarm` solo aparece con el boton de emergencia
    (`stepper_estop_triggered()`). No se envia `Alarm:1` ni codigo de alarma
    como hace GRBL. `$X` solo responde `[MSG:Caution: Unlocked]` y `ok`, no
    limpia la alarma. ncSender puede mostrar alarma y no poder desbloquear.
14. **Ajustes `=` sin guardar**: cualquier `$n=valor` responde `ok` pero no
    aplica el valor (por ejemplo `$13`, `$100`, `$110`). ncSender envia
    cambios de configuracion al editar ajustes. Si no se aplican, la UI muestra
    un valor y el controlador otro. `$13=` si se aplica (linea 289). Falta
    aplicar `$100-$132`, `$120-$122`, etc. o al menos devolver `error:N` en
    vez de `ok` falso.
15. **Ejecucion de trabajos**: `exec_loop` ejecuta una linea a la vez y espera
    `ok`; ncSender envia por streaming. Funciona, pero el hilo ejecutor no
    tiene cola de planificacion; trabajos largos bloquean el hilo y `?` se
    atiende en el hilo lector (correcto). `0x18` limpia la cola y detiene el
    movimiento (correcto).
16. **Desconexion TCP**: `connection_reader` cierra el fd al desconectar. No
    hay timeout de escritura: `Conn::send` puede bloquear el hilo ejecutor si
    el cliente deja de leer. Agregar `SO_SNDTIMEO` o `MSG_NOSIGNAL` es
    recomendable (hoy un `write` a socket cerrado puede generar `SIGPIPE` y
    terminar el proceso). **Importante**: no se usa `MSG_NOSIGNAL` ni
    `signal(SIGPIPE, SIG_IGN)`. Si ncSender se cierra durante un envio, el
    proceso puede morir por SIGPIPE. Agregar `signal(SIGPIPE, SIG_IGN)` en
    `main.cpp` o `MSG_NOSIGNAL` en `send`.
17. **Reconexion serial**: si el puerto serial falla al abrir, no se reintenta.
    Si ncSender cierra y reabre el puerto, el lector sigue con el mismo fd. En
    la practica funciona porque el fd queda abierto en la Raspberry.

### 5.5 Dependencias del entorno

18. **Red**: IP fija o DHCP conocida de la Raspberry. Puerto 2323 abierto en
    firewall local (normalmente no hay firewall por defecto en Raspberry Pi OS).
    Verificar con `ss -ltnp | grep 2323`.
19. **Una sola instancia**: `main.cpp` usa `/tmp/cnc_app.lock`. Una segunda
    instancia sale con "Ya hay otra instancia de App en ejecucion".
20. **Ejecutar desde el directorio correcto**: `config_load("cnc.conf", ...)`
    es relativo al directorio actual. Si se ejecuta desde otro directorio, no
    lee `cnc.conf` y queda `serial_port = -1` (serial apagado) y `tcp_port =
    2323`. Usar ruta absoluta o `cd` al directorio del proyecto antes de
    ejecutar.

## 6. Diferencias entre `docs/NCSENDER.md` y el codigo real

- **Formato de reporte**: doc muestra `<Status:Status=Idle|Homed:1|...>`; el
  codigo envia `<Idle|MPos:...|FS:...|WCO:...|Ov:...>`.
- **Secuencia inicial serial**: doc dice que la Raspberry envia `0x18` al
  abrir el puerto. En realidad el servidor `grbl_server` espera el `0x18` del
  cliente (ncSender) y luego responde el saludo. `SerialComm::open()` si envia
  `0x18`, pero nadie usa `SerialComm` en produccion.
- **`serial_baud`**: doc lo menciona; el codigo no lo lee y usa 115200 fijo.
- **Baud rate**: doc dice `/dev/ttyS0`; el `cnc.conf` del repo usa `ttyS0`, la
  referencia usa `ttyAMA0`.
- **Firmware**: doc dice que el saludo puede ser GrblHAL o Grbl 1.1; el codigo
  dice `Grbl 1.1h` y `$I` dice `grblHAL`.

## 7. Correcciones propuestas (ordenadas)

1. Arreglar `src/pcf8574.cpp` (no es de comunicacion, pero bloquea `make`).
2. Arreglar `src/main.cpp` o restaurar la version que compila y agregar:
   - includes que faltan,
   - `CncConfig cnf;` definido una vez,
   - `ok` en `app_auto_home_start()` o llamar `limits_home_all()`,
   - definiciones de `app_display_thread_start/stop` y `app_refresh_display`,
   - `signal(SIGPIPE, SIG_IGN)`,
   - inicializacion del display con `try/catch` (ver `REPORT_PCF8574.md`).
3. En `grbl_server.cpp`:
   - enviar `kGreeting` al aceptar conexion TCP y al abrir el serial,
   - usar `MSG_NOSIGNAL` en `Conn::send`,
   - agregar un `SO_SNDTIMEO` (por ejemplo 2 s) al socket cliente,
   - aplicar o rechazar `$n=valor` en vez de responder `ok` siempre,
   - unificar el firmware que se informa (Grbl 1.1 o grblHAL).
4. En `cnc.conf`: elegir `serial_port = serial0` (o `ttyAMA0` segun la placa) y
   confirmar con `ls -l /dev/serial*`.
5. Quitar `extern SerialComm serial;` de `src/menu.cpp` o eliminar
   `serial_comm.cpp/.h` del proyecto.
6. Actualizar `docs/NCSENDER.md` para que coincida con el codigo real.

## 8. Como verificar

En la Raspberry Pi:

```bash
cd /ruta/del/proyecto
make
ls -l /dev/serial0 /dev/ttyAMA0 /dev/ttyS0
sudo ./bin/App
```

Debe mostrar:

```
GRBL TCP: escuchando en puerto 2323
GRBL serie: usando /dev/serial0 a 115200
```

En la PC, con ncSender:

- Agregar controlador tipo Ethernet, IP de la Raspberry, puerto 2323.
- O controlador tipo Serial, puerto COM del adaptador USB-TTL (TX/RX cruzados,
  GND comun), 115200 baudios.

Prueba rapida TCP desde la PC:

```bash
nc <IP_RASPBERRY> 2323
```

Enviar `?` (debe responder un reporte `<Idle|...>`) y `$I` (debe responder
`[VER:...]`, `[OPT:...]`, `ok`).

Prueba con el emulador de la referencia (en la PC):

```bash
python3 /mnt/disk/src/raspberry_src/pick_and_place/ethernet_python/emulator/emule_ncsender.py
```

(Revisar argumentos del script; esta en la referencia.)

Nota: no se pudo probar en la Raspberry ni con ncSender. El `make` actual falla
en `src/pcf8574.cpp` y `src/main.cpp` no compila; por eso no se pudo ejecutar la
verificacion.

## 9. Archivos revisados

Proyecto:

- `src/main.cpp`, `src/grbl_server.cpp`, `src/serial_comm.cpp`, `src/menu.cpp`,
  `src/config.cpp`
- `include/grbl_server.h`, `include/serial_comm.h`, `include/config.h`
- `Makefile`, `cnc.conf`, `docs/NCSENDER.md`

Referencia (`pick_and_place`):

- `src/main.cpp`, `src/grbl_server.cpp`, `src/serial_comm.cpp`, `src/menu.cpp`,
  `src/config.cpp`
- `include/grbl_server.h`, `include/serial_comm.h`, `include/config.h`
- `cnc.conf`, `Makefile`
- `docs/NCSENDER.md`, `docs/REPORT.md`, `docs/SKILLS_ncSender.md`
- `ethernet_python/grbl_tcp_server6.py`
