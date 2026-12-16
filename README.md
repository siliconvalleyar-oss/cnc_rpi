# CNC Controller Raspberry Pi - TB6600 Stepper Motor with OLED

## Overview
Control de motor paso a paso TB6600 (o TB67S109AFTG) con Raspberry Pi, incluyendo:
- Búsqueda inteligente de límites (umbral 40 vueltas)
- Búsqueda suave de retroceso (10 pasos con deceleración)
- Movimiento al lado opuesto
- Persistencia de configuración en JSON
- Visualización en pantalla OLED SSD1306

## Hardware Requirements
- **Raspberry Pi** (any model with GPIO)
- **Driver TB6600** or TB67S109AFTG
- **NEMA17 motor** (8 microsteps, 1600 pulses/rev)
- **Pantalla OLED SSD1306** 128x64 (I2C, dirección 0x3C)
- **Interruptores de límite** en GPIO4 (mín) y GPIO18 (máx)
- **Pines del driver**:
  - ENA (Enable) -> GPIO_26
  - DIR (Direction) -> GPIO_21
  - PUL (Step) -> GPIO_20

## Pin Configuration
Default pins (change in `Device_t.hpp` if needed):

| Pin | GPIO | Function |
|-----|------|----------|
| `LIMIT_MIN_PIN` | **4** | Límite mínimo (NO/NC configurable) |
| `LIMIT_MAX_PIN` | **18** | Límite máximo (NO/NC configurable) |
| `STEP_PIN` | 20 | Pulse signal |
| `DIR_PIN` | 21 | Direction control |
| `ENA_PIN` | 26 | Enable (activo-bajo) |

**Limit type configuration** (`limit_type_`):
- `0` = Normal Abierto (NO): activado cuando GPIO es LOW
- `1` = Normal Cerrado (NC): activado cuando GPIO es HIGH

## Build & Installation

### Native Compilation (Raspberry Pi)
```bash
make              # Compile natively
make run          # Execute with sudo (needs GPIO/I2C access)
```

### Cross-Compilation
```bash
make crossover      # Auto-detect architecture and cross-compile
# or explicit:
make crossover64    # Compile for ARM64 (aarch64-linux-gnu)
```

### Requirements
- `g++` with C++17 support
- `libbcm2835-dev` (native) or cross-compiled sysroot
- `make` utility

## Usage

### Show Version (no hardware needed)
```bash
./bin/App --version
# Output: App v1.0.0
```

### Full Motor Sequence (requires sudo)
```bash
sudo ./bin/App
```

The program executes:
1. Initialize OLED display (I2C 0x3C, 128x64)
2. Print configuration to console
3. **Phase 1**: Search for minimum limit (counter-clockwise)
4. **Phase 2**: Search for maximum limit (clockwise)
5. **Phase 3**: Soft backoff search (10 steps with decreasing speed)
6. **Phase 4**: Move motor to opposite side (50 revolutions)
7. Save configuration to `motor_config.json`
8. Loop with 10-second delays, automatically changing direction

### Without sudo (version only)
```bash
./bin/App --version
```

## Configuration Persistence
All motor configuration is saved to `motor_config.json` at the end of each sequence:
- Pulses per revolution, microstepping
- Motor pins (step, dir, enable, limits)
- Search parameters (40 revs threshold, 10-step soft search)
- Last sequence state (revolutions, steps, limit findings)

On next run, configuration is loaded from this file if present.

## OLED Display
- **I2C Address**: `0x3C` (verify hardware jumper A0 pin)
- **Resolution**: 128x64 pixels
- **Initialization**: `OLEDbegin(626, 0x3C)` - 626 kHz I2C speed
- **Contrast**: `0xCF` (optimized for 128x64)
- **Display updates**: Show direction, speed, revolutions, step count

## Error Handling
- **No bcm2835**: `printf("Error: No se pudo inicializar bcm2835. Ejecute con sudo.\n");`
- **Limits triggered**: Motor stops immediately, sequence continues
- **>40 revs without limit**: Smart return, skips limit search
- **OLED init failure**: Continues on console output only

## Project Structure
```
cnc_controller_rpi/
├── src/              # Source files
│   ├── main.cpp      # Entry point with 10s continuous loop
│   └── engine/Device_t.cpp  # Main implementation (pins, limits, OLED, JSON)
├── include/          # Headers
│   ├── core/Device_t.hpp  # Class definition with all settings
│   └── oled/SSD1306_OLED.hpp  # OLED driver (0x3C, 128x64)
├── Makefile          # Build system (native/cross compilation)
└── README.md         # This file
```

## Recent Fixes Applied
| Change | File | Description |
|--------|------|-------------|
| Pin definitions | `Device_t.cpp:47-48` | `LIMIT_MIN_PIN 4`, `LIMIT_MAX_PIN 18` (was 16/17) |
| OLED initialization | `Device_t.cpp:201` | `OLEDbegin(626, 0x3C)` (was `OLEDbegin()`) |
| Continuous mode | `main.cpp:63-74` | `while(true)` loop with `delay(10000)` between sequences |
| Class member | `Device_t.hpp:192` | Added `bool continuous_ = false;` |
| Include fix | `main.cpp` | Added `#include <bcm2835.h>` for `delay()` |

## Notes
- **Requires Raspberry Pi** with `bcm2835` library for GPIO/I2C access
- **Run with `sudo`** to access `/dev/mem` and `/dev/i2c-1`
- **OLED contrast** `0xCF` verified working with 128x64 displays
- **Direction changes every 10 seconds** in continuous loop mode
- JSON config persists across runs for configuration memory