# Hardware - CNC Controller

## Conexiones GPIO

### Pines actuales del firmware (3 ejes)

Esta es la configuracion vigente en `include/config.h`. Salvo la OLED, el
numero es el GPIO BCM (no el numero de pin fisico).

|GPIO0   Beep/Buzzer                  Asignado
GPIO1   Encoder selector/Enter       Asignado
GPIO2   Encoder Canal A              Asignado
GPIO3   Encoder Canal B              Asignado
GPIO4   Limite X min                 Asignado
GPIO5   EN Y axis                     Asignado
GPIO6   DIR Y axis                    Asignado
GPIO7   Refrigerante         
GPIO8   PUL X axis                    Asignado
GPIO9   ST7920 CS                     Asignado
GPIO10  ST7920 DATA                   Asignado
GPIO11  ST7920 CLK                    Asignado
GPIO12   husillo Rele
GPIO13  PUL Y axis                    Asignado
GPIO14  UART TXD                      Especial (solo si serial deshabilitado)
GPIO15  UART RXD                      Especial (solo si serial deshabilitado)
GPIO16  Limite Z min                  Asignado
GPIO17  Sonda touch                   Asignado (husillo movido a GPIO18)
GPIO18  Refrigerante
GPIO19  EN Z axis                     Asignado
GPIO20  Limite Z max                  Asignado
GPIO21  PUL Z axis                    Asignado
GPIO22  EN X axis                     Asignado
GPIO23  Limite Y min                  Asignado
GPIO24  Limite Y max                  Asignado
GPIO25  DIR X axis                    Asignado
GPIO26  DIR Z axis                    Asignado
GPIO27  Limite X max                  Asignado

0,Beep/Buzzer
1,Encoder selector/Enter
2,Encoder Canal A
3,Encoder Canal B
4,Limite X min
5,EN Y axis
6,DIR Y axis
7,Refrigerante (NEW)
8,PUL X axis
9,ST7920 CS
10,ST7920 DATA
11,ST7920 CLK
12,Husillo (SPINDLE)
13,PUL Y axis
14,UART TXD,Especial (solo si serial deshabilitado)
15,UART RXD,Especial (solo si serial deshabilitado)
16,Limite Z min
17,Sonda touch  
18,Refrigerante
19,EN Z axis
20,Limite Z max
21,PUL Z axis
22,EN X axis
23,Limite Y min
24,Limite Y max
25,DIR X axis
26,DIR Z axis
27,Limite X max



| Sonda (touch) | entrada | 18 (`probe_pin` en `cnc.conf`, activo bajo con pull-up) |

Polaridades y sentido (en `cnc.conf`, con sus valores por defecto):

| Parametro | Valor por defecto | Significado |
|-----------|-------------------|-------------|
| `*_en_level` | 0 | LOW habilita el TB6600 (activo en bajo) |
| `*_invert_dir` | 0 | 1 invierte el sentido del motor |
| `*_home_dir` | X/Y = -1, Z = +1 | Direccion de homing (X/Y hacia MIN, Z hacia MAX) |
| `limit_active_low` | 0 | Finales NC: sin pulsar leen LOW, pulsados leen HIGH |
| `*_min_active_low` / `*_max_active_low` | -1 | -1 hereda `limit_active_low` |
| `spindle_level` / `coolant_level` | 1 | Nivel que enciende la salida (activo en alto) |
| `beep_level` | 1 | Nivel que activa el beep (activo en alto) |
| `probe_pin` / `probe_active_low` | 18 / 1 | Entrada de sonda touch; `-1` la deshabilita |
| `probe_timeout_ms` | 5000 | Timeout máximo de un palpado G38.2/G38.3 (0 = sin timeout) |
| `start_speed` | 60 | Velocidad de arranque/parada de la rampa (mm/min) |
| `x_accel` / `y_accel` / `z_accel` | 300 | Aceleración por eje (mm/s²) |
| `estop_pin` / `estop_active_low` | -1 / 1 | Entrada de paro de emergencia; `-1` la deshabilita |

El paso a paso usa 200 pasos/vuelta con microstepping 1/16 (3200 pasos/vuelta).
X e Y usan correa GT2 con polea de 20 dientes: 80 pasos/mm. Z usa husillo de
8 mm por vuelta: 400 pasos/mm. Se pueden ajustar en `cnc.conf`
(`x_steps_per_mm`, `y_steps_per_mm`, `z_steps_per_mm`).

### Eje unico (pruebas anteriores, legado)

| Señal | GPIO BCM | Lógica |
|-------|----------|--------|
| STEP | 20 | Pulso de 2 µs |
| DIR | 21 | LOW = hacia el sensor derecho (el cableado de la bobina invierte el sentido) |
| ENABLE | 26 | LOW = motor activado; se desactiva siempre al salir |
| Sensor derecho (IR) | 4 | LOW = tope detectado (pull-down interno) |
| Final de carrera izquierdo | 19 | LOW = pulsado (pull-up interno) |

El sentido y las polaridades se pueden invertir desde el CLI:

| Opción | Para qué sirve |
|--------|----------------|
| `--invert-dir` | Invierte DIR si el eje gira al revés |
| `--left-active-high` | El final de carrera izquierdo activa en HIGH |
| `--right-active-low` | El sensor derecho activa en LOW (ya es el valor por defecto) |

### Calibración

`sudo ./bin/App` ejecuta la calibración en siete fases: búsqueda rápida del
tope derecho, aproximación lenta, liberación, búsqueda y aproximación lenta del
tope izquierdo, vuelta al origen y retracción final. Informa en consola y en la
OLED en qué paso quedó cada límite, deja el eje en el origen (tope derecho,
retraído unos 40-45 pasos: `--release` más el antirrebote) y guarda
`limits.json`. El valor exacto queda en `origen_pasos`.

Opciones: `--fast-delay`, `--slow-delay`, `--release`, `--max-steps`,
`--steps-mm`, `--gcode ARCHIVO`, `--invert-dir`, `--left-active-high`,
`--right-active-low`, `--no-save`.

### Diagnóstico de cableado

No mueven el eje salvo `--jog`:

| Opción | Para qué sirve |
|--------|----------------|
| `--probe` | Estado lógico y nivel crudo de GPIO4 y GPIO19 |
| `--watch MS` | Muestrea los dos sensores y reporta cada flanco |
| `--pin-test` | Dice si cada pin sigue al pull interno (flotando) o está manejado |
| `--scan-inputs MS` | Barre todos los GPIO para encontrar el pin de un sensor |
| `--jog N` | Mueve N pasos (negativo = izquierda) y muestra los sensores |

La prueba del eje en la Raspberry Pi, sin armar nada más, es:

1. **Pinout**: STEP GPIO20, DIR GPIO21, ENABLE GPIO26, sensor derecho GPIO4,
   final izquierdo GPIO19 (tabla de arriba). Con `EN` activo en bajo el motor
   queda libre antes y después de cada prueba.
2. **Sensores en reposo**, sin mover el eje:

   ```bash
   sudo ./bin/App --probe
   #       GPIO4 derecho  : libre (nivel HIGH)
   #       GPIO19 izquierdo: libre (nivel HIGH)
   ```

   Si alguno sale `ACTIVO`, está pulsado o mal cableado. Para ver el cambio de
   nivel al accionarlos a mano, `sudo ./bin/App --watch 5000` informa cada
   flanco con su tiempo.
3. **Sentido de giro y topes**, con recorrido libre por delante:

   ```bash
   sudo ./bin/App --jog 200    # debe acercarse al sensor derecho
   sudo ./bin/App --jog -200   # debe alejarse de él
   ```

   `--jog` informa los sensores cada 1000 pasos y se detiene solo al activarse
   el del sentido del avance. Si el eje gira al revés, añadir `--invert-dir`.
   La prueba usa `--slow-delay` (1500 µs por paso).
4. **Calibración completa**: `sudo ./bin/App --steps-mm 80` (sin `--gcode` ni
   `--jog`). Debe terminar con ambos topes y escribir `limits.json`; un
   "Calibración incompleta" indica un sensor que no se detectó.

### G-code y límites suaves

Al arrancar se lee `limits.json` y el recorrido calibrado limita los
movimientos: X = 0 en el tope derecho y X crece hacia la izquierda hasta
`recorrido / steps_per_mm`.

```bash
sudo ./bin/App --steps-mm 80 --gcode pieza.nc   # archivo
sudo ./bin/App --steps-mm 80 --gcode -          # stdin
```

Comandos soportados: `G28` (calibra los dos topes, deja el eje en el origen y
guarda `limits.json`), `G0/G1 X<mm> [F<mm/min>]` (recorta el destino a los
límites suaves), `G90`, `G91`, `G21`, `M114`, `M18/M84`. Sin calibración válida,
`G0/G1` se rechazan hasta ejecutar `G28`.

Prueba sin hardware: `make clean && make SIM=1 && ./bin/App`.

### Pantalla OLED SSD1306

| Señal | Pin Físico |
|-------|------------|
| SDA   | Pin 3 (GPIO 2) |
| SCL   | Pin 5 (GPIO 3) |
| VCC   | 3.3V |
| GND   | GND |

Dirección I2C: `0x3C`. Si la pantalla no responde, el programa sigue
funcionando solo con la salida de consola.

## Prueba en placa del LPC1769: PROBE y G28

Esta sección aplica al firmware `firmware/lpc1769` (ver también su
`README.md`). Los pines cambian respecto de la Raspberry Pi:

| Señal | LPC1769 |
|-------|---------|
| STEP / DIR / ENABLE | P0.4 / P0.5 / P0.6 |
| Sensor derecho | P0.7 |
| Final de carrera izquierdo | P0.8 |
| Consola UART0 | P0.2 (TX) / P0.3 (RX), 115200 8N1 |

### Conexión del adaptador USB-serie

La consola es UART0 a 115200 8N1, sin paridad ni control de flujo. El
adaptador debe trabajar a **3.3 V**: el LPC1769 no tolera 5 V en sus pines.

| Adaptador USB-serie | LPC1769 | Notas |
|---------------------|---------|-------|
| TX | P0.3 (RXD0) | TX del adaptador al RX de la placa |
| RX | P0.2 (TXD0) | RX del adaptador al TX de la placa (cruzar) |
| GND | GND | **imprescindible**: referencia común también con el driver |
| 3V3 / VCC | 3.3 V (opcional) | solo si el adaptador alimenta la lógica; si la placa ya tiene fuente, dejar sin conectar |
| 5V | no conectar | 5 V en P0.2/P0.3 daña el microcontrolador |

Si la consola no muestra nada, el fallo habitual es no cruzar TX/RX o no unir
GND. Con el adaptador en `/dev/ttyUSB0`, abrir la consola con
`screen /dev/ttyUSB0 115200` (`Ctrl-A K` para salir) y no dejar otro terminal
ocupando el puerto mientras se flashea.

### Jumper de ISP (P2.10)

El bootloader serie del LPC1769 solo se activa si **P2.10 está a GND en el
instante del reset**. P2.10 tiene pull-up interno, así que basta un jumper o
un cable a GND:

| Momento | P2.10 | RESET |
|---------|-------|-------|
| Grabar por ISP | a GND (jumper puesto) | pulsar y soltar antes de que `lpc21isp` sincronice |
| Ejecutar el firmware | libre (jumper retirado) | pulsar para arrancar |

Tras grabar hay que **retirar el jumper y resetear**; si se queda puesto el
firmware no arranca y no aparece el banner `CNC Controller v...`. `lpc21isp`
sincroniza con la placa ya en modo ISP o pide el reset al empezar; el script
espera la confirmación antes de lanzarlo.

### Antes de empezar

1. Driver y motor alimentados (VMOT 8-35 V) con **GND común** con la placa;
   el firmware arranca con `ENABLE` en alto, así que el motor queda libre.
2. Recorrido del eje libre de obstáculos: `G28` mueve hasta los dos topes.
3. Adaptador USB-serie conectado (P0.2/P0.3) y ningún terminal ocupando el
   puerto.

### 1. Flasheo

Programar con el jumper de ISP (**P2.10 a GND al resetear**) y retirarlo
después:

```bash
make -C firmware/lpc1769                       # genera build/cnc_lpc1769.bin
make -C firmware/lpc1769 flash-test            # flashea y prueba todo
# o solo el flasheo manual:
lpc21isp firmware/lpc1769/build/cnc_lpc1769.bin /dev/ttyUSB0 115200 12000
```

Usar el `.bin` (lleva el checksum de arranque), no el `.elf`. Si no aparece el
banner `CNC Controller v...`, revisar el cableado del adaptador (TX/RX
cruzados, GND común) y que el jumper de ISP esté retirado.

### 2. PROBE: comprobar los sensores

Abrir la consola a 115200 (`screen /dev/ttyUSB0 115200`, `Ctrl-A K` para salir)
y enviar `PROBE`. La salida esperada con el eje entre los dos topes es:

```
      P0.7 derecho  : libre (nivel HIGH)
      P0.8 izquierdo: libre (nivel HIGH)
      UART: 0 caracteres descartados
```

Lectura de los resultados:

| Salida | Significado |
|--------|-------------|
| `libre` / `HIGH` | Correcto en reposo |
| `ACTIVO` / `LOW` | El tope está pulsado o el sensor está mal cableado; si el eje no lo toca, revisar el cableado antes de mover |
| Un solo sensor responde | Revisar el otro pin (P0.7 o P0.8) y su pull-up |
| `UART: N caracteres descartados` con N > 0 | Se saturó el buffer de 256 B; el valor no debe crecer en una prueba normal |

Pulsar a mano cada tope y repetir `PROBE` para confirmar que el nivel cambia:
P0.7 y P0.8 deben pasar de `HIGH` a `LOW` al accionarlos.

### 3. G28: calibrar los dos topes

Enviar `G28`. El eje busca primero el tope derecho, retrocede, busca el
izquierdo, vuelve al origen y se retrae unos pasos. En consola aparecen las
fases con el número de pasos y al final:

```
G28: origen en el paso -45, recorrido 604 pasos.
```

Comprobar en ese momento:

- El eje queda **retraído del tope derecho**, sin forzar, y los dos sensores
  libres (`PROBE` de nuevo, ambos `HIGH`).
- `M114` informa la misma posición que dejó `G28` (`paso -45` en el ejemplo).
- `G0 X10` se mueve hacia la izquierda y se detiene en los límites suaves;
  en el LPC1769 `X` va en pasos mientras no haya `steps_per_mm` configurado.
  `M18`/`M84` libera el motor.

#### Tabla de referencia de la calibración

Valores de referencia medidos en el host con la calibración simulada
(`--release 40`, antirrebote de 5 muestras):

| Magnitud | Valor de referencia |
|----------|---------------------|
| Recorrido entre topes (`travel_steps`) | 604 pasos |
| Origen tras `G28` (`origen_paso`) | −45 pasos |
| Tope izquierdo (`left_step`) | −604 pasos |
| Retracción del origen | 40 pasos + 5 del antirrebote |

En placa el recorrido depende de la mecánica: se acepta una diferencia de unos
±10 pasos, que es la tolerancia con la que el script contrasta el recorrido y
el origen medidos con esta tabla (`--travel-tolerance`, por defecto 10 pasos;
los valores de referencia se cambian con `--expected-travel` y
`--expected-origin`). Si difiere más del 10 %, revisar rozamiento, corriente
del driver o pasos perdidos. Conversión a milímetros con `steps_per_mm`:

| `steps_per_mm` | Recorrido (mm) | Origen (mm) |
|----------------|----------------|-------------|
| 80 | 7.55 | 0.56 |
| 100 | 6.04 | 0.45 |
| 160 | 3.78 | 0.28 |
| 200 | 3.02 | 0.23 |
| 400 | 1.51 | 0.11 |

`recorrido_mm = travel_steps / steps_per_mm` y `origen_mm = |origen_paso| /
steps_per_mm` (X = 0 en el tope derecho). En el LPC1769 `steps_per_mm` solo
llega desde la flash, así que la consola informa en pasos salvo que ya exista
una calibración con milímetros.

### 4. Persistencia de la calibración

El arranque muestra la versión y la calibración en una sola línea, que es la
que lee el script de prueba. Pulsar RESET y comprobar que conserva los valores:

```
CNC Controller v1.1.0-lpc1769 (LPC1769): recorrido 604 pasos, origen -45 pasos
```

Si en su lugar aparece `CNC Controller v...: sin calibración en flash; ejecute
G28`, el guardado falló: el sector 29 (`0x78000`) debe estar fuera de la imagen
y el guardado ocurre al final de cada `G28`.

### 5. Prueba automática

El script hace los pasos 1 a 4 y devuelve un código de salida utilizable en
CI o en un banco de pruebas:

```bash
make -C firmware/lpc1769 flash-test
# equivalente a: scripts/flash_and_test.py --build --home --persist

# si la mecánica da otro recorrido, ajustar la referencia o la tolerancia:
./firmware/lpc1769/scripts/flash_and_test.py --home \
    --expected-travel 620 --travel-tolerance 15
# también se puede desactivar la comparación (solo avisa):
./firmware/lpc1769/scripts/flash_and_test.py --home --expected-travel 0
```

Tras `G28` el script compara el recorrido (604) y el origen (−45) con la tabla
de referencia usando la misma tolerancia (±10): informa `[ OK ] recorrido N
pasos dentro de la referencia` y `[ OK ] origen N pasos dentro de la
referencia`, o falla con la diferencia medida. `--expected-travel`,
`--expected-origin` y `--travel-tolerance` son la referencia de recorrido,
la de origen y la tolerancia en pasos.

| Código | Significado |
|--------|-------------|
| 0 | Línea de arranque, `PROBE`, `G28`, recorrido y origen dentro de tolerancia, `M114` y persistencia correctos |
| 1 | Fallo de prueba (sin arranque, sensor ausente, `G28` incompleto, recorrido u origen fuera de tolerancia, posición o flash distinta) |
| 2 | Entorno incompleto: falta `lpc21isp`/`pyserial`, el `.bin` o el puerto serie |

### Fallos típicos

| Síntoma | Causa probable |
|---------|----------------|
| No llega el banner | Jumper de ISP puesto, `.elf` flasheado sin checksum, TX/RX sin cruzar, GND sin unir, puerto equivocado, otra consola abierta |
| `lpc21isp` no sincroniza | P2.10 no estaba a GND al resetear, adaptador a 5 V o puerto ocupado |
| Recorrido fuera de tolerancia | Mecánica distinta (ajustar `--expected-travel`/`--travel-tolerance`) o pasos perdidos por rozamiento/corriente |
| Origen fuera de tolerancia | Retracción tras `G28` distinta o pasos perdidos: ajustar `--expected-origin` o revisar el driver |
| `G28` no termina | Driver sin VMOT, motor desconectado o sensor que nunca se activa |
| `G28: calibración incompleta` | Un tope no se detectó: revisar `PROBE` y el cableado |
| El eje gira al revés | Sentido de la bobina o cableado de `DIR` (P0.5): invertir una fase del motor |
| El eje choca con el tope y sigue | Polaridad del sensor invertida: comprobar que pasa a `LOW` al pulsarlo |
| Recorrido mucho menor al esperado | Rozamiento o pasos perdidos por corriente baja del driver |

## Driver Pololu A4988 / DRV8825

Conexión del driver al eje:

| Driver | Raspberry Pi |
|--------|--------------|
| STEP | GPIO 20 |
| DIR | GPIO 21 |
| EN | GPIO 26 |
| GND | GND |
| VDD | 3.3V |
| VMOT | Fuente del motor (8-35V) |

`EN` es activo en bajo: el firmware lo deja en alto (motor libre) al arrancar y
al salir, y lo baja mientras mueve.

### Pines del Driver

```
┌─────────────────────────────┐
│         A4988               │
│  ┌─────────────────────┐   │
│  │ VMOT  ─┬─ GND       │   │  ← Alimentación motor (8-35V)
│  │ 2B    ─┼─ 2A        │   │  ← Bobina motor (polo B)
│  │ 1A    ─┼─ 1B        │   │  ← Bobina motor (polo A)
│  │ VDD   ─┼─ GND       │   │  ← Alimentación lógica (3.3-5V)
│  │ DIR   ─┼─ STEP      │   │  ← Señales de control
│  │ RST   ─┼─ SLP       │   │  ← Reset y Sleep (juntar)
│  │ MS1   ─┼─ MS2  MS3  │   │  ← Microstepping
│  │ EN    │             │   │  ← Enable (activo bajo)
│  └─────────────────────┘   │
└─────────────────────────────┘
```

### Configuración Microstepping

| MS1 | MS2 | MS3 | Resolución |
|-----|-----|-----|------------|
| Low | Low | Low | Full step |
| HIGH| Low | Low | 1/2 step |
| LOW | HIGH| Low | 1/4 step |
| HIGH| HIGH| Low | 1/8 step |
| HIGH| HIGH| HIGH| 1/16 step |

## Consideraciones Eléctricas

1. **Alimentación del motor**: fuente separada para VMOT (8-35V según motor)
2. **Límite de corriente**: ajustar potenciómetro del driver según motor
3. **Desacoplo**: condensadores de 100µF en VMOT cerca del driver
4. **Tierra común**: conectar GND de RPi con GND de drivers

## Habilitar I2C

```bash
sudo raspi-config
# → Interface Options → I2C → Enable
```

Verificar:

```bash
sudo i2cdetect -y 1
```

## Compilar y desplegar

```bash
make clean && make          # compila bin/App en la Raspberry Pi
make test                   # pruebas host-side (sin GPIO)
make oled_test              # prueba aislada de la OLED
sudo ./bin/App              # ejecuta (necesita acceso a GPIO/I2C)
```

Para compilar en un PC y copiar a la Raspberry Pi:

```bash
make crossover64            # o crossover32 segun la Pi
./scripts/deploy.sh         # copia bin/App por scp (requiere SSHPASS)
./scripts/build_remote.sh   # o compila directo en la Pi (git pull + make)
```

La configuración se lee de `cnc.conf` en el directorio de ejecución. Si no
existe, se usan los valores por defecto de `include/config.h`. Al cargar se
revisan pines (0–27), recorridos, pasos/mm y pines duplicados; los problemas se
informan con `AVISO cnc.conf: ...`.
