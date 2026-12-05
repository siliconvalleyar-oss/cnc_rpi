# CNC Controller for Raspberry Pi

## Descripción

Controlador de **un eje CNC** para Raspberry Pi basado en la librería bcm2835.
Gestiona un driver Pololu (A4988/DRV8825), calibra el eje contra dos fines de
carrera (sensor IR derecho en GPIO4 y final de carrera izquierdo en GPIO19),
limita los movimientos al recorrido calibrado y ejecuta G-code desde un archivo
o por la entrada estándar. El estado se muestra en consola y en una pantalla
OLED SSD1306 por I2C.

## Características

- **Calibración de dos topes**: búsqueda rápida, aproximación lenta de cada
  borde, origen repetible y resultado guardado en `limits.json`.
- **Límites suaves**: G0/G1 se recortan al recorrido calibrado.
- **Intérprete G-code**: G28, G0, G1, G90, G91, G21, M114 y M18/M84.
- **Driver Pololu**: A4988/DRV8825, enable activo en bajo y pulso STEP de 2 µs.
- **OLED SSD1306** por I2C (opcional: si no responde, la consola sigue igual).
- **Diagnóstico de cableado**: `--probe`, `--watch`, `--pin-test`,
  `--scan-inputs` y `--jog`.
- **Simulación en PC**: `make SIM=1` compila sin GPIO ni bcm2835.

## Requisitos

- Raspberry Pi (cualquier modelo con GPIO)
- Raspberry Pi OS (basado en Debian)
- Librería bcm2835
- g++ con soporte C++17 y make
- I2C habilitado (solo para la OLED)
- Permisos de root (`sudo`) para acceder a `/dev/mem`

## Instalación de dependencias

```bash
sudo ./scripts/install_deps.sh
```

El script instala las herramientas de compilación, la librería bcm2835 e
`i2c-tools`, y habilita I2C. Si se habilita una interfaz, hay que reiniciar.

## Compilación

```bash
make          # Raspberry Pi (enlaza con bcm2835)
make SIM=1    # PC, sin hardware: lógica del eje y calibración simuladas
```

El binario se genera en `bin/App`.

### Compilación cruzada

El Makefile no fuerza `-march`/`-mfloat-abi`: usa el compilador nativo por
defecto. Para compilar desde un PC para la Raspberry Pi, hay que pasar el
cross-compiler y los flags del destino con `CXX` y `ARCH_FLAGS`:

```bash
# Raspberry Pi de 32 bits (armhf)
make CXX=arm-linux-gnueabihf-g++ \
     ARCH_FLAGS="-march=armv7-a -mfpu=vfpv3-d16 -mfloat-abi=hard"

# Raspberry Pi de 64 bits (aarch64)
make CXX=aarch64-linux-gnu-g++ ARCH_FLAGS="-march=armv8-a"
```

El enlazado necesita `libbcm2835` para la arquitectura destino en el sysroot
del cross-compiler. `ARCH_FLAGS` también admite `-march=native` en una
compilación nativa; si se omite, el compilador elige su CPU por defecto.

### Firmware LPC1769

El mismo eje calibrado también puede ejecutarse en un LPC1769 (Cortex-M3), con
UART0 como consola y la calibración guardada en flash en lugar de
`limits.json`:

```bash
make -C firmware/lpc1769
```

Requiere `arm-none-eabi-g++`. Instrucciones, pinout y limitaciones en
[firmware/lpc1769/README.md](firmware/lpc1769/README.md).

```bash
make clean      # Elimina archivos objeto
make distclean  # Elimina archivos objeto y binario
make install    # Copia el binario a /usr/local/bin (requiere sudo)
```

## Uso

```bash
# Calibra el eje, guarda limits.json y deja el driver apagado al salir
sudo ./bin/App

# Muestra la versión o la ayuda
./bin/App --version
./bin/App --help

# Diagnóstico de sensores, sin mover el eje
sudo ./bin/App --probe
sudo ./bin/App --watch 5000

# Mueve N pasos (negativo = hacia la izquierda)
sudo ./bin/App --jog 200

# Ejecuta G-code desde un archivo o desde stdin
sudo ./bin/App --steps-mm 80 --gcode pieza.nc
sudo ./bin/App --steps-mm 80 --gcode -
```

No hay prompt interactivo: el G-code se envía con `--gcode ARCHIVO` o por la
entrada estándar con `--gcode -`. Los comandos no soportados se rechazan y el
programa continúa con la siguiente línea.

### Opciones

| Opción | Descripción | Valor por defecto |
|--------|-------------|-------------------|
| `--fast-delay US` | Retardo por paso en la búsqueda rápida | 400 |
| `--slow-delay US` | Retardo por paso en la aproximación fina | 1500 |
| `--release PASOS` | Retracción para liberar un sensor | 40 |
| `--max-steps N` | Tope de pasos por sentido | 60000 |
| `--steps-mm N` | Pasos por mm; 0 = trabajar en pasos | 0 |
| `--gcode ARCHIVO` | Ejecuta G-code; `-` = stdin | — |
| `--invert-dir` | Invierte DIR si el eje gira al revés | — |
| `--left-active-high` | Final de carrera izquierdo activo en HIGH | — |
| `--right-active-low` | Sensor derecho activo en LOW (ya es el valor por defecto) | — |
| `--probe` | Estado y nivel crudo de GPIO4 y GPIO19 | — |
| `--watch MS` | Muestrea los sensores y reporta cada flanco | — |
| `--scan-inputs MS` | Barre los GPIO para ubicar cada sensor | — |
| `--pin-test` | Revisa si GPIO4/GPIO19 tienen algo conectado | — |
| `--jog N` | Mueve N pasos (negativo = izquierda) y muestra los sensores | — |
| `--no-save` | No escribe `limits.json` (también en G28) | — |
| `--version` / `--help` | Versión o ayuda | — |

## G-code soportado

| Comando | Efecto |
|---------|--------|
| `G28` | Calibra los dos topes, deja el eje en el origen y guarda `limits.json` (salvo `--no-save`) |
| `G0 X<mm> [F<mm/min>]` | Movimiento rápido con límites suaves |
| `G1 X<mm> [F<mm/min>]` | Movimiento lineal con límites suaves |
| `G90` / `G91` | Posicionamiento absoluto / relativo |
| `G21` | Unidades en milímetros |
| `M114` | Informa la posición actual |
| `M18` / `M84` | Desactiva el motor |

Se admiten comentarios con `;` y entre paréntesis. Las palabras no reconocidas
en una línea soportada se ignoran; un comando desconocido se rechaza.

### Coordenadas y límites

- **X = 0** está en el tope derecho y **X crece hacia la izquierda**.
- El recorrido útil es la distancia entre ambos topes, en pasos o en mm según
  `steps_per_mm`.
- Tras `G28` el eje queda aparcado **unos pasos a la izquierda** del tope
  derecho (≈41 pasos con la calibración de referencia), con los dos sensores
  libres. El valor exacto queda en `origen_pasos` de `limits.json`.
- Sin calibración válida, `G0/G1` se rechazan hasta ejecutar `G28`.

Ejemplo de `limits.json`:

```json
{
    "version": "1.1.0",
    "calibrado": true,
    "origen": "derecho",
    "tope_derecho": 0,
    "tope_izquierdo": -600,
    "recorrido": 600,
    "origen_pasos": -41,
    "steps_per_mm": 80,
    "recorrido_mm": 7.5,
    "gpio_derecho": 4,
    "gpio_izquierdo": 19
}
```

## Estructura del proyecto

```
├── bin/                    # Binario compilado (bin/App)
├── docs/                   # Documentación (hardware, aprendizajes, habilidades)
├── firmware/lpc1769/       # Firmware para LPC1769 (ARM Cortex-M3)
├── gcode/                  # G-code de ejemplo
├── include/                # Cabeceras
│   ├── stepper_axis.hpp    # Pines, configuración y calibración del eje
│   ├── machine_limits.hpp  # Límites guardados en limits.json
│   ├── gcode_interpreter.hpp
│   ├── axis_display.hpp
│   └── oled/               # Controlador SSD1306
├── nc_files/               # Trazas de G-code de ejemplo
├── obj/                    # Archivos objeto
├── scripts/                # Instalación de dependencias
├── src/
│   ├── main.cpp            # Punto de entrada y CLI
│   ├── engine/             # Eje, límites, intérprete y display
│   └── oled/               # Implementación SSD1306
├── limits.json             # Resultado de la última calibración
├── Makefile                # Sistema de compilación
├── VERSION                 # Número de versión
└── LICENSE                 # Licencia MIT
```

## Configuración de hardware

Los pines GPIO del eje implementado están definidos en `include/stepper_axis.hpp`:

| Función | Pin BCM | Descripción |
|---------|---------|-------------|
| STEP | GPIO 20 | Pulso de paso (2 µs) |
| DIR | GPIO 21 | Dirección (LOW = hacia el sensor derecho) |
| ENABLE | GPIO 26 | Driver activado en LOW |
| Sensor derecho (IR) | GPIO 4 | LOW = tope detectado |
| Final de carrera izquierdo | GPIO 19 | LOW = pulsado (pull-up interno) |

El detalle de cableado, drivers Pololu y pantalla OLED está en
[docs/HARDWARE.md](docs/HARDWARE.md).

## Configuración del repositorio Git

```bash
./scripts/setup_git.sh
```

O manualmente:

```bash
git init
git add .
git commit -m "Initial commit"
git remote add origin https://github.com/USUARIO/REPO.git
git push -u origin main
```

## Versión y arquitectura

La versión se define en `VERSION` y se pasa como macro en compilación; se
muestra al iniciar y con `--version`.

El Makefile informa de la arquitectura detectada:

- **ARM32**: Raspberry Pi 2 y 3 con sistema de 32 bits
- **ARM64**: Raspberry Pi 3, 4 y 5 con sistema de 64 bits
- **SIM**: cualquier PC, con `make SIM=1`

La detección es solo informativa: no se imponen flags de CPU, para no romper
toolchains que no coinciden con `uname -m`. En compilación nativa el compilador
elige su arquitectura; en cruzada se pasan `CXX` y `ARCH_FLAGS` explícitos.

## Licencia

Este proyecto está licenciado bajo la Licencia MIT. Ver [LICENSE](LICENSE) para
más detalles.

## Documentación adicional

- [firmware/lpc1769/README.md](firmware/lpc1769/README.md) - Firmware LPC1769
- [docs/HARDWARE.md](docs/HARDWARE.md) - Conexiones, drivers y OLED
- [docs/LEARNINGS.md](docs/LEARNINGS.md) - Decisiones y aprendizajes
- [docs/SKILLS.md](docs/SKILLS.md) - Capacidades del sistema
- [docs/SMOTHIEBOARD_CFG.md](docs/SMOTHIEBOARD_CFG.md) - Configuración de
  referencia de Smoothieware

Las contribuciones son bienvenidas mediante pull requests o issues.
