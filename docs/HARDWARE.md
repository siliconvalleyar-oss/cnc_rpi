# Hardware - CNC Controller

## Conexiones GPIO

### Eje (implementado)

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
retraído unos 41 pasos con la calibración de referencia) y guarda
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
