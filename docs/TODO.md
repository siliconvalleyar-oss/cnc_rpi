# TODO - Pick and Place System

## Visión General
Sistema de control CNC para Raspberry Pi con 3 ejes (X, Y, Z) usando drivers TB6600, con display OLED SSD1306 y outputs auxiliares (husillo, refrigerante, beep).

## Estado Actual - Implementado ✅

### Hardware GPIO (Tabla completa)
- [x] X axis: STEP=GPIO8, DIR=GPIO25, EN=GPIO22, MIN=GPIO4, MAX=GPIO27
- [x] Y axis: STEP=GPIO13, DIR=GPIO6, EN=GPIO5, MIN=GPIO23, MAX=GPIO24
- [x] Z axis: STEP=GPIO21, DIR=GPIO26, EN=GPIO19, MIN=GPIO16, MAX=GPIO20
- [x] Husillo (rele) -> GPIO14
- [x] Refrigerante (rele) -> GPIO15
- [x] Beep del menú -> GPIO0
- [x] OLED SSD1306: SDA=GPIO2, SCL=GPIO3

### Motor Control
- [x] 3 ejes seleccionables via `Device_t(Axis::X/Y/Z)`, default X
- [x] TB6600 driver con STEP/DIR/EN por eje
- [x] Limit switches (MIN/MAX) por eje con configuración NO/NC
- [x] Búsqueda inteligente de límites (máx 40 vueltas)
- [x] Búsqueda suave con desaceleración (10 pasos)
- [x] Retorno al lado opuesto (50 revoluciones)
- [x] Deshabilitar motor automáticamente después del movimiento
- [x] JSON config persistence a `motor_config.json`

### G-code Support
- [x] Estructuras de posición y estado G code añadidas:
  - `position_steps_[3]` - posiciones X, Y, Z en pasos
  - `feed_rate_` - tasa de avance actual (mm/min)
  - `active_m_code_` - M code activo
  - `absolute_` - modo G90/G91
- [x] Comandos G soportados:
  - G0: Movimiento rápido a coordenadas X, Y, Z
  - G01: Movimiento lineal con alimentación X, Y, Z [F]
  - G90: Modo posición absoluto
  - G91: Modo posición incremental
  - G28: Retornar a home (origen) para todos los ejes
- [x] Comandos M soportados (framework):
  - M00: Programa detenido
  - M03: Husillo ON (GPIO14)
  - M05: Husillo OFF
  - M08: Refrigerante ON (GPIO15)
  - M09: Refrigerante OFF
  - M30: Fin de programa con reinicio de posiciones

### OLED Display
- [x] Pantalla SSD1306 128x64, I2C dirección 0x3C
- [x] Mostrar banner fijo "CNC v1.0.0 BANNER FIXO"
- [x] Mostrar eje activo (X/Y/Z)
- [x] Mostrar dirección (CW/CCW)
- [x] Mostrar velocidad (delay en µs)
- [x] Mostrar vueltas y pasos totales
- [x] fillWhite() para validación visual

### Build & Run
- [x] `make` compila exitosamente
- [x] `./bin/App --version` -> `App v1.0.0`
- [x] `sudo ./bin/App` ejecuta secuencia completa de 7 fases
- [x] `./bin/App --fill` enciende pantalla para validación

## Pending - Por Implementar 📋

### Hardware Integration
- [ ] **Outputs auxiliares reales**:
  - [ ] Control GPIO14 (husillo/solenoide) con escritura bcm2835
  - [ ] Control GPIO15 (refrigerante) con escritura bcm2835
  - [ ] Control GPIO0 (beep) con escritura bcm2835
- [ ] Verificar polarización real de relés (active-high vs active-low)

### G-code Full Implementation
- [ ] **Funciones completas de movimiento**:
  - [ ] Algoritmos de interpolación lineal real (Bresenham multi-eje)
  - [ ] Control de aceleración/desaceleración
  - [ ] Coordinación multi-eje para movimientos circulares (G02/G03)
- [ ] **Validación de límites suaves**:
  - [ ] Leer y aplicar `limits.json` en movimientos G0/G1
  - [ ] Invalidar G0/G1 hasta ejecutar G28 sin calibración
- [ ] **Soporte G-code completo**:
  - [ ] G02/G03: Círculos CW/CCW
  - [ ] G20/G21: Pulgadas/milímetros
  - [ ] M114: Reportar posición actual
  - [ ] M18/M84: Liberar motor

### Pick & Place Logic
- [ ] **Secuencia de agarre (pick)**:
  - [ ] M03 activar husillo/gripper
  - [ ] Mover eje Z a posición de agarre
  - [ ] Aguardar tiempo de cierre
  - [ ] M05 desactivar husillo
- [ ] **Secuencia de liberación (place)**:
  - [ ] M03 activar husillo en posición de soltar
  - [ ] Mover eje X/Y a posición de colocación
  - [ ] M05 desactivar husillo
- [ ] **Bucle principal pick-and-place**:
  - [ ] Ejecutar pick-once-place-once (no loop continuo)
  - [ ] Manejo de errores y límites
  - [ ] Reinicio seguro después de cada ciclo

### Documentation
- [ ] **Actualizar HARDWARE.md**:
  - [ ] Migrar documentación a configuración Raspberry Pi/TB6600/3-ejes
  - [ ] Actualizar pinout y conexiones GPIO
  - [ ] Mover referencias LPC1769 a documentación separada
- [ ] **Crear ejemplos de G-code**:
  - [ ] Archivo pieza.nc de ejemplo
  - [ ] Comandos de prueba para validar G0/G1/G28/M03/M05

## Technical Debt

### Code Improvements
- [ ] Mover funciones G code a archivo separado o namespace
- [ ] Añadir validación de parámetros en processGCode
- [ ] Añadir mensajes de error más descriptivos
- [ ] Añadir modo de simulación (`SIM=1`) para pruebas sin hardware

### Testing
- [ ] Probar con hardware real (Raspberry Pi + TB6600 + 3 ejes)
- [ ] Probar outputs auxiliares (GPIO14, GPIO15, GPIO0)
- [ ] Probar secuencia completa pick-and-place
- [ ] Probar lectura/escritura de limits.json entre ejecuciones

## References
- HARDWARE.md: Documentación hardware (requiere actualización para Pi/TB6600)
- LEARNINGS.md: Lecciones aprendidas del proyecto
- SKILLS.md: Habilidades del sistema
- Configuración: config/hardware.cfg, config/config.cfg