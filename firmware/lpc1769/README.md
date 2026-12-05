# Firmware LPC1769 - eje calibrado

Port del controlador de un eje de este repositorio (calibración de dos topes +
intérprete G-code) a un **NXP LPC1769** (ARM Cortex-M3). Sustituye los stubs
del árbol de referencia LPC1769 por una HAL real: reloj, GPIO rápido, Timer0,
UART0 y almacenamiento en flash.

## Mapa de pines

Todos los pines del eje están en el puerto 0 y se cambian en
`include/board.hpp`.

| Función | Pin | Notas |
|---------|-----|-------|
| STEP | P0.4 | Pulso de 2 µs |
| DIR | P0.5 | LOW acerca el eje al sensor derecho |
| ENABLE | P0.6 | Driver activo en LOW |
| Sensor derecho (IR) | P0.7 | Activo en LOW, pull-up interno |
| Final de carrera izquierdo | P0.8 | Activo en LOW, pull-up interno |
| Consola TX / RX | P0.2 / P0.3 | UART0, 115200 8N1 |

El cristal se asume de **12 MHz**: el PLL0 queda en 96 MHz (CCLK) y 24 MHz
(PCLK). Si la placa usa otro cristal hay que ajustar `SystemInit()` en
`src/board.cpp`. La UART0 y el Timer0 usan PCLK/4; el Timer0 entrega 1 µs.

## Compilación

Requiere `arm-none-eabi-g++`:

```bash
sudo apt install gcc-arm-none-eabi
make -C firmware/lpc1769
```

Genera:

- `firmware/lpc1769/build/cnc_lpc1769.elf`
- `firmware/lpc1769/build/cnc_lpc1769.bin`

El linker script `lpc1769.ld` reserva el **sector 29** de la flash
(`0x78000-0x7FFFF`) para la calibración; la imagen termina en `0x77FFF`.

## Flasheo

El LPC1769 se programa por ISP (P2.10 a GND al resetear) con `lpc21isp`, o con
el grabador que use la placa:

```bash
lpc21isp build/cnc_lpc1769.bin /dev/ttyUSB0 115200 12000
```

La velocidad y el puerto dependen del adaptador USB-serie.

## Consola

Al arrancar se leen los límites de la flash y se muestra un prompt `>`.

| Comando | Efecto |
|---------|--------|
| `G28` | Calibra los dos topes, deja el eje en el origen y guarda en flash |
| `G0 X<mm> [F<mm/min>]` | Movimiento rápido con límites suaves |
| `G1 X<mm> [F<mm/min>]` | Igual que `G0` |
| `G90` / `G91` | Posicionamiento absoluto / relativo |
| `G21` | Unidades en milímetros |
| `M114` | Posición actual y recorrido |
| `M18` / `M84` | Desactiva el driver |
| `PROBE` | Nivel crudo de P0.7 y P0.8 |
| `HELP` o `?` | Ayuda |

Sin `steps_per_mm` configurado, `X` se interpreta en pasos y el avance usa
`fast_delay_us`, igual que en la versión Raspberry Pi.

## Calibración y almacenamiento

La secuencia es la misma de `src/engine/StepperAxis.cpp`: búsqueda rápida y
aproximación lenta de cada tope, liberación del sensor, vuelta al tope derecho
y retracción de `release_steps`. El antirrebote exige 5 muestras consecutivas
(eleva el recorrido medido unos pocos pasos respecto del valor teórico).

`machine_limits.cpp` guarda `MachineLimits` con IAP en el sector 29: borra el
sector, escribe una página de 256 bytes con magic y checksum, y la lee al
arrancar. `G28` siempre guarda; en este firmware no existe `--no-save`.

## Diferencias con la versión Raspberry Pi

| Tema | Raspberry Pi | LPC1769 |
|------|--------------|---------|
| GPIO | bcm2835 | registros FIO del LPC1769 |
| Persistencia | `limits.json` | flash, sector 29 (IAP) |
| Consola | CLI con opciones | UART0 y comandos G-code |
| Pantalla | OLED SSD1306 | no incluida |
| Simulación | `make SIM=1` | no incluida (ver nota) |
| Comandos | `--jog`, `--probe`, `--watch`, ... | `PROBE`, G-code |

## Verificación

- `make -C firmware/lpc1769` compila y enlaza sin warnings (GCC ARM 13.2.1);
  texto ~36.9 KB.
- La tabla de vectores queda en `0x00000000` con SP `0x10008000` y Reset en
  `0x00000CBD`.
- La calibración y el intérprete se probaron en el host con una HAL simulada:
  recorrido 604 pasos, origen −45 con el antirrebote, `G0/G1`, `G90/G91` y
  `M114` correctos.

**No se probó en hardware real** en este entorno: no hay LPC1769 conectado.
Antes de usarlo, verificar con `PROBE` la polaridad de los sensores, el sentido
de giro (`DIR`) y que el driver quede desactivado al arrancar.
