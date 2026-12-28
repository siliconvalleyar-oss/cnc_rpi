# SKILLS_RASPI_NC — Controlador Raspberry Pi CNC y ncSender

Notas de la sesión del 28-12-2026. Cubren el problema del gráfico de Z en
ncSender, la convención de coordenadas, los cambios de firmware y el
procedimiento para ejecutar archivos de perforado (drill).

> Estado: los cambios de firmware compilan (`make`). **No** se probaron en la
> Raspberry ni en ncSender real; el diagnóstico del visualizador se hizo leyendo
> el código fuente de ncSender (GitHub `siganberg/ncSender`, rama `main`).

---

## 1. Convención de coordenadas (la clave)

### ncSender dibuja en coordenadas de MÁQUINA

El visualizador de ncSender trabaja con posiciones de máquina:

- `src/NcSender.Client/src/features/toolpath/visualizer/gcode-visualizer.js`:
  - `machinePos = workPos + WCO` (línea ~349 y ~636). El trazado del G-code se
    guarda en coordenadas de máquina.
  - Las cotas de máquina se comprueban con `_axisOutOfBounds(x, y, z)` contra
    `gridBounds`.
- `src/NcSender.Client/src/features/toolpath/GCodeVisualizer.vue`:
  - `zHome` está **fijo en `'max'`** (`updateMachineOrientationFromHomeLocation`
    en `use-app-store.ts`). No hay ajuste de usuario para Z.
  - `computeMachineBounds()` con `zHome = 'max'` da Z de máquina
    **`-z_max_travel` .. `0`**.
  - Traducción: **Z máquina = 0 arriba (home) y −$132 abajo (−250 mm)**.
  - X/Y dependen de "Machine Home Location": home en MIN → `0..+max`; home en
    MAX → `-max..0`.
- `src/NcSender.Server/Connection/CncController.cs`:
  - Lee `MPos` y `WCO` del reporte de estado (formato GRBL).
  - Calcula `WPos = MPos - WCO`.
  - `$132` es el recorrido de Z (`z_max_travel`).

**Conclusión:** sí, el cero de Z debe estar arriba y −250 abajo, pero eso es la
**coordenada de máquina**. La coordenada de trabajo (la del G-code) se elige
aparte con el offset WCO.

### Coordenadas de trabajo (WPos)

```
WPos = MPos - G5x - G92 - TLO        (gcode.cpp: wco())
G5x  = offset guardado en wcs.conf (G54..G59, G54.1 P0..P20)
```

- `G10 L20 P1 Z0`: fija el cero de trabajo en la posición actual
  (`G5x = MPos - G92 - TLO - valor`).
- `G10 L2 P1 Z<valor>`: fija el offset directamente.
- `G92 Z0`: offset temporal.

### Los archivos drill usan Z=0 en la superficie de la PCB

Ejemplo real (`nc_files/gcode_drill_50mm.txt`):

```gcode
G0 Z5        ; retrae: 5 mm ARRIBA de la superficie de la PCB
G1 Z-2.0 F30 ; perfora: 2 mm DENTRO de la PCB
```

Si el cero de trabajo de Z está en el home (arriba de todo), `Z5` queda por
encima del tope y `Z-2` perfora en el aire. Por eso el cero de trabajo de Z
debe fijarse en la **superficie de la PCB**.

---

## 2. Diagnóstico del problema ("el gráfico de Z sale arriba")

Antes del cambio (rama `nc_senser_emule_tb6600_wifi`, commit `56fe526`):

1. `z_home_dir = 1` (Z busca MAX). El homing ponía la posición de máquina en
   `z_max_travel = 250` arriba y 0 abajo (convención al revés que ncSender).
2. `zero_after_home = 1` llamaba a `gcode_set_origin_after_home()`, que ponía
   G54 Z = 250. Así WCO Z = 250.
3. Con `WPos = MPos - 250`, el recorrido de trabajo quedaba `-250..0` (cero
   arriba), pero ncSender esperaba máquina `-250..0`.
4. El visualizador convertía cada punto a "máquina" como `WPos + WCO` →
   248..255. Esos valores caen **fuera** del recuadro `-250..0`: el trazado se
   dibujaba arriba del todo.
5. `Z_CLAMP_MARGIN_MM = 10` en `motion_to()` ocultaba el error de límite
   blando cuando `Z+5` superaba 250 (lo limitaba a 250 en silencio).

X/Y se veían bien porque en el home (MIN) la máquina ya era 0 y WCO ≈ 0.

---

## 3. Cambios de firmware aplicados (commit `4dbe68a`, "configs")

Rama `nc_senser_emule_tb6600_wifi`. Archivos tocados:

| Archivo | Cambio |
|---|---|
| `include/config.h`, `src/config.cpp` | Nueva función `config_axis_mm_range(axis, &lo, &hi)`: home_dir < 0 → `0..+max_travel`; home_dir > 0 → `-max_travel..0`. |
| `src/cnc_limits.cpp` | `limits_homming_axis()`: la coordenada de máquina es **0 en el home** para todos los ejes (igual que GRBL/grblHAL). |
| `src/gcode.cpp` `motion_to()` | Límite blando con el rango de `config_axis_mm_range()`. Se quitó `Z_CLAMP_MARGIN_MM` y el aviso/limitación de Z. |
| `src/gcode.cpp` sonda (G38.x) | Comprobación de recorrido con `config_axis_mm_range()`. |
| `src/gcode.cpp` G30 | Valor por defecto = home de máquina (0,0,0). |
| `src/gcode.cpp` `wcs_load()` | Valida cada offset de `wcs.conf` contra el rango de máquina; si está fuera, lo ignora e imprime aviso (migración de un Z=250 viejo). |
| `src/gcode.cpp` `gcode_set_origin_after_home()` | Solo fija X0 Y0 en la esquina de homing. **Conserva** el offset de Z guardado. |
| `src/stepper.cpp` | El recorte de movimientos (lineales y de sonda) usa `config_axis_mm_range()`. Se eliminó `axis_max_travel()`. |
| `src/menu.cpp` | Comprobación de recorrido en "Ir al origen" con el rango nuevo; mensaje de homing actualizado. |
| `cnc.conf` | Comentarios nuevos sobre `z_home_dir`, `zero_after_home` y `z_max_travel`. |
| `docs/REPORT.md` | Texto de Z actualizado a la convención nueva. |

Otro cambio de la sesión (commit `2804b64`): `nc_files/sample_job.nc` sin `G28`
y con comentarios de que Z5 está sobre la superficie y Z-1 perfora 1 mm.

### Estado después del cambio

- Homing de Z a MAX → `MPos Z = 0` arriba. Recorrido de máquina `-250..0`.
- Homing de X/Y a MIN → `MPos X/Y = 0`. Recorrido `0..+200`.
- Homing completo con `zero_after_home = 1` → G54 X=0, Y=0; Z conserva su
  offset. Si no hay offset guardado, Z de trabajo = Z de máquina: 0 arriba,
  -250 abajo.
- Fijar Z0 en la PCB (opción 5 del menú, `G10 L20 P1 Z0` o pulsado largo en la
  tarjeta Z del DRO de ncSender): WCO Z = MPos Z de la superficie (p. ej. -80).
  Desde ahí: superficie = 0, arriba = +80, abajo = -170.

---

## 4. Configuración en la Raspberry (`cnc.conf`)

Valores recomendados (ya están en el repo):

```ini
z_max_travel = 250   # Z máquina: 0 arriba, -250 abajo
x_home_dir = -1      # X a MIN
y_home_dir = -1      # Y a MIN
z_home_dir = 1       # Z a MAX (arriba)
zero_after_home = 1  # fija X0 Y0 tras homing; Z conserva su origen
soft_limits = 1
```

En ncSender:

- **Settings → General → Machine Home Location** = esquina que coincide con el
  home de X/Y (con X e Y a MIN: `front-left`). Z no se configura: siempre es
  arriba.
- `$132` debe ser el recorrido real de Z (250 en `cnc.conf`).

`wcs.conf` se crea junto al ejecutable (directorio de trabajo). No está en el
repo. Si viene de la versión anterior con G54 Z=250, el firmware nuevo lo
descarta al arrancar. Después hay que volver a fijar Z0 en la superficie.

---

## 5. Procedimiento para ejecutar un archivo drill

1. Instalar el binario nuevo en la Raspberry y reiniciar.
2. Hacer homing (menú opción 2, `$H` o botón Home de ncSender).
3. Bajar Z hasta que la broca toque la superficie de la PCB (jog).
4. Fijar Z0 de trabajo:
   - ncSender: pulsado largo en la tarjeta Z del DRO, o
   - menú opción 5, o
   - `G10 L20 P1 Z0` en la consola.
5. Fijar X0 Y0 igual que antes (opción 5 o pulsado largo en XY).
6. Cargar `gcode_drill_50mm.txt` (no tiene `M6` ni `G28`).
7. Verificar en el visualizador: el trazado debe estar dentro del recuadro,
   cerca de la altura de la PCB (no arriba del todo). `G0 Z5` debe quedar
   dentro del recorrido de máquina.

Si el primer `G0 Z5` devuelve `Limite blando Z: 5.000 (rango -250..0 maq.)`,
falta fijar Z0 en la superficie (paso 3-4).

---

## 6. Verificación y errores comunes

- Compilación: `make` (nativo) → OK, sin errores.
- No probado en hardware ni en ncSender real.
- Cómo comprobar por consola: enviar `?`. Después del homing debe verse
  `MPos` con Z=0; con Z0 en superficie, `WCO` Z ≈ -80 (valor negativo) y `WPos`
  Z=0 cuando la broca toca la PCB.

| Síntoma | Causa | Solución |
|---|---|---|
| Trazado arriba / fuera del recuadro | Z0 de trabajo en el home, no en la PCB | Fijar Z0 en la superficie |
| `Limite blando Z ... rango -250..0` | El G-code pide Z positivo por encima del home | Fijar Z0 en la superficie |
| Tras re-hacer homing se perdió Z0 | `wcs.conf` con offset inválido o `zero_after_home` viejo | Ya no ocurre: Z se conserva; si el offset viejo era 250 se descarta y hay que re-fijar Z0 |
| La sonda falla por límite | Objetivo de sonda fuera del rango de máquina | Revisar `MPos` y el offset de trabajo |
| ncSender dibuja espejado en X/Y | Machine Home Location no coincide con el home real | Poner `front-left` (X,Y a MIN) |

---

## 7. Referencias

- `docs/REPORT.md` — arquitectura y homing del controlador.
- `docs/NCSENDER.md`, `docs/SKILLS_ncSender.md` — protocolo GRBL/ncSender.
- `docs/LEARNINGS.md` — semántica de WPos/WCO y G10/G92.
- ncSender (fuente): `src/NcSender.Client/src/features/toolpath/GCodeVisualizer.vue`,
  `src/NcSender.Client/src/features/toolpath/visualizer/gcode-visualizer.js`,
  `src/NcSender.Client/src/composables/use-app-store.ts`,
  `src/NcSender.Server/Connection/CncController.cs`.
