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
G10 L2/L20; M0/M1/M2/M3/M4/M5/M6/M7–M11/M18/M30/M84/M114.

- [x] **[P1]** `G49` / `G43.1` (offset de longitud de herramienta). Implementado en
  `src/gcode.cpp`: `WPos = MPos - G5x - G92 - TLO`; `G43.1 Z<offset>` y `G49`.
  - `G43`/`G43.2` requieren tabla de herramientas: devuelven error claro.
- [x] **[P2]** `G30` / `G30.1` (posición segura secundaria persistida en `wcs.conf`).
  - `G28` mantiene el homing físico actual; `G28.1` devuelve error explicativo.
- [x] **[P2]** `G38.4` / `G38.5` (sonda: liberación de contacto) implementados en
  `src/stepper.cpp` (`stepper_probe_move_mm_ex`) y `src/gcode.cpp`.
- [ ] **[P2]** `G90.1` / `G91.1` (centro de arco I/J/K absoluto/incremental) y `G93`/`G95` o error claro.
- [ ] **[P2]** `M62`–`M65` (salidas digitales auxiliares configurables) si se agrega hardware.
- [ ] **[P3]** Subprogramas `M98`/`M99`, bucles O-word y variables.
- [ ] **[P3]** `M56` (parking) y `M56 P1` (estacionar/depositar).

## 3. Movimiento y seguridad (P2)

- [ ] **[P2]** Perfil de aceleración/deceleración por bloque (rampa trapezoidal) con
  velocidad de arranque y aceleración por eje en `cnc.conf`; hoy `stepper_move_linear_mm`
  usa velocidad constante y arranca/para en seco.
- [ ] **[P2]** Estimación de tiempo de trabajo y avance real en OLED/menú.
- [ ] **[P2]** Check de consistencia de configuración al cargar `cnc.conf`
  (pines válidos 0–27, recorridos > 0, pasos/mm > 0, pines duplicados).
- [ ] **[P3]** Antirrebote (debounce) de finales de carrera y sonda.
- [ ] **[P3]** Lectura de finales de carrera desde hilo de tiempo real sin latencia en homing.

## 4. Interfaz y operación (P2/P3)

- [ ] **[P2]** OLED: mostrar estado (IDLE/RUN/HOLD/HOME/ALARM), archivo en ejecución,
  número de línea y feed real durante el trabajo.
- [ ] **[P2]** Reporte de estado por consola al ejecutar (`<Idle|MPos:...|FS:...>`)
  estilo grblHAL, más salida de errores con número de línea.
- [ ] **[P2]** Menú: reanudar pausa, cancelar trabajo, seleccionar origen G54–G59
  y editar offsets WCS desde consola.
- [ ] **[P3]** Guardar más parámetros editables desde el menú (sonda, husillo, refrigerante).
- [ ] **[P3]** Log de ejecución en archivo opcional (`--log archivo`).

## 5. Pruebas y calidad (P1/P2)

- [ ] **[P1]** Pruebas host-side (`make test`) para:
  - parser G-code (modal, arcos, G10/G92/G54–G59, unidades, ciclos, sonda);
  - `config_load`/`config_save` y round-trip de `cnc.conf`;
  - conversión MPos ↔ WPos.
- [ ] **[P2]** Compilar con `-Wall -Wextra` sin avisos en todos los objetivos
  (`make`, `make oled_test`, `make test`).
- [ ] **[P2]** Revisar/eliminar código muerto: `src/limits.cpp`, `include/limits.h`
  (excluidos del build) si nadie los usa.
- [ ] **[P2]** Actualizar `docs/HARDWARE.md` con pines reales, `cnc.conf` y pasos de deploy.
- [ ] **[P3]** Bump de versión en `VERSION` y `--version` al cerrar hitos.
- [ ] **[P3]** Verificar script `scripts/build_remote.sh` / `deploy.sh` con la nueva build (`-pthread`, sin bcm2835).
