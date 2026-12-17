# TODO - Pick & Place Application

## Estado Actual
- Aplicación BASIC modificada para operaciones Pick & Place
- Modo consola automático cuando no se detecta hardware I2C/OLED
- Nueva versión binary: `bin/App` (mismo binary, nuevas opciones CLI)

## Features Implementadas
- [x] --gripper: Secuencia de agarre Pick & Place
- [x] --release: Secuencia de suelta Pick & Place
- [x] --home: Retornar al origen (límite mínimo)
- [x] --config: Mostrar directorio raíz del proyecto
- [x] Detección de hardware al inicio (bcm2835 / /dev/gpiomem)
- [x] Fallback a modo consola si hardware no disponible
- [x] --version y --fill preservados (originales)

## Por Hacer / Mejoras Futuras
- [ ] Probar con hardware real (Raspberry Pi + motor TB6600 + OLED)
- [ ] Agregar opción `--invert-dir` para inversión de motor
- [ ] Agregar opción `--left-active-high` / `--right-active-high` para calibración de límites
- [ ] Integrar con el sistema de límites JSON existente (`limits.json`)
- [ ] Documentar las nuevas opciones CLI en docs/HARDWARE.md
- [ ] Agregar tests unitarios para modo consola
- [ ] Optimizar delays de movimiento en modo consola
- [ ] Agregar opción `--fill` para modo consola (simulado)

## Estructura de Comandos
```
./bin/App --version          # Mostrar versión
./bin/App --fill             # Encender pantalla OLED (requiere hardware)
./bin/App --gripper        # Secuencia de agarre
./bin/App --release        # Secuencia de suelta
./bin/App --home           # Retornar al origen
./bin/App --config         # Directorio raíz del proyecto
```

## Modo Consola (sin hardware)
Cuando la aplicación no detecta el hardware I2C/OLED, muestra:
```
Modo consola activado: hardware I2C/OLED no detectado.
El control del motor paso a paso está disponible mediante comandos.
```

Todas las opciones Pick & Place funcionan en modo consola con mensajes simulados.