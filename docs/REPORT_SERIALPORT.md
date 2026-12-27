# Informe: implementacion del puerto serial para ncSender

Estado al 21/12/2026. El servidor TCP (puerto 2323) ya funciona con ncSender.
Este informe revisa la parte serial: que ya esta hecha, que falta y como probarla.

> No se pudo probar en la Raspberry Pi ni con ncSender desde esta maquina.
> Esta maquina de desarrollo es x86_64 y no tiene `/dev/serial0` ni
> `/dev/ttyAMA0`. Todo lo de abajo es analisis estatico del codigo y de
> `docs/NCSENDER.md`.

## 1. Resumen

El codigo del servidor serial **ya existe** en `src/grbl_server.cpp` (es casi
igual al de la referencia `pick_and_place`). El puerto se abre al llamar
`grbl_server_start()` desde `main.cpp:337`.

Lo que falta es:

1. Confirmar que `serial_port = serial0` existe en la Raspberry Pi.
   En esta maquina no existe.
2. Enviar el saludo `Grbl 1.1h ['$' for help]` al abrir el puerto serial
   (hoy solo se envia despues de un `0x18`).
3. Decidir si se implementa `serial_baud` en `cnc.conf` y dejar de usar
   115200 fijo.
4. Mejorar el arranque y el cierre: reintentos, mensajes claros, cierre
   ordenado al salir.
5. Preparar hardware y configuracion de la Raspberry Pi (UART en GPIO14/15)
   y del lado PC (ncSender abre el puerto del adaptador USB-TTL).

## 2. Que ya funciona (en codigo)

### 2.1 Apertura del puerto

- `open_serial_raw()` (`src/grbl_server.cpp:571`):
  abre el dispositivo con `O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC`,
  lo pone en modo raw (`cfmakeraw`), 115200 8N1, sin control de flujo
  (`CRTSCTS` apagado), `VMIN=0`, `VTIME=0`.
- `grbl_server_start()` (`src/grbl_server.cpp:601`):
  - Si `cnf.serial_port` esta vacio o es `"-1"`, no abre nada.
  - Si empieza con `/`, usa el valor tal cual. Si no, arma `/dev/<valor>`.
    Por eso `serial0` -> `/dev/serial0` y `/dev/ttyS0` -> `/dev/ttyS0`.
  - Si abre bien, imprime `GRBL serie: usando /dev/serial0 a 115200`
    y lanza el hilo lector `connection_reader` (linea 624).
  - Si falla, imprime `GRBL serie: no se pudo abrir /dev/... (<motivo>)`
    y continua sin serial.

### 2.2 Protocolo

- El lector (`connection_reader`, linea 414) y el ejecutor (`exec_loop`,
  linea 467) son los mismos para TCP y serial. Por la serial funcionan:
  - Lineas G-code: respuesta `ok` o `error:20`.
  - Comandos `$`: `$I`, `$G`, `$#`, `$$`, `$X`, `$H`, `$H=X|Y|Z`, `$J=`,
    `$13=`, `$13`, `$pinstate`, `$#=_tool_offset`, `$N`, `$L`, `$`.
  - Tiempo real: `0x18` reset, `?` estado, `!` hold, `~` reanudar,
    `0x85` cancelar jog, `0x90`..`0x94` override de feed.
- En `0x18` se envia el saludo `kGreeting` (`grbl_server.cpp:33`).

### 2.3 Configuracion

- `include/config.h:175`: campo `char serial_port[32]`.
- `src/config.cpp:71`: el valor por defecto en codigo es `"-1"` (apagado).
- `src/config.cpp:162`: se lee la clave `serial_port` de `cnc.conf`.
- `src/config.cpp:233`: si el serial esta habilitado, deshabilita cualquier
  salida/entrada configurada en GPIO14 o GPIO15 (son TXD/RXD del UART).
- `cnc.conf:93`: ahora dice `serial_port = serial0` (commit `4390f26`).
- `src/menu.cpp:445`: opcion 6 del menu para elegir `ttyAMA0`, `ttyS0`,
  deshabilitar o escribir un puerto. Se guarda con la opcion 8 -> 5.
  El cambio recien se aplica al reiniciar la aplicacion.

### 2.4 Cableado que espera el codigo

El codigo habla por el UART del header de la Raspberry Pi:

| Raspberry Pi | Pin fisico | Funcion |
|---|---|---|
| GPIO14 (TXD) | 8 | Salida de la Pi (ir a RX del adaptador) |
| GPIO15 (RXD) | 10 | Entrada de la Pi (viene de TX del adaptador) |
| GND | 6 | Masa comun |

El PC con ncSender no ve ese UART. Necesita un adaptador USB-TTL (3.3 V)
conectado a esos pines. En ncSender se elige el COM del adaptador,
115200, 8N1, sin flujo. No conectar RS-232 (+/-12 V): daña la Pi.

## 3. Que falta y que conviene cambiar

### 3.1 Bloqueante: confirmar el dispositivo correcto

`cnc.conf` ahora usa `serial_port = serial0`. Eso abre `/dev/serial0`,
que es un enlace simbolico al UART del header en Raspberry Pi OS.
Hay que verificar en la Pi:

```bash
ls -l /dev/serial0 /dev/ttyAMA0 /dev/ttyS0
```

- Si `/dev/serial0` existe, `serial0` es la opcion mas segura.
- Si no existe, usar el que aparezca (`ttyAMA0` o `ttyS0`).
- En esta maquina de desarrollo (x86) no existe; solo hay `/dev/ttyS0`
  (puerto serie del PC) y `/dev/ttyUSB0` (adaptador FTDI). No sirve para
  probar el UART de la Pi.

Ademas, la aplicacion lee `cnc.conf` del directorio actual. Si se ejecuta
desde otra carpeta, no carga la configuracion, `serial_port` queda en
`"-1"` y el serial no se abre. Ejecutar desde la carpeta del proyecto o
pasar `--conf /ruta/cnc.conf`.

### 3.2 Saludo al abrir el puerto serial

Hoy `kGreeting` se envia solo cuando llega `0x18` (`src/grbl_server.cpp:488`).
En el puerto TCP esto no molesta porque ncSender manda `0x18` al conectar
segun `docs/NCSENDER.md` (seccion 2). Pero:

- Un terminal serie comun no ve nada hasta enviar `0x18`.
- Si ncSender espera el saludo sin mandar `0x18`, el puerto serial queda
  mudo.

Cambio sugerido, igual que en el servidor Python de referencia
(`ethernet_python/grbl_tcp_server6.py`), que envia el saludo al aceptar:

```cpp
// en grbl_server_start(), luego de abrir la serial
auto conn = std::make_shared<Conn>(fd, false);
conn->send(kGreeting);
std::thread(connection_reader, conn).detach();
```

(Opcional: hacer lo mismo al aceptar un cliente TCP en
`tcp_server_loop`; conviene repetirlo en `0x18` como ahora.)

### 3.3 Baud rate

`open_serial_raw()` fija `B115200` (lineas 583-584).
`docs/NCSENDER.md` (seccion 7.2) muestra `serial_baud = 115200` en
`cnc.conf`, pero esa clave **no existe** en `CncConfig` (`include/config.h`)
ni en `src/config.cpp`. Opciones:

- Corregir la documentacion y dejar 115200 fijo (es lo que usa ncSender).
- O agregar `int serial_baud;` a `CncConfig`, leerlo en `config.cpp`, y
  mapear el numero a la constante `B...` en `open_serial_raw()`.
  Mas trabajo y no hace falta si ncSender siempre usa 115200.

### 3.4 Arranque y cierre

- **Sin reintento**: si el puerto no existe al arrancar (por ejemplo, el
  adaptador USB aparece despues, o se cambio el puerto en el menu), el
  serial queda apagado hasta reiniciar la app. Conviene un reintento
  periodico en segundo plano o al menos un mensaje claro de ayuda
  (`ls -l /dev/serial*`, grupo `dialout`).
- **Cierre**: `handle_signal()` (`src/main.cpp:61`) no llama a
  `grbl_server_stop()`, y `grbl_server_stop()` (linea 629) cierra
  `g_serial_fd` mientras el hilo lector `connection_reader` sigue
  haciendo `poll()` sobre ese descriptor. En la practica el proceso
  termina enseguida, pero es una condicion de carrera. Conviene:
  - Llamar `grbl_server_stop()` en la salida normal (ya se hace en
    `main.cpp:350`) y marcarlo para el caso de señal.
  - Marcar `g_running = false` antes de cerrar el fd y esperar el hilo,
    o cerrar el fd solo desde el hilo lector.
- **Menu y reinicio**: cambiar `serial_port` en el menu (opcion 6) no
  abre ni cierra el puerto en caliente. Avisar que requiere reiniciar.

### 3.5 Codigo no usado: `SerialComm`

- `src/serial_comm.cpp` e `include/serial_comm.h` son un **cliente**
  serial de pruebas (envia `0x18`, `$G`, `$#`, `$$`, `$N0`, hace polling
  de `?`). No es el servidor que necesita ncSender.
- Nadie lo usa. `src/menu.cpp:21` declara `extern SerialComm serial;`
  pero no hay definicion en ningun archivo (la referencia la tiene en
  `pick_and_place/src/main.cpp`). Si el menu llegara a usar `serial`,
  fallaria el enlazado.
- `docs/NCSENDER.md` describe `SerialComm` como la capa serial, pero en
  realidad el servidor serial esta en `src/grbl_server.cpp`.
- No es necesario para ncSender. Se puede dejar como esta, o eliminar
  `serial_comm.cpp/.h` y la linea `extern` de `menu.cpp` para limpiar.

### 3.6 Identidad de firmware

El saludo dice `Grbl 1.1h ['$' for help]` (`grbl_server.cpp:33`) y `$I`
responde `[FIRMWARE:grblHAL]` (linea 247). ncSender elige el modo segun el
saludo (`docs/NCSENDER.md` seccion 3: GrblHAL o Grbl 1.1). Conviene
decidir uno:

- Mantener `Grbl 1.1h` y cambiar `$I` a `[FIRMWARE:Grbl]`, o
- Enviar `GrblHAL 1.1f ['$' for help]` y mantener `grblHAL`.

Hoy el TCP funciona, asi que no es bloqueante, pero puede afectar la
deteccion por serial.

### 3.7 Uso simultaneo TCP y serial

TCP y serial comparten la misma cola de comandos (`g_q`) y el mismo hilo
ejecutor. Funciona, pero si ncSender se conecta por TCP y por serial a la
vez, las respuestas y los `ok` se reparten entre los dos clientes. Usar
solo una conexion a la vez.

### 3.8 Hardware en la Raspberry Pi

1. Habilitar el UART en `/boot/firmware/config.txt` (o `/boot/config.txt`
   en sistemas viejos): `enable_uart=1`.
2. Deshabilitar la consola del kernel en ese UART: quitar
   `console=serial0,115200` de `/boot/firmware/cmdline.txt`, si esta.
3. En Pi 3/4, si el Bluetooth usa el UART, revisar `dtoverlay=disable-bt`
   o `dtoverlay=miniuart-bt` segun el caso. Confirmar cual queda en
   `/dev/serial0`.
4. Permisos: el usuario debe estar en el grupo `dialout` (o ejecutar con
   `sudo`). `sudo usermod -aG dialout $USER` y volver a iniciar sesion.
5. Verificar que ninguna salida use GPIO14 o GPIO15 (`config_load` ya las
   deshabilita con un AVISO).

## 4. Como probar

1. Compilar: `make` (el proyecto ya compila).
2. Ejecutar desde la carpeta del proyecto:
   `sudo ./bin/App --no-home`
   y mirar el arranque. Debe aparecer:
   - `GRBL TCP: escuchando en puerto 2323`
   - `GRBL serie: usando /dev/serial0 a 115200`
   Si aparece `GRBL serie: no se pudo abrir ...`, revisar la seccion 3.1.
3. En el PC, conectar el adaptador USB-TTL al header (TX/RX cruzados y
   GND) y abrir ncSender:
   - Tipo: serial.
   - Puerto: el COM del adaptador.
   - Velocidad: 115200.
4. Alternativa sin ncSender: abrir el COM en el PC con un terminal serie
   a 115200 8N1 y enviar `$I` + Enter. La respuesta esperada es:
   `[VER:1.1h.20190825:]`, `[OPT:...]`, `[NEWOPT:...]`,
   `[FIRMWARE:grblHAL]`, `ok`. Con `?` llega un reporte
   `<Idle|MPos:...|FS:...|WCO:...|Ov:...>`.

Nota: solo un programa del lado del PC puede abrir el COM a la vez.
No tener abierto ncSender y el terminal al mismo tiempo.

## 5. Lista corta de tareas

| # | Tarea | Prioridad |
|---|---|---|
| 1 | Verificar `/dev/serial0` (o `ttyAMA0`/`ttyS0`) en la Pi y el UART habilitado | Bloqueante |
| 2 | Enviar `kGreeting` al abrir la serial | Alta |
| 3 | Ejecutar la app desde la carpeta de `cnc.conf` (o usar `--conf`) | Alta |
| 4 | Ajustar `serial_baud` en la doc o implementarlo en `config.cpp` | Media |
| 5 | Reintento de apertura y aviso de reinicio al cambiar el puerto en el menu | Media |
| 6 | Cierre ordenado del hilo lector y `grbl_server_stop()` en señales | Media |
| 7 | Unificar identidad de firmware (`Grbl 1.1h` vs `grblHAL`) | Baja |
| 8 | Limpiar `SerialComm` y `extern SerialComm serial;` | Baja |
