# Aprendizajes del Proyecto

## Lecciones Aprendidas

### 1. Gestión de GPIO

El acceso directo a GPIO mediante bcm2835 requiere:
- Permisos de root para `/dev/mem`
- Comprensión de registros de hardware
- Manejo cuidadoso de memoria mapeada

### 2. Control de Motores Paso a Paso

Consideraciones importantes:
- Los pulsos STEP necesitan duración mínima (1µs para A4988)
- La dirección debe establecerse antes del pulso
- El enable es activo bajo en la mayoría de drivers

### 3. Interpolación Lineal

El algoritmo de Bresenham:
- Funciona con enteros, evitando punto flotante
- Distribuye pasos uniformemente entre ejes
- Es determinista y predecible

### 4. Almacenamiento de Estado

Es crucial mantener:
- Posición actual en pasos
- Estado de homing
- Configuración de feed rate
- Modo de posicionamiento (absoluto/incremental)

### 5. C++ en Entornos Embebidos

Buenas prácticas:
- `unique_ptr` para gestión automática de memoria
- RAII para recursos de hardware
- Headers organizados por funcionalidad
- Namespace para evitar colisiones

## Decisiones de Diseño

### ¿Por qué bcm2835 y no WiringPi?
- bcm2835 es más estable y mantenido
- Acceso directo a registros
- Mejor documentación de bajo nivel

### ¿Por qué C++17?
- Mejor soporte para smart pointers
- Mejoras en constexpr
- Features modernas sin overhead

### ¿Por qué no ROS?
- Overhead innecesario para control directo
- Simplicidad de despliegue
- Menor uso de recursos

---

## Aprendizajes de grblHAL LPC176x (`CNC_Firmware/LPC176x`)

Fuente: documentación `docs/*.md` y núcleo `src/grbl/` (gcode.c, probe.h, tool_change.c, settings.h).

### 1. Orden de offsets de coordenadas
grblHAL define la posición de trabajo como:

```
WPos = MPos - G5x - G92 - TLO
```

- `TLO` es el offset de longitud de herramienta (`G43.1 Z<offset>`, `G49` lo cancela).
- Por eso `G10 L20` y `G92` deben restar también el `TLO`:
  - `G10 L20`: `G5x = MPos - G92 - TLO - WPos`
  - `G92`: `G92 = MPos - G5x - TLO - WPos`
- En grblHAL `G43` usa la tabla de herramientas de la EEPROM; si no hay tabla,
  `G43.1` es el comando directo y `G49` cancela.
- grblHAL limpia el `TLO` al completar el homing (`tool_change.c`).

### 2. Sonda G38.2–G38.5
- `G38.2`: espera activación; da error si no toca.
- `G38.3`: espera activación; no da error si no toca.
- `G38.4`: espera liberación (la sonda arranca activa); error si no se libera.
- `G38.5`: espera liberación; sin error si no se libera.
- La sonda se configura con pin, polaridad y modo de interrupción
  (`IRQ_Mode_Falling/Rising/Change`). En Raspberry Pi se lee el nivel con
  `gpio_hal_read_raw` dentro del bucle de paso, como ya hacíamos.

### 3. Posiciones guardadas y despegue de sonda
- grblHAL guarda G28/G30 en almacenamiento no volátil (`settings_write_coord_data`).
- `G10` y `G28.1`/`G30.1` guardan datos en EEPROM; aquí equivalen a `wcs.conf`.
- El cambio de herramienta con sonda (`tool_change.c`) sube Z a home, mide con
  la sonda y aplica offset dinámico. Queda como idea para el futuro.

### 4. Otras capacidades del firmware profesional
- Planificador con aceleración y `junction_deviation` (rampas trapezoidales).
- Overrides en tiempo real: avance, rápido y husillo.
- Reporte de estado tipo `<Idle|MPos:...|FS:...>` y códigos de error normalizados.
- Líneas de arranque (`$N`) y ajustes `$` persistentes.
- Límites duros por polling/interrupción, homing configurable, ejes ganged/auto-square.
- Salidas/entradas auxiliares (M62–M65) para pick & place, succión, pinzas.
- `M6` manual con retracción segura y pausa.
- `G38.4/G38.5` y `G43.1/G49` ya portados a este proyecto (ver `src/gcode.cpp`).

### 5. Decisiones tomadas para este proyecto
- `G28` mantiene el homing físico actual (más seguro para la máquina TB6600);
  `G30.1` guarda una posición segura y `G30` va a ella (por defecto, la esquina
  de homing según `*_home_dir`).
- `G43.1/G49` son modales en memoria (se pierden al reiniciar, como en grblHAL
  al hacer reset); no se persisten en `wcs.conf`.
