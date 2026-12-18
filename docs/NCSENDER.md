# Interfaz UART para compatibilidad con ncSender

Esta documentación describe la implementación del puerto serie UART en el controlador CNC para Raspberry Pi, garantizando la compatibilidad total con el software ncSender.

## 1. Descripción general

El controlador ahora incluye una capa de comunicación UART que permite conectarse al software ncSender para:
- Envío y recepción de comandos G-code
- Reportes de estado en formato ncSender
- Detección automática de protocolo
- Control en tiempo real (hold, reset, jogging)

**Configuración por defecto:**
- **Baud rate:** 115200
- **Datos:** 8 bits
- **Paridad:** Ninguna
- **Bits de parada:** 1 (8N1)
- **Puerto:** `/dev/ttyS0` (o `/dev/ttyAMA0` según modelo RPi)

## 2. Secuencia de inicialización

Al conectar ncSender, la Raspberry Pi ejecuta la siguiente secuencia obligatoria:

1. **Soft reset inmediato:** Envía byte `0x18` (Ctrl+X) tan pronto como se abre el puerto
2. **Detección de greeting:** Lee la respuesta del controlador para identificar el firmware
3. **Comandos de inicialización:** Envía `$G`, `$#`, `$$`, `$N0`
4. **Polling de estado:** Comienza sondeo cada 100ms

## 3. Protocolos compatibles

El sistema detecta automáticamente el firmware y ajusta su comportamiento:

| Protocolo | greeting string | Comportamiento |
|-----------|----------------|----------------|
| **GrblHAL** | `GrblHAL 1.1f '$' for help` | Soporte completo, recommended |
| **Grbl 1.1** | `Grbl 1.1h '$' for help` | Soporte con traducción de comandos |
| **FluidNC** | `FluidNC ... '$' for help` | Soporte optimizado |

## 4. Comandos soportados

### 4.1 Comandos de inicialización y configuración

| Comando | Formato | Descripción |
|---------|---------|-------------|
| Soft reset | `\x18` | Reinicia el controlador (primer comando en conectar) |
| Ver modos G-code | `$G` | Retorna `[GC:G0 G17 G21 G90 G94 M5 M9 T0 F0 S0]` |
| Ver parámetros | `$#` | Retorna `[PARAM:name=value]` para cada parámetro |
| Ver todas configuraciones | `$$` | Retorna pares key:value de todos los settings |
| Establecer línea inicial | `$N0` | Establece número de línea inicial en 0 |

### 4.2 Comandos de movimiento

| Comando | Formato | Descripción |
|---------|---------|-------------|
| Movimiento rápido G0 | `G0 X... Y... F...` | Movimiento rápido sin frenado |
| Línea lineal G1 | `G1 X... Y... F...` | Movimiento lineal con tasa de avance |
| Retornar a casa | `$H` | Homing de todos los ejes |
| Homing por eje | `$H=X`, `$H=Y`, `$H=Z` | Homing individual por eje |

### 4.3 M-code commands

| Código | Formato | Descripción |
|--------|---------|-------------|
| Spindle CW | `M3 S<rpm>` | Encendido del husillo en sentidos de las agujas del reloj |
| Spindle CCW | `M4 S<rpm>` | Encendido del husillo en sentido contrario |
| Spindle off | `M5` | Apaga el husillo |
| Coolant flood | `M8` | Enciende refrigerante flood |
| Coolant mist | `M7` | Enciende refrigerante mist |
| Coolant off | `M9` | Apaga todo el flujo de coolant |
| Tool change | `M6 T<tool>` | Cambio de herramienta (con pausa) |

### 4.4 Commands en tiempo real

| Comando | Byte/Caracter | Descripción |
|---------|---------------|-------------|
| Feed hold | `!` | Detiene inmediatamente el movimiento en curso |
| Resume | `~` | Reanuda el movimiento después de hold |
| Soft reset | `\x18` o `Ctrl+X` | Reinicia el controlador (mismo efecto que al conectar) |
| Status request | `?` | Solicita reporte de estado actual |

### 4.5 Jogging (movimiento manual)

| Comando | Formato | Descripción |
|---------|---------|-------------|
| Jog X+ | `$J=X10 F100` | Mueve X+10mm a 100 mm/min |
| Jog Y- | `$J=Y-5 F200` | Mueve Y-5mm a 200 mm/min |
| Jog Z | `$J=Z0 F300` | Mueve Z sin cambio de posición X,Y |

### 4.6 Comandos de coordenadas

| Comando | Formato | Descripción |
|---------|---------|-------------|
| Seleccionar offset G54 | `G54` | Selecciona el offset de trabajo 1 |
| G90 posicionamiento absoluto | `G90` | Posiciones absolutas (por defecto) |
| G91 posicionamiento incremental | `G91` | Posiciones relativas al último punto |
| Configurar unidades mm | `$13=0` | Fuerza informe en milímetros |
| Configurar unidades inches | `$13=1` | Fuerza informe en pulgadas |

## 5. Formato de reporte de estado

ncSender espera reportes de estado en el formato:

```
<Status:Status=Idle|Homed:1|MPos:0,0,0|WPos:0,0,0|WCO:0,0,0|FS:feed,speed,T0|T:0|Pn:...|Ln:42|...>
[GC:G0 G17 G21 G90 G94 M5 M9 T0 F0 S0]
```

### Campos obligatorios en Status:

- **Status**: Estado del controlador (`Idle`, `Run`, `Hold`, `Alarm`, `Home`)
- **Homed**: `1` si todos los ejes están homed, `0` si no
- **MPos**: Posición de máquina en `X,Y,Z` (mm)
- **WPos**: Posición de trabajo en `X,Y,Z` (mm)
- **WCO**: Offset de coordenadas de trabajo en `X,Y,Z` (mm)
- **FS**: Estado feed/spindle `feed,speed,T0`
- **T**: Número de herramienta actual
- **Ln**: Número de línea actual del programa
- **Pn**: Estado de pines GPIO

### Ejemplo de reporte completo:

```
<Status:Status=Idle|Homed:1|MPos:12.50,5.20,0.00|WPos:10.00,3.50,0.00|WCO:0.00,0.00,0.00|FS:1000.0,1000,T0|T:0|Pn:0,0,0,0,0,0,0,0|Ln:1>
[GC:G0 G17 G21 G90 G94 M5 M9 T0 F0 S0]
```

## 6. Flujo de trabajo típico

### 6.1 Conectar ncSender al controlador Raspberry Pi

1. ncSender abre `/dev/ttyS0` a 115200 baud
2. Controlador envía inmediatamente `0x18` (soft reset)
3. ncSender lee la respuesta y detecta el firmware
4. Se envía la secuencia de inicialización: `$G`, `$#`, `$$`, `$N0`
5. Comienza el polling de estado cada 100ms

### 6.2 Ejecutar un trabajo G-code

1. ncSender envía el archivo G-code línea por línea
2. Cada comando se envía con terminador `\n`
3. Se espera la respuesta `ok` o un reporte de estado
4. Se actualiza la progresión del trabajo
5. Comandos en tiempo real (`!` hold, `~` resume, `\x18` reset) pueden intercalar

### 6.3 Mover manualmente (jogging)

1. Presionar botones de dirección en la UI de ncSender
2. Se envía `$J=X F<feed>` o `$J=Y F<feed>` etc.
3. El controlador mueve el eje a la velocidad especificada
4. Soltar el botón para detener el movimiento

## 7. Configuración de hardware

### 7.1 Puerto serie en Raspberry Pi

Habilitar UART:

```bash
# Para RPi 3/4: usar /dev/ttyS0
sudo raspi-config
# Interfacing Options -> Serial -> Yes
# Reiniciar el sistema

# Verificar puerto
ls -la /dev/ttyS0
# Verificar que el grupo sea correcto
groups $USER
# Agregar al grupo si es necesario: sudo usermod -aG dialout $USER
```

### 7.2 Configuración en la aplicación

En `cnc.conf` o mediante el menú:

```ini
# Puerto serie serial
serial_port = /dev/ttyS0

# Baud rate (debe ser 115200 para compatibilidad con ncSender)
serial_baud = 115200
```

### 7.3 Permisos

El usuario debe pertenecer al grupo `dialout` para acceder al puerto serie sin `sudo`:

```bash
# Agregar usuario actual al grupo dialout
sudo usermod -aG dialout $USER

# Cerrar sesión e iniciar nuevamente para que surta efecto
# O ejecutar con: sudo ./bin/App
```

## 8. Desarrollo e integración

### 8.1 Estructura de la capa serial

La implementación se encuentra en:

- `src/serial_comm.cpp` - Implementación del puerto serie y protocolo
- `include/serial_comm.h` - Declaraciones de la clase SerialComm
- `docs/NCSENDER.md` - Esta documentación

### 8.2 Clase SerialComm - Métodos principales

```cpp
// Abrir puerto serial
bool open(const char* port, int baud_rate);

// Secuencia de inicialización ncSender (llamar después de open)
bool init_ncsender_protocol();

// Enviar comando y obtener reporte de estado
StatusReportData sendCommandWithStatus(const char* command);

// Comandos de alto nivel
bool send_homing();              // $H - Homing
bool send_feed_hold();           // ! - Feed hold
bool send_resume();              // ~ - Resume
bool send_soft_reset();          // \x18 - Soft reset
bool send_mcode(int mcode, int value);  // M códigos
bool send_gcode(const char* gcode);  // G códigos
StatusReportData request_status();      // ?
StatusReportData request_parameters();  // $#
StatusReportData request_settings();    // $$
StatusReportData request_gcode_modes(); // $G
```

### 8.3 Estructura StatusReportData

```cpp
struct StatusReportData {
    std::string status_text;   // Texto del estado (ok, error:, o reporte <Status:...)
    std::string mpos;          // Máquina X,Y,Z
    std::string wpos;          // Trabajo X,Y,Z
    std::string wco;           // Offset trabajo X,Y,Z
    std::string fs;            // Feed/spindle status
    std::string tool;          // Número de herramienta
    std::string pin_state;     // Estados de pines GPIO
    std::string line_num;      // Número de línea actual
    std::string gc_modes;      // Modos G-code [GC:...]
};
```

## 9. Solución de problemas

### 9.1 Problemas comunes

| Síntoma | Causa | Solución |
|---------|-------|----------|
| ncSender no conecta | Puerto incorrecto o sin permisos | Verificar `/dev/ttyS0` y permisos `dialout` |
| Comandos no reconocidos | Baud rate incorrecto | Asegurar `115200` en ambos extremos |
| Reportes de estado vacíos | Timeout en la respuesta | Verificar que el firmware responda rápidamente |
| Soft reset no funciona | El primer byte no se envía | El `0x18` debe enviarse inmediatamente después de abrir el puerto |
| Errores de framing | Configuración de bits distinta | Confirmar 8N1 (8 datos, sin paridad, 1 stop) |

### 9.2 Depuración

Para depurar la comunicación serie:

```bash
# Ver datos crudos en el terminal
screen /dev/ttyS0 115200
# O usar minicom
minicom -D /dev/ttyS0 -b 115200

# Ver logs de la aplicación
./bin/App 2>&1 | grep -i serial
# O con verbose
./bin/App --conf cnc.conf
```

## 10. Licencia y legal

Este documento y el código fuente están bajo la misma licencia que el proyecto base. El conocimiento de los protocolos ncSender se usa para garantizar compatibilidad sin copiar código con derechos de autor.

*Documento generado para el proyecto CNC Raspberry Pi con compatibilidad ncSender.*