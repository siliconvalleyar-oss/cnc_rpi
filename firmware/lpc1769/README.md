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

El `.bin` recibe automáticamente el **checksum de arranque** del LPC176x en
`0x1C` (complemento a 2 de las palabras 0-6, para que la suma de las primeras
8 sea 0). Sin ese valor el bootloader entra en modo ISP y no ejecuta el
firmware. El `.elf` no se parchea: usar el `.bin` para flashear.

## Flasheo

El LPC1769 se programa por ISP (P2.10 a GND al resetear) con `lpc21isp`, o con
el grabador que use la placa:

```bash
lpc21isp build/cnc_lpc1769.bin /dev/ttyUSB0 115200 12000
```

La velocidad y el puerto dependen del adaptador USB-serie (ver el cableado
TX/RX, GND y el jumper en `docs/HARDWARE.md`). Si se usa el `.elf` con un
grabador que no recalcule el checksum, el LPC1769 puede quedarse en modo ISP:
flashear el `.bin`.

## Flasheo y prueba automática

`scripts/flash_and_test.py` hace el flasheo y la prueba completa por la
consola, sin intervención más allá del jumper de ISP y el RESET final.
Requiere `lpc21isp` y `pyserial`:

```bash
sudo apt install lpc21isp
pip install pyserial

make -C firmware/lpc1769 flash-test        # equivale a --build --home --persist
# o, paso a paso:
cd firmware/lpc1769
./scripts/flash_and_test.py --build --home --persist
```

El script:

1. Compila (con `--build`), localiza el `.bin`, comprueba el checksum de
   arranque y autodetecta `/dev/ttyUSB*` o `/dev/ttyACM*` (o `--port`).
2. Programa con `lpc21isp`; pide confirmación cuando la placa ya está en modo
   ISP (omitir con `--yes`).
3. Espera la línea de arranque `CNC Controller v...: recorrido ... pasos,
   origen ... pasos` (versión y flash juntas) y ejecuta `PROBE`, exigiendo las
   líneas de **P0.7** y **P0.8** con su nivel crudo, y avisa si el contador
   de caracteres descartados por la UART no es 0.
4. Con `--home` ejecuta `G28` (mueve el eje), contrasta el recorrido medido con
   la tabla de referencia (604 pasos por defecto, `--expected-travel`, con
   `--travel-tolerance` pasos de margen), comprueba el origen y valida que
   `M114` coincida con el paso de origen.
5. Con `--persist` pide pulsar RESET y exige que la línea de arranque conserve
   el mismo recorrido y origen.

Códigos de salida: `0` correcto, `1` fallo de prueba, `2` entorno incompleto
(falta herramienta, puerto o binario). Opciones útiles: `--no-flash` para
probar un firmware ya grabado, `--timeout` para calibrar el tiempo de `G28`,
`--expected-travel` y `--travel-tolerance` para ajustar la referencia del
recorrido (`--expected-travel 0` desactiva la comparación), `--check` para
revisar herramientas/puerto sin tocar la placa y `--selftest` para validar los
parsers con salidas de ejemplo.

> `G28` y `--home` mueven el eje hasta los topes: el script avisa antes de
> empezar, pero hay que dejar el recorrido libre antes de lanzarlo.

## Consola

Al arrancar se leen los límites de la flash y se imprime una única línea con la
versión y la calibración guardada, seguida del prompt `>`:

```
CNC Controller v1.1.0-lpc1769 (LPC1769): recorrido 604 pasos, origen -45 pasos
```

Sin calibración válida la misma línea termina en `sin calibración en flash;
ejecute G28`. El script de prueba parsea esa línea para conocer versión y
flash.

La recepción usa la interrupción de UART0 (IRQ 5) y un buffer circular de
256 bytes, así que se pueden escribir comandos mientras el eje se mueve o
durante `G28`; las líneas se ejecutan al terminar el comando actual. Si se
superan los 256 bytes, se descartan los caracteres nuevos y se cuentan: `PROBE`
muestra el total (`UART: N caracteres descartados`), que se puede comparar
antes y después de un movimiento largo. El guardado en
flash desactiva las interrupciones durante el borrado/escritura del sector,
por lo que lo tecleado en ese breve intervalo puede perderse.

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
| Consola | CLI con opciones | UART0, recepción por interrupción |
| Pantalla | OLED SSD1306 | no incluida |
| Simulación | `make SIM=1` | no incluida (ver nota) |
| Comandos | `--jog`, `--probe`, `--watch`, ... | `PROBE`, G-code |

## Verificación

- `make -C firmware/lpc1769` compila y enlaza sin warnings (GCC ARM 13.2.1);
  texto ~37.1 KB y bss ~1.1 KB (incluye el buffer de recepción de 256 B).
- La tabla de vectores queda en `0x00000000` con SP `0x10008000`, Reset en
  `0x00000D7D`, UART0 en el offset `0x54` (IRQ 5) y checksum válido en `0x1C`
  (suma de las 8 primeras palabras = 0).
- La calibración y el intérprete se probaron en el host con una HAL simulada:
  recorrido 604 pasos, origen −45 con el antirrebote, `G0/G1`, `G90/G91` y
  `M114` correctos.
- `scripts/flash_and_test.py` se validó contra un firmware simulado en un
  pseudo-terminal (`--no-flash`): línea de arranque, `PROBE`, `G28`, `M114` y
  persistencia, el recorrido dentro y fuera de tolerancia (código 1) y el caso
  de `G28` incompleto. La ruta de `lpc21isp` solo se ejecuta con placa
  conectada.

**No se probó en hardware real** en este entorno: no hay LPC1769 conectado.
Antes de usarlo, verificar con `PROBE` la polaridad de los sensores, el sentido
de giro (`DIR`) y que el driver quede desactivado al arrancar.
