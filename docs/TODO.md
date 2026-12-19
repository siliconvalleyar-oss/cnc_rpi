# TODO — CNC Controller Raspberry Pi (rama `tb6600_cnc`)

Base: el firmware actual (`bin/App`, build limpio con `make` y `make oled_test`).
Mantener el estilo existente: C/C++ sin dependencias externas (salvo `-lm -pthread`),
configuración en `include/config.h` + `cnc.conf`, interpretación G-code en `src/gcode.cpp`.

Leyenda: **[P1]** próximo / alto valor · **[P2]** importante · **[P3]** nice-to-have.

## 1. Verificación en hardware real (P1)

No hay Raspberry Pi/CNC en el entorno de desarrollo. Probar en la máquina:

- [ ] `bin/App` en Raspberry Pi con `I2C` activo y usuario en grupos `gpio` e `i2c`.
- [ ] OLED: posición X/Y/Z en vivo durante homing, jog y archivo G-code.
- [ ] Polaridades por eje en `cnc.conf`: `*_en_level`, `*_invert_dir`, `limit_active_low`.
- [ ] Finales de carrera: disparo detiene el eje que avanza y homing en `*_home_dir`.
- [ ] Pull-off (`*_pulloff`) y coordenada 0 tras homing (MIN o recorrido en MAX).
- [ ] Sonda: `probe_pin`, `probe_active_low`, G38.2/G38.3, G10 L2/L20 y `wcs.conf`.
- [ ] Husillo/refrigerante: `spindle_pin`/`spindle_level`, `coolant_pin`/`coolant_level`.
- [ ] Pausa/detener durante archivo (`p`/`q` + Enter).
- [ ] Límites blandos (`soft_limits`) y `require_homing`.

## 2. G-code — códigos pendientes (P1/P2)

Estado actual: G0/G1/G2/G3, G4, G17–G19, G20/G21, G28, G30/G30.1, G38.2–G38.5,
G40/G43.1/G49/G61/G64/G80–G83, G90/G91, G92/G92.1, G94, G98/G99, G53–G59,
G54.1 P0–P20, G10 L2/L20; M0/M1/M2/M3/M4/M5/M6/M7–M11/M18/M30/M61/M84/M98/M99/M114.

- [x] **[P1]** `G49` / `G43.1` (offset de longitud de herramienta). Implementado en
  `src/gcode.cpp`: `WPos = MPos - G5x - G92 - TLO`; `G43.1 Z<offset>` y `G49`.
  - `G43`/`G43.2` requieren tabla de herramientas: devuelven error claro.
- [x] **[P2]** `G30` / `G30.1` (posición segura secundaria persistida en `wcs.conf`).
  - `G28` mantiene el homing físico actual; `G28.1` devuelve error explicativo.
- [x] **[P2]** `G38.4` / `G38.5` (sonda: liberación de contacto) implementados en
  `src/stepper.cpp` (`stepper_probe_move_mm_ex`) y `src/gcode.cpp`.
- [x] **[P2]** `G90.1` / `G91.1` (centro de arco I/J/K absoluto/incremental).
  `G93`/`G95` devuelven error claro (solo G94).
- [ ] **[P2]** `M62`–`M65` (salidas digitales auxiliares configurables) si se agrega hardware.
- [x] **[P2]** Subprogramas `M98 P<n> [L<reps>]` / `M99`: rutinas `O<n> SUB` … `O<n> ENDSUB`
  en el mismo archivo o archivo `<n>.nc`; `M99` regresa. Incluye `M61` (herramienta
  sin pausa) y límite de 79 caracteres por línea (GRBL).
- [x] **[P2]** Variables `#n` con expresiones (`+ - * / MOD`, comparaciones
  `EQ NE LT LE GT GE`, `AND OR NOT`, corchetes `[...]`) y control `O<num> IF/ELSE/ENDIF`.
- [x] **[P2]** `G54.1 P0–P20` (offsets de trabajo paramétricos), guardados en `wcs.conf`.
- [ ] **[P3]** `M56` (parking) y `M56 P1` (estacionar/depositar).

## 3. Movimiento y seguridad (P2)

- [x] **[P2]** Perfil de aceleración/deceleración por bloque (rampa trapezoidal) con
  `start_speed` y `x/y/z_accel` en `cnc.conf`; implementado en
  `stepper_move_linear_mm`.
- [x] **[P2]** Estimación de tiempo de trabajo y avance real en OLED/menú
  (`gcode_parser_get_progress`, `stepper_actual_feed_mm_min`).
- [x] **[P2]** Check de consistencia de configuración al cargar `cnc.conf`
  (`config_validate`: pines 0–27, recorridos > 0, pasos/mm > 0, pines duplicados).
- [x] **[P2]** Homing con aproximacion lenta (locate) tras el pull-off para punto de disparo repetible (`HOMING_LOCATE`).
- [x] **[P3]** Antirrebote (debounce) de finales de carrera: 2 lecturas consecutivas iguales en `limits_read()`.
- [x] **[P3]** Antirrebote (debounce) de la sonda: 2 lecturas consecutivas iguales en `stepper_probe_triggered()` (la sonda simulada no aplica antirrebote).
- [ ] **[P3]** Lectura de finales de carrera desde hilo de tiempo real sin latencia en homing.

## 4. Interfaz y operación (P2/P3)

- [x] **[P2]** OLED: estado (IDLE/RUN/HOLD/ALARM), archivo, línea/total, feed real
  y tiempo restante estimado durante el trabajo.
- [x] **[P2]** Reporte de estado por consola (`<Idle|MPos:...|FS:...>`) al ejecutar,
  en pausa, cada 50 líneas y al terminar; errores con número de línea.
- [x] **[P2]** Menú: pausar/reanudar y cancelar durante la ejecución (`p`/`q`),
  y opción 10 para activar G54–G59 y editar offsets WCS.
- [ ] **[P3]** Guardar más parámetros editables desde el menú (sonda, husillo, refrigerante).
- [x] **[P3]** Log de ejecución en archivo opcional (`--log archivo`): líneas ejecutadas, errores, estop y resultado en `src/gcode.cpp`.

## 5. Pruebas y calidad (P1/P2)

- [x] **[P1]** Pruebas host-side (`make test`) para:
  - parser G-code (modal, arcos, G10/G92/G54–G59, unidades, ciclos, sonda);
  - `config_load`/`config_save` y round-trip de `cnc.conf`;
  - conversión MPos ↔ WPos.
  - Implementado en `tests/test_main.cpp` (153 chequeos). Al probar `G43.1` se
    corrigió el rechazo de palabras de eje sin G0/G1 cuando hay offset TLO.
- [x] **[P2]** Compilar con `-Wall -Wextra` sin avisos en todos los objetivos
  (`make`, `make oled_test`, `make test`).
- [x] **[P2]** Eliminado código muerto: `src/limits.cpp` y `include/limits.h`.
- [x] **[P2]** `docs/HARDWARE.md` actualizado con pines, `cnc.conf` y pasos de deploy.
- [x] **[P3]** Bump de versión en `VERSION` y `--version` al cerrar hitos (1.1.0).
- [ ] **[P3]** Verificar script `scripts/build_remote.sh` / `deploy.sh` con la nueva build (`-pthread`, sin bcm2835).

## 6. Analisis del driver RP2040 (grblHAL) — `tmp/RP2040`

Se reviso `tmp/RP2040` (driver HAL de grblHAL para Raspberry Pi Pico / RP2040).
Nota: en esa copia los subdirectorios `grbl/`, `motors/`, `plugins/`, `spindle/`,
`sdcard/` y `keypad/` estan vacios; solo esta el driver de hardware. Las funciones
del nucleo (planificador, aceleracion, homing, etc.) no estan en esa carpeta.

Que aporta ese driver y que conviene trasladar a este firmware:

- [ ] **[P1]** Generacion de STEP por hardware (PIO en RP2040, `driverPIO.pio`,
  `driver.c` con ajustes `PIO_STEP_ADJ`/`PIO_RATE_ADJ`). En Raspberry Pi no hay PIO,
  pero el concepto es importante: el STEP se genera por software con `ioctl` y
  `sleep` y tiene jitter, lo que causa ruido y vibracion en los motores. Opciones:
  mover la generacion de pulsos a un hilo de tiempo real dedicado o usar un RP2040
  como generador de STEP/DIR. Hecho parcial: `stepper_init` pide prioridad
  `SCHED_FIFO` (`gpio_hal_realtime_thread`) y los pulsos usan espera absoluta.
- [x] **[P1]** Planificador de movimiento con aceleracion/deceleracion (seccion 3:
  rampa trapezoidal con `start_speed` y `x/y/z_accel`).
- [ ] **[P2]** Lectura de finales de carrera y sonda por interrupcion (IRQ) en vez
  de consulta por `ioctl` en cada paso (`pinEnableIRQ` en `pico_cnc.c`/`driver.c`).
  Reduce latencia y tiempo perdido durante homing.
- [ ] **[P2]** Husillo con PWM y direccion (M3/M4/S): `driver_spindles.c` soporta
  PWM, enable y dir. Nuestro firmware hoy solo tiene salida on/off para husillo y
  refrigerante. Implementar solo si el hardware usa variador o modulo PWM.
- [x] **[P2]** Paro de emergencia por hardware (`estop_pin`, `estop_active_low` en
  `cnc.conf`; detiene movimiento, sonda y archivo).
- [ ] **[P2]** Pausa por puerta de seguridad (`safety_door`): pendiente si se cablea
  la entrada.
- [ ] **[P2]** Limites configurables por pin: polaridad, pull-up/pull-down/invertido
  (`gpio_in_cfg` en `pico_cnc.c`). Hoy los finales usan pull-up fijo y polaridad
  global o por eje; se podria hacer por pin en `cnc.conf`.
- [ ] **[P3]** Ejes ganged y auto-square (`X_GANGED`, `Y_GANGED`, `X_AUTO_SQUARE`
  en `my_machine.h`). Util si se agrega un segundo motor en X o Y; no hace falta
  para la maquina actual de 3 ejes y un motor por eje.
- [ ] **[P3]** MPG (volante manual) y teclado I2C (`MPG_ENABLE`, `KEYPAD_ENABLE`).
  Mejora de operacion manual; no es prioridad frente al OLED y el menu actual.
- [ ] **[P3]** Ejecucion desde tarjeta SD, WiFi/Telnet/WebUI, macros y M200 feed
  override (`driver.json`, `SDCARD_ENABLE`, `WEBUI_ENABLE`, `FEED_OVERRIDE_ENABLE`).
  Nuestro firmware lee archivos del sistema de archivos de la Pi y ya tiene
  override desde el menu; sumar red/SD seria comodidad, no necesidad.
- [ ] **[P3]** Soporte Trinamic (TMC2130) y BLTouch: no aplica con drivers TB6600
  y sonda simple. Descartado salvo cambio de hardware.
- [ ] **[P3]** Persistencia en EEPROM/FRAM: no hace falta, `cnc.conf` y `wcs.conf`
  cubren la configuracion.

Resumen: lo de mayor valor de ese codigo es la generacion de pulsos precisa y la
lectura de sensores por interrupcion. Lo demas son funciones de hardware o
extras que solo conviene agregar si se instala el hardware correspondiente.
