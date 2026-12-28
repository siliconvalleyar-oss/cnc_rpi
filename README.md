# CNC Controller Raspberry Pi — 3 ejes TB6600 + OLED SSD1306

Firmware para Raspberry Pi (Pi 3/4/5) que controla 3 motores paso a paso TB6600,
lee finales de carrera, muestra la posición en un OLED SSD1306 y ejecuta G-code.




la placa dice 2004_12861F_.pcb  y tiene un conector para la placa el conector va a EXP1

el conector para el display tiene 16 pines .


  exp1-pin1 to VCC +5
  exp1-pin2 to GND
  exp1-pin3 to pin 14 display
  exp1-pin4 to pin 13 display
  exp1-pin5 to pin 12 display
  exp1-pin6 to pin 11 display
  exp1-pin7 to pin 4 display RS
  exp1-pin8 to pin 6 display EN
  exp1-pin9 to sw selector
  exp1-pin10 to beep


  exp1-pin1 to s/conexion
  exp2-pin2 to GND
  exp2-pin3 to reset sw
  exp2-pin4 to
  exp2-pin5 to
  exp2-pin6 to encoder sw a
  exp2-pin7 to
  exp2-pin8 to encoder sw b
  exp2-pin9 to
  exp2-pin10 to




## Características

- **GPIO por `/dev/gpiochip` (uAPI v2)**: sin bcm2835 ni libgpiod. Funciona en Pi 3/4/5.
  El usuario necesita pertenecer al grupo `gpio`.
- **Stepper**: movimiento lineal coordinado (Bresenham), avance configurable,
  feed override (10–200 %), polaridad de ENABLE/DIR configurable y parada
  automática si se activa un final de carrera en el sentido de avance.
- **Homing** Z, X, Y con búsqueda rápida, pull-off configurable y aproximación lenta.
- **OLED** con refresco periódico en hilo aparte: la posición X/Y/Z se ve en vivo
  mientras los motores se mueven.
- **G-code** (RS274/NGC básico, semántica grblHAL):
  - G0/G1 modales, G2/G3 (I/J/K o R, planos G17/18/19), G4, G20/G21, G90/G91.
  - G28 (homing), G30/G30.1 (posición segura), G53, G54–G59, G54.1 P0–P20,
    G92/G92.1, G10 L2/L20.
  - G43.1/G49 (offset de herramienta en Z) y ciclos G80–G83.
  - Subprogramas M98/M99 (`O<n> SUB` … `ENDSUB` o archivo `<n>.nc`), M61.
  - Variables `#n` con expresiones y control `O<num> IF/ELSE/ENDIF`.
  - Límite de 79 caracteres por línea (GRBL).
  - **Sonda G38.2–G38.5** (toque y liberación; pin y polaridad configurables).
  - M0/M1 pausa, M2/M30 fin, M3/M4/M5 husillo, M6 cambio de herramienta,
    M61 seleccionar herramienta sin pausa, M7/M8/M9/M10/M11 refrigerante,
    M18/M84, M114.
  - Durante la ejecución: `p` + Enter pausa/reanuda, `q` + Enter detiene.
- **Configuración** en `cnc.conf` (clave = valor) y cuentas de trabajo G54–G59
  guardadas en `wcs.conf`.

## Cableado (BCM)

| Función | GPIO | Función | GPIO |
|---|---|---|---|
| X STEP/DIR/EN | 8/25/22 | Z STEP/DIR/EN | 21/26/19 |
| X MIN/MAX | 4/27 | Z MIN/MAX | 16/20 |
| Y STEP/DIR/EN | 13/6/5 | Husillo (relé) | 17 (`spindle_pin`) |
| Y MIN/MAX | 23/24 | Refrigerante (relé) | 12 (`coolant_pin`) |
| LCD ST7920 CS/MOSI/SCK | 7 (`LCD_CS_PIN`) /10 (`LCD_MOSI_PIN`) /11 (`LCD_SCK_PIN`) | Sonda (touch) | 18 (`probe_pin`, activo bajo) |
| Encoder A/B/Boton | 9 (`ENCODER_A_PIN`) /2 (`ENCODER_B_PIN`) /3 (`ENCODER_BTN_PIN`) | Buzzer (`beep_pin`) | 0 |
| UART ncSender TX/RX | 14/15 (no usar como GPIO) | | |

Panel RepRapDiscount Full Graphic Smart Controller: el ST7920 va por SPI por
software (GPIO10/11/7) y el encoder por GPIO9/2/3. Desactivar I2C (GPIO2/3) y
dejar `dtparam=spi` desactivado (el CE0 de hardware es GPIO8 = STEP X).

TB6600: `PUL+/DIR+/ENA+` a 5 V (o 3.3 V), `PUL-/DIR-/ENA-` a cada GPIO.
Finales de carrera y sonda: contacto a GND con pull-up interno (activo en bajo).
Husillo y refrigerante: salida on/off, activa en alto por defecto.

## Compilación

```bash
make            # bin/App
make test       # pruebas host-side del parser, config y sonda simulada
make oled_test  # bin/oled_test (prueba aislada del OLED)
make clean
```

Argumentos:

```bash
./bin/App [--version] [--help] [--conf archivo] [--no-home]
```

## Configuración (`cnc.conf`)

Se carga al arrancar y sobreescribe los valores de `include/config.h`.
El menú de consola permite editar y guardar (opción 8 → 5).
Claves principales: pasos/mm, recorridos, `default_feed`, `soft_limits`,
`limit_active_low`, `*_invert_dir`, `*_en_level`, `*_home_dir`, `*_pulloff`,
`spindle_pin`/`spindle_level`, `coolant_pin`/`coolant_level`,
`probe_pin`/`probe_active_low`/`probe_timeout_ms`.

### Sonda de contacto (G38.2/G38.3)

Ejemplo (Z es absoluto en coordenadas de trabajo):

```gcode
G38.2 Z-50 F100   ; toca la pieza o da error si no hay contacto
G38.3 Z-50 F100   ; toca la pieza y no da error si no hay contacto
```

El movimiento se detiene al detectar contacto, respeta el recorrido máximo de
máquina y el timeout `probe_timeout_ms` (por defecto 5000 ms). Informa estado,
eje, posición, pasos y error. Para probar sin hardware, `make test` usa la sonda
simulada (`stepper_probe_sim_enable`).

## Menú de consola

1. Estado / posición (MPos y WPos)
2. Home todos los ejes
3. Home de un eje
4. Jog manual
5. Fijar origen de trabajo (no cambia la posición de máquina)
6. Ir al origen de trabajo
7. Listar / ejecutar archivo G-code
8. Configuración (guardar en `cnc.conf`)
9. Finales de carrera
0. Salir
