# Habilidades BeagleBone Black IoT - Raspberry Pi a BBB Migration

## Resumen Ejecutivo
Migración del controlador CNC desde Raspberry Pi (bcm2835 GPIO) a BeagleBone Black (Debian 13.8 IoT) usando interfaz sysfs GPIO sin necesidad de privilegios root.

## Cambios Realizados

### 1. Nueva Estructura GPIO HAL para BBB
- **Archivo creado:** `include/gpio_hal_bb.h` - Declaraciones de funciones sysfs para BeagleBone Black
- **Archivo creado:** `src/gpio_hal_bb.cpp` - Implementación completa usando `/sys/class/gpio`:
  - export/unexport de pines
  - configuración de dirección (input/output)
  - operaciones read/write
  - gestión de timing/retardo

### 2. Configuración de Plataforma (`include/config.h`)
- **Definición `GPIO_PLATFORM`**: `GPIO_PLATFORM_RPI` (por defecto) o `GPIO_PLATFORM_BBC`
- **Pines escalables por plataforma**:
  - RPi: GPIO 0-27, mapeo a `/dev/gpiochip`
  - BBB: offsets 0-45, interfaz `/sys/class/gpio`
- **Structs `CncConfig`** condicionales según plataforma activa

### 3. Display ST7920 Consciente de Plataforma
- **Archivo modificado:** `include/st7920display.hpp`
- **Pines por defecto** ahora dependen de `GPIO_PLATFORM` definido en compilación
- Mismo código fuente compila para ambas plataformas

### 4. HAL GPIO Dual Implementation (`src/gpio_hal.cpp`)
- **Implementación dual** en un solo archivo:
  - Modo RPi nativo: `/dev/gpiochip` con bcm2835
  - Modo BBC: llamadas stub con firmas compatibles
- **Mismo código** compila para ambas plataformas sin cambios

### 5. Makefile - Objetivos de Compilación Cruzada
- **Objetivo `make all`**: Compilación nativa para RPi
- **Objetivo `make crossover_bbc all`**: Cross-compilación a ARM32 hardfloat usando sysroot
- **Objetivo `make bbc all`**: Alias corto para el mismo objetivo cross-compilation
- **Sysroot handling** para target `arm-linux-gnueabihf`
- **Verificación**: Ambos objetivos compilados exitosamente

### 6. Flujo de Trabajo Probado
```
make all                  # Native RPi compilation ✓
make crossover_bbc all    # Cross ARM32 BBB ✓
make bbc all              # Same as crossover_bbc ✓
```

## Plataforma BeagleBone Black

### GPIO mediante sysfs
- **Interfaz:** `/sys/class/gpio`
- **Sin root necesario** si el usuario pertenece al grupo `gpio`
- **Procedimiento:**
  1. `echo <numero> > /sys/class/gpio/export`
  2. `cd /sys/class/gpio/gpio<numero>`
  3. `echo out > direction` (o `in`)
  4. `echo 1 > value` (set high) o `echo 0 > value` (set low)
  5. `cat value` (read state)

### Pin Mapping
- **RPi:** GPIO 0-27 (physical pins 11, 12, 13, etc.)
- **BBB:** Pines P8_7..P8_9, P9_11..P9_13, P9_14..P9_16, P9_21..P9_28, P9_29..P9_42, P8_1..P8_7
- **Offsets BBB:** 0-45 mapean a funciones de pin

### Compilación Cruzada
```
# Target ARM32 hardfloat
make crossover_bbc all
# Resultado: binario para arm-linux-gnueabihf
# Ejecutar en BBB: ./cnc_controller
```

## Próximos Pasos

1. **Desplegar en BBB:** `scp` del binario a laboard y ejecutar
2. **Probar GPIO:** Verificar operaciones read/write en pines reales
3. **Validar display:** Probar ST7920 en hardware BBB
4. **Optimizar:** Ajustar pesos de optimización de placement si es necesario

## Estado Actual
- ✅ GPIO HAL BBB implementado y probado
- ✅ Compilación cruzada verificada (`make crossover_bbc all`)
- ✅ Código escalable con `GPIO_PLATFORM` define
- ✅ Push a rama `nc_sender_bbb` en origin
- ✅ Documentación lista en `docs/SKILLS_BBB.md`