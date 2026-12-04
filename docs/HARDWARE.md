# Hardware - CNC Controller

## Conexiones GPIO

### Drivers de Motores (Pololu A4988/DRV8825)

| Motor | STEP | DIR | ENABLE |
|-------|------|-----|--------|
| X     | GPIO 17 | GPIO 27 | GPIO 22 |
| Y     | GPIO 23 | GPIO 24 | GPIO 25 |
| Z     | GPIO 5  | GPIO 6  | GPIO 13 |
| A     | GPIO 19 | GPIO 26 | GPIO 16 |
| B     | GPIO 20 | GPIO 21 | GPIO 12 |

### Fines de Carrera (Endstops)

| Eje | Pin BCM |
|-----|---------|
| X   | GPIO 18 |
| Y   | GPIO 15 |
| Z   | GPIO 14 |

### Eje de calibración (implementado)

Eje único con dos sensores, tal como está cableado hoy (ver `include/stepper_axis.hpp`):

| Señal | GPIO BCM | Lógica |
|-------|----------|--------|
| STEP | 20 | Pulso de 2 µs |
| DIR | 21 | LOW = hacia el sensor derecho (el cableado de la bobina invierte el sentido) |
| ENABLE | 26 | LOW = motor activado; se desactiva siempre al salir |
| Sensor derecho (IR) | 4 | LOW = tope detectado (pull-down interno) |
| Final de carrera izquierdo | 19 | LOW = pulsado (pull-up interno) |

Calibración: `sudo ./bin/App` busca ambos topes, aproxima cada borde despacio, informa
en consola y en la OLED en qué paso quedó cada límite, y deja el eje en el origen
(tope derecho, 40 pasos adentro). El resultado se guarda en `limits.json`.

Opciones: `--fast-delay`, `--slow-delay`, `--release`, `--max-steps`, `--steps-mm`,
`--gcode ARCHIVO`, `--invert-dir`, `--left-active-high`, `--right-active-low`,
`--no-save`.

Diagnóstico de cableado (sin mover el eje salvo `--jog`):

| Opción | Para qué sirve |
|--------|----------------|
| `--probe` | Estado lógico y nivel crudo de GPIO4 y GPIO19 |
| `--watch MS` | Muestrea los dos sensores y reporta cada flanco |
| `--pin-test` | Dice si cada pin sigue al pull interno (flotando) o está manejado |
| `--scan-inputs MS` | Barre todos los GPIO para encontrar el pin de un sensor |
| `--jog N` | Mueve N pasos (negativo = izquierda) y muestra los sensores |

### G-code y límites suaves

Al arrancar se lee `limits.json` y el recorrido calibrado limita los movimientos:
X = 0 en el tope derecho y X crece hacia la izquierda hasta `recorrido / steps_per_mm`.

```bash
sudo ./bin/App --steps-mm 80 --gcode pieza.nc   # archivo
sudo ./bin/App --steps-mm 80 --gcode -          # stdin
```

Comandos soportados: `G28` (calibra los dos topes, deja el eje en el origen y
guarda `limits.json`), `G0/G1 X<mm> [F<mm/min>]` (recorta el destino a los
límites suaves), `G90`, `G91`, `G21`, `M114`, `M18/M84`.

Prueba sin hardware: `make clean && make SIM=1 && ./bin/App`.

### Pantalla OLED SSD1306

| Señal | Pin Físico |
|-------|------------|
| SDA   | Pin 3 (GPIO 2) |
| SCL   | Pin 5 (GPIO 3) |
| VCC   | 3.3V |
| GND   | GND |

## Diagrama de Conexión

```
                    Raspberry Pi
                 ┌──────────────┐
                 │              │
    X_STEP  ◄────┤ GPIO 17      │
    X_DIR   ◄────┤ GPIO 27      │
    X_EN    ◄────┤ GPIO 22      │
    X_STOP  ────►┤ GPIO 18      │
                 │              │
    Y_STEP  ◄────┤ GPIO 23      │
    Y_DIR   ◄────┤ GPIO 24      │
    Y_EN    ◄────┤ GPIO 25      │
    Y_STOP  ────►┤ GPIO 15      │
                 │              │
    Z_STEP  ◄────┤ GPIO 5       │
    Z_DIR   ◄────┤ GPIO 6       │
    Z_EN    ◄────┤ GPIO 13      │
    Z_STOP  ────►┤ GPIO 14      │
                 │              │
    A_STEP  ◄────┤ GPIO 19      │
    A_DIR   ◄────┤ GPIO 26      │
    A_EN    ◄────┤ GPIO 16      │
                 │              │
    B_STEP  ◄────┤ GPIO 20      │
    B_DIR   ◄────┤ GPIO 21      │
    B_EN    ◄────┤ GPIO 12      │
                 │              │
    SDA     ◄────┤ GPIO 2 (Pin 3)
    SCL     ◄────┤ GPIO 3 (Pin 5)
                 │              │
                 └──────────────┘
```

## Drivers Pololu A4988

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
| Low | HIGH| Low | 1/4 step |
| HIGH| HIGH| Low | 1/8 step |
| HIGH| HIGH| HIGH| 1/16 step |

## Consideraciones Eléctricas

1. **Alimentación del motor**: Fuente separada para VMOT (8-35V según motor)
2. **Límite de corriente**: Ajustar potenciómetro del driver según motor
3. **Desacoplo**: Condensadores de 100µF en VMOT cerca del driver
4. **Tierra común**: Conectar GND de RPi con GND de drivers

## Habilitar I2C

```bash
sudo raspi-config
# → Interface Options → I2C → Enable
```

Verificar:
```bash
sudo i2cdetect -y 1
```

## Habilitar SPI

```bash
sudo raspi-config
# → Interface Options → SPI → Enable
```
