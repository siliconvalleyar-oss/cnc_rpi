# REPORT.md: revisión del controlador CNC (Raspberry Pi + ncSender)

Fecha: 31/12/2026

## 1. Resumen

El proyecto tiene una buena base: homing con fallo seguro en los finales, rangos de máquina coherentes (X/Y 0..200, Z -250..0), rampas por movimiento, feed hold y un protocolo suficiente para que ncSender conecte.

**Todavía no lo usaría para mecanizar material.** Hay fallos que pueden romper la herramienta o la máquina, o lesionar: el programa puede seguir después de tocar un final de carrera, el cambio de herramienta no detiene desde ncSender y el paro de emergencia por software no se lee.

## 2. Alcance y método

**Revisado (versión actual):** `stepper.cpp`, `grbl_server.cpp`, `cnc_limits.cpp`, `config.cpp`, `gpio_hal.cpp`, `main.cpp`, `serial_comm.cpp`, los `.h` enviados, `Makefile` y `cnc.conf`.

**No enviados en esta entrega:** `gcode.cpp`, `menu.cpp`, `oled_driver.cpp`, `beep.cpp`, `serial_comm.h`, `oled.hpp` y las pruebas. Para `gcode.cpp` y `menu.cpp` usé las **versiones anteriores**. Los `.h` nuevos declaran funciones que ese `gcode.cpp` no tiene, así que el actual es distinto.

Cada hallazgo lleva una etiqueta:

- **[SIM]**: reproducido en una simulación sin hardware, con el servidor y el control de motores actuales más el `gcode.cpp` anterior.
- **[COD]**: visto en el código actual.
- **[ANT]**: visto en `gcode.cpp` o `menu.cpp` anteriores. Hay que confirmarlo en los tuyos.

Nada se probó en tu máquina.

## 3. Críticos (corregir antes de mecanizar)

### C1. El programa continúa tras tocar un final de carrera [SIM]
En la prueba, `G1 X20` chocó con el final X+ en X=5, el servidor respondió `ok` y ejecutó la línea siguiente. `motion_to()` convierte el fallo en `LR_STOP`, y `gcode_exec_line()` considera éxito todo lo que no sea `LR_ERR`.

**Cambio:** crear un estado de **ALARMA enclavado**. Al tocar un final, ante paro de emergencia o al abortar en movimiento: enviar `ALARM:n`, vaciar la cola, apagar husillo y refrigerante, marcar los ejes como no referenciados y rechazar movimiento hasta `$H` o `$X`.

### C2. M0, M1 y M6 no detienen desde ncSender [SIM: M6; ANT]
`wait_user()` devuelve `true` en modo serie. `M6` responde `ok` enseguida y el programa puede seguir cortando con la herramienta equivocada.

**Cambio:** pasar a estado `Tool` o `Hold` y continuar solo al recibir `~`.

### C3. El paro de emergencia no funciona [SIM]
Con `estop_pin = 7`, el pin **nunca se solicita** al GPIO. `gpio_hal_read_raw()` devuelve -1 y `stepper_estop_triggered()` lo interpreta como "no activado".
Ni `stepper.cpp` ni `main.cpp` actuales lo solicitan. Comprueba que tu `gcode.cpp` actual tampoco lo haga.

**Cambio:** en `stepper_gpio_setup()`, y tratar un fallo de lectura como paro:

```cpp
if (cnf.estop_pin >= 0)
    gpio_hal_set_input(cnf.estop_pin, cnf.estop_active_low);
// en stepper_estop_triggered():
if (lv < 0) return true;
```

El paro real debe ser **por hardware**: un pulsador que corte la potencia de drivers y husillo sin depender de Linux.

### C4. La desconexión de un cliente puede cerrar el programa [SIM]
El proceso terminó con código 141 (`SIGPIPE`) cuando un cliente TCP se desconectó con respuestas pendientes. No hay limpieza: el relé del husillo puede quedar encendido.

**Cambio:** `signal(SIGPIPE, SIG_IGN);` en `main()`. Además, definir qué pasa al perder la conexión (hold y husillo apagado).

### C5. Los motores se deshabilitan después de cada línea [SIM + ANT]
`gcode_exec_line()` termina con `stepper_set_enable(false)`; también lo hacen la sonda, el jog del menú y el homing [COD/ANT]. El eje Z puede bajar por el peso del husillo y se pierde posición sin aviso. `$$` informa `$1=255` (siempre habilitado), que no es cierto.

**Cambio:** mantenerlos habilitados y liberar solo con `M18`/`M84`, `$SLP`, alarma o salida. Tras liberar, invalidar el homing.

### C6. Dos hilos pueden mover la máquina a la vez [COD]
El menú y el ejecutor de ncSender llaman a `stepper_*` y comparten el estado del intérprete sin mutex. `g_busy` es `volatile`, no atómico, y la comprobación seguida de la asignación no protege. `gpio_hal` y `limits_read()` también se usan desde varios hilos.

**Cambio:** **un solo hilo de movimiento** con una cola. Menú, red y serie solo encolan órdenes. Mientras hay un cliente conectado, el menú no mueve.

### C7. El homing sobrescribe el cero de pieza [ANT]
Con `zero_after_home = 1`, cada homing completo reemplaza el offset G54 activo y lo guarda en `wcs.conf`. Tras un corte, al rehacer homing pierdes el cero para retomar el trabajo.

**Cambio inmediato:** `zero_after_home = 0`. El homing solo debe fijar coordenadas de máquina.

### C8. Se puede mover sin homing [COD/ANT]
Al arrancar se asume 0,0,0. Para Z eso es "arriba del todo". `require_homing` solo se comprueba al ejecutar un archivo desde el menú, no en jog, MDI ni líneas de ncSender.

**Cambio:** `require_homing = 1` aplicado a todo movimiento, con un jog de recuperación lento y explícito.

## 4. Movimiento y tiempo real

| # | Hallazgo | Cambio propuesto |
|---|---|---|
| M1 | **No hay planificador (look-ahead)** [COD]. Cada segmento arranca y frena a `start_speed`. Arcos y curvas CAM salen a tirones, lentos y con marcas. | Cola de bloques con *junction deviation*. Es la mejora más grande. |
| M2 | **No hay velocidad máxima por eje** [COD]. `$110`–`$112` muestran `default_feed`, y G0 usa ese mismo valor. | `x/y/z_max_rate` en `cnc.conf`, G0 a máxima y G1 limitado. |
| M3 | El override se calcula al **inicio** de cada movimiento [COD]; no actúa sobre uno en curso. También escala homing y sonda. | Aplicarlo en cada paso, solo a G1/G2/G3 (rápidos aparte). |
| M4 | Stop, reset y cancelación de jog cortan los pulsos **sin frenar** [COD]; el motor puede perder pasos. | Frenar con rampa. Ante reset en movimiento, ALARMA. |
| M5 | La **sonda no tiene rampa** [COD]. | Rampa de arranque y doble palpado. |
| M6 | `probe_timeout_ms = 5000` corta palpados normales: a F50 solo recorre unos 4 mm [COD]. | `0` o calcularlo a partir de distancia y avance. |
| M7 | La sonda se bloquea si está activo **cualquiera** de los dos finales del eje [COD]. | Mirar solo el del sentido de avance. |
| M8 | El recorrido fuera de rango se **recorta**, aun con `soft_limits = 0`. Un jog a X=-500 responde `ok` [SIM]. | Rechazar con `error:15` antes de mover. |
| M9 | Entradas sin antirrebote; `$26=25` anuncia uno que no existe [COD]. | Confirmar con varias lecturas; RC u optoacoplador. |
| M10 | Carrera posible en jog cancel: la bandera de stop puede quedar puesta y dejar comandos sin respuesta [COD]. | Identificar cada jog y limpiar la bandera en el hilo de movimiento. |
| M11 | Los pulsos se generan en Linux de usuario con `SCHED_FIFO` [COD]. Hay jitter, sobre todo a mucha velocidad. | Medir con osciloscopio. A largo plazo: grblHAL en un microcontrolador y la Pi como emisor. |
| M12 | Homing con velocidades fijas en el código (X/Y 1000 y 250, Z 400 y 100 mm/min); `$24`/`$25` muestran otras para Z y `$27=5` no refleja `z_pulloff = 10` [COD]. | Parámetros en `cnc.conf` e informar los reales. |

## 5. Protocolo ncSender / grblHAL

- **[SIM]** El byte `0x99` (override de husillo) no se trata como tiempo real y **corrompe la línea siguiente**. Revisar `0x95`–`0x97`, `0x99`–`0x9D`, `0x9E`, `0xA0`, `0xA1`.
- **[COD]** `0x84` (safety door) y `$C`, `$SLP`, `$RST` no están. `$X` responde `ok` pero no hay alarma que desbloquear.
- **[COD]** Casi todo error de G-code sale como `error:20`. Usar los códigos GRBL reales.
- **[COD]** `$I` se declara `grblHAL` y anuncia RTC, SD, YModem, expresiones y cambio de herramienta. ncSender puede intentar usar funciones inexistentes. Anunciar solo lo implementado.
- **[COD]** `$21=0` dice que los límites físicos están apagados, pero están activos. `$30=1000` sugiere control de RPM, pero el husillo es encendido/apagado.
- **[COD]** `$n=valor` no se guarda en `cnc.conf`. `$23=` cambia los rangos de coordenadas sin exigir nuevo homing. Escribir `$110` cambia el avance por defecto.
- **[COD]** El estado no informa finales en `Pn:` (solo la sonda), ni `Bf:`.
- **[COD]** TCP escucha en todas las interfaces **sin autenticación**. Cualquiera en la red puede mover la máquina. Restringir con firewall y admitir un solo cliente activo.
- **[COD]** El descriptor de una conexión se cierra sin su mutex; un envío simultáneo puede usar un descriptor cerrado o reutilizado.

## 6. Intérprete G-code (todo [ANT])

**Disponible:** G0–G4, G10 L2/L20, G17–19, G20/21, G28, G30, G38.x, G43.1/G49, G53–G59, G54.1, G80–G83, G90–G92, M0–M9, M30, M98/M99, variables e IF.

**Incoherencias:**

- `G28` **ejecuta homing**. En GRBL va a una posición guardada. Muchos postprocesadores terminan con `G91 G28 Z0`: revisa el tuyo.
- Un `Z` hasta 10 mm sobre el tope se recorta en silencio.
- `G10 L20 P0` (sistema activo) se rechaza.
- `G1` sin `F` usa el avance por defecto en vez de dar error.
- `M3` no espera a que el husillo alcance velocidad, y `S` no controla nada.
- Los arcos comprueban límites segmento a segmento, así que pueden fallar a mitad de corte.
- `wcs.conf` se reescribe directamente; un corte de energía puede dañarlo. Escribir a temporal y renombrar.

**Falta:** `G28.1`, `G59.1`–`G59.3`, `G73`, `G93`, `G95`, tabla de herramientas (`G43 H`), modo de comprobación y validación del archivo completo antes de cortar.

## 7. Configuración y hardware

- **GPIO0 (beep)** está reservado para la EEPROM de los HAT (ID_SD). Mover el buzzer a otro pin.
- **GPIO8 y GPIO5** (STEP X y EN Y) arrancan con pull-up, antes de que corra tu programa. Comprobar que no haya movimientos ni habilitación inesperada al encender.
- El husillo necesita un relé que quede **apagado** con el pin flotante o la Pi colgada.
- Si falla el GPIO, `main()` continúa y **simula** movimientos [COD]. Debe salir o quedar en alarma.
- `config.cpp` no valida rangos al cargar (un texto no numérico vale 0), no comprueba choques con los pines I2C del OLED y al guardar borra los comentarios [COD].
- `cnc.conf` y `wcs.conf` dependen de la carpeta desde la que se ejecuta. Usar rutas fijas.
- El cableado NC con pull-up está bien: un cable cortado se lee como activado.

## 8. Calidad de código y compilación

- `serial_comm.cpp` actúa como **cliente** (envía `$G`, `$$`), y el objeto `serial` de `main.cpp` no se usa. Se puede eliminar.
- Sin uso: `g_mpos`, `g_wpos`, `SystemState`, `stepper_step_x/y/z`. `config_axis_mm_range()` duplica las funciones de `config.h`; borrar tras confirmar que `gcode.cpp` no la llama.
- El palpado devuelve estados -4 y -5 que `stepper.h` no documenta.
- Al cerrarse la entrada estándar, el menú termina la aplicación [ANT]: no sirve como servicio `systemd`. Añadir modo sin consola.
- `Makefile`: comentarios obsoletos sobre `bcm2835`; `make test` depende de `tests/test_main.cpp`, que no recibí.
- Faltan pruebas de alarmas, límites, protocolo y homing con un GPIO simulado.

## 9. Plan de trabajo recomendado

| Fase | Contenido | Criterio para pasar |
|---|---|---|
| 0. Hoy, sin programar | `zero_after_home = 0`, `require_homing = 1` (protección parcial, ver C8), corte físico de potencia, hacer los cambios de herramienta en archivos separados. | Paro físico probado. |
| 1. Seguridad | C1–C8, `SIGPIPE`, bytes de tiempo real, M8. | Cada caso reproducido en simulación y en máquina sin herramienta. |
| 2. Movimiento | Hilo único, máximos por eje, frenado en stop, override en vivo, sonda. | Recorridos repetidos sin perder posición. |
| 3. Planificador | Look-ahead y arcos continuos. | Curvas CAM fluidas. |
| 4. Compatibilidad | Códigos de error y alarma, `$$` real, G28, cambio de herramienta. | Sesión completa desde ncSender. |

## 10. Para cerrar la revisión

Envíame `gcode.cpp`, `menu.cpp`, `beep.cpp`, `oled_driver.cpp`, `serial_comm.h` y `tests/test_main.cpp` actuales. Con ellos se confirman o descartan los puntos [ANT].
