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
- **Puerto:** `/dev/ttyAMA0` en Raspberry Pi Zero 2 W (Pi 3/4/5: usar el que exista, `ttyAMA0` o `ttyS0`)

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

1. ncSender abre el puerto configurado (`/dev/ttyAMA0` en Pi Zero 2 W) a 115200 baud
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
sudo raspi-config
# Interfacing Options -> Serial -> Yes
# Reiniciar el sistema

# Verificar puerto
ls -la /dev/ttyAMA0 /dev/ttyS0
# Verificar que el grupo sea correcto
groups $USER
# Agregar al grupo si es necesario: sudo usermod -aG dialout $USER
```

### 7.2 Configuración en la aplicación

En `cnc.conf` o mediante el menú:

```ini
# Puerto serie serial
serial_port = ttyAMA0

# El baud rate es fijo 115200 en el codigo (open_serial_raw)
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

- `src/grbl_server.cpp` - Servidor GRBL por TCP y puerto serie (usado por ncSender)
- `src/serial_comm.cpp` / `include/serial_comm.h` - Cliente serie de pruebas (no usado por la app)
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
| ncSender no conecta | Puerto incorrecto o sin permisos | Verificar `/dev/ttyAMA0` (o `/dev/ttyS0`) y permisos `dialout` |
| Comandos no reconocidos | Baud rate incorrecto | Asegurar `115200` en ambos extremos |
| Reportes de estado vacíos | Timeout en la respuesta | Verificar que el firmware responda rápidamente |
| Soft reset no funciona | El primer byte no se envía | El `0x18` debe enviarse inmediatamente después de abrir el puerto |
| Errores de framing | Configuración de bits distinta | Confirmar 8N1 (8 datos, sin paridad, 1 stop) |

### 9.2 Depuración

Para depurar la comunicación serie:

```bash
# Ver datos crudos en el terminal
screen /dev/ttyAMA0 115200
# O usar minicom
minicom -D /dev/ttyAMA0 -b 115200

# Ver logs de la aplicación
./bin/App 2>&1 | grep -i serial
# O con verbose
./bin/App --conf cnc.conf
```

### 9.3 Análisis de causa raíz - Por qué falla la comunicación serie ncSender

Basado en logs del sistema y análisis de ingeniería senior, el problema principal de comunicación serie se debe a:

| Symptom | Root Cause | Solution |
|---------|-----------|----------|
| **"No CNC greeting received within 15s, disconnecting (wrong device?)"** | **Mismatch de puertos**: `/dev/ttyUSB0` (PC FT232RL) ≠ `/dev/ttyS0`/`/dev/ttyAMA0` (Raspberry Pi) | Configurar `serial_port = ttyAMA0` en `cnc.conf` (o el puerto que exista) |
| Timeout en 8+ intentos de conexión | Cada intento tiene timeout de 15s, se agotan los intentos antes de lograr conexión exitosa | Usar Ethernet TCP (puerto 2323) o corregir configuración serie |
| "wrong device?" en logs | El firmware de Raspberry Pi está en un puerto distinto al que espera ncSender | Verificar `enable_uart=1` en `/boot/config.txt` |
| Comandos no reconocidos | Baud rate inconsistente entre PC y Raspberry Pi | Asegurar `115200` en ambos extremos y en `cnc.conf` |

#### Causas detalladas:

1. **Configuración incorrecta de puerto serie** (`cnc.conf:93`)
   - En esta placa (Raspberry Pi Zero 2 W) el UART de GPIO14/15 es `/dev/ttyAMA0`
   - En Raspberry Pi 5, el mini-UART está mapeado como `/dev/ttyS0`
   - **Solución**: usar `serial_port = ttyAMA0` en Pi Zero 2 W y `ttyS0` en Pi 5 (en `cnc.conf` ya está `ttyAMA0`)

2. **UART deshabilitado en hardware** (`/boot/config.txt`)
   - El puerto serie debe estar habilitado: `enable_uart=1`
   - Sin esto, `/dev/ttyAMA0`/`/dev/ttyS0` no funcionará aunque esté configurado en `cnc.conf`
   - **Solución**: Añadir `enable_uart=1` a `/boot/config.txt` y reiniciar

3. **Permisos de usuario** (dialout group)
   - El usuario debe pertenecer al grupo `dialout` para acceder al puerto sin `sudo`
   - **Solución**: `sudo usermod -aG dialout $USER` y cerrar sesión

4. **Configuración de baud rate inconsistente**
   - Debe ser `115200` en `cnc.conf`, en el firmware de GRBL y en el cliente ncSender
   - **Solución**: Verificar consistencia en todos los extremos (ya configurado en `cnc.conf` y `serial_comm.cpp`)

5. **Conexión física incorrecta** (PC con FT232RL)
   - El puerto `/dev/ttyUSB0` en PC Linux no es el mismo que `/dev/ttyAMA0` en Raspberry Pi
   - **Solución**: Usar comunicación TCP/Ethernet (puerto 2323) o conectar FT232RL al GPIO UART de la Raspberry Pi

#### Flujo de trabajo recomendado:

**Opción A - Puerto serie (después de configurar hardware):**
```bash
# 1. Habilitar UART en /boot/config.txt
enable_uart=1
# Reiniciar Raspberry Pi

# 2. Configurar cnc.conf
serial_port = ttyAMA0

# 3. Agregar usuario al grupo dialout
sudo usermod -aG dialout $USER

# 4. Ejecutar la aplicación
./bin/App
```

**Opción B - Comunicación TCP/Ethernet (recomendado para evitar problemas de puerto):**
```bash
# 1. Ejecutar servidor GRBL TCP en Raspberry Pi
python3 grbl_tcp_server_complete.py -p 2323

# 2. Conectar ncSender al servidor TCP
#    Dirección: tcp://<dirección-IP-de-Raspberry-Pi>:2323

# 3. La secuencia de inicialización es idéntica:
#    0x18 (soft-reset) → $G → $# → $$ → $N0
```

### 9.4 Resumen de cambios de ingeniería

Este documento fue actualizado para reflejar el análisis de causa raíz del fallo en la comunicación serie ncSender. Los cambios clave incluyen:

1. **Configuración de puerto**: `serial_port = ttyAMA0` en Raspberry Pi Zero 2 W (`ttyS0` en Raspberry Pi 5)
2. **Documentación del problema raíz**: Mismatch de puertos como causa principal de los timeouts
3. **Añadida la opción TCP/Ethernet**: Como alternativa confiable cuando la configuración serie presenta problemas
4. **Requisitos de hardware**: `enable_uart=1` en `/boot/config.txt` es obligatorio para que el puerto serie funcione

*Documento generado para el proyecto CNC Raspberry Pi con compatibilidad ncSender.*

## 11. Comunicación por Ethernet (ncSender over TCP)

### 11.1 Descripción

El controlador CNC de Raspberry Pi también soporta comunicación a través de Ethernet/TCP, permitiendo que ncSender (u otro cliente) se conecte al controlador a través de la red en lugar de un puerto serie USB/UART directo. Esto es útil cuando el Raspberry Pi está conectado a una red y se quiere controlar desde un PC cliente.

### 11.2 Servidor TCP grbl_tcp_server6.py

El programa `grbl_tcp_server6.py` se ejecuta en la Raspberry Pi y:

- Escucha en `0.0.0.0:2323` (todas las interfaces, puerto 2323)
- Acepta conexiones TCP entrantes de clientes ncSender
- Procesa la secuencia de inicialización ncSender sobre la conexión TCP
- Responde con formatos de greeting y reportes de estado compatibles con ncSender

### 11.3 Secuencia de conexión y inicialización sobre Ethernet

Cuando ncSender se conecta al servidor TCP (192.168.1.x:2323), la secuencia es:

1. **Conexión establecida**: El cliente se conecta al puerto 2323 del Raspberry Pi
2. **Soft reset inmediato**: El cliente envía el byte `0x18` (0x18 = Ctrl+X) inmediatamente después de conectar
3. **Lectura de greeting**: El cliente lee la respuesta del servidor para identificar el firmware
4. **Secuencia de comandos de inicialización**: El cliente envía `$G`, `$#`, `$$`, `$N0` (igual que por UART)
5. **Polling de estado**: El cliente solicita reportes de estado cada ~100ms

### 11.4 Comandos soportados sobre TCP

Todos los comandos soportados por la interfaz UART también funcionan sobre TCP:

| Comando | Formato | Descripción |
|---------|---------|-------------|
| Soft reset | `\x18` | Reinicia el controlador (primer comando en conectar) |
| Ver modos G-code | `$G` | Retorna `[GC:G0 G17 G21 G90 G94 M5 M9 T0 F0 S0]` |
| Ver parámetros | `$#` | Retorna `[PARAM:name=value]` para cada parámetro |
| Ver todas configuraciones | `$$` | Retorna pares key:value de todos los settings |
| Establecer línea inicial | `$N0` | Establece número de línea inicial en 0 |
| Homing | `$H` | Homing de todos los ejes |
| M-codes | `M3 S<rpm>`, `M5`, `M8`, `M9`, etc. | Control de husillo y refrigerante |
| Feed hold | `!` | Detiene inmediatamente el movimiento |
| Resume | `~` | Reanuda el movimiento después de hold |
| Jogging | `$J=X10 F100` | Movimiento manual por eje |
| Coordenadas | `G54`, `G90`, `G91`, `$13=0/1` | Configuración de coordenadas |

### 11.5 Formato de mensajes

Los mensajes se transmiten sobre TCP como flujos de bytes, mismos formato que por UART:

- Los comandos se envían como cadenas de texto terminadas en `\r\n` (CR+LF)
- Las respuestas llegan como líneas de texto terminadas en `\r\n`
- El byte `0x18` debe ser el primer byte enviado después de establecer la conexión

Ejemplo de intercambio hexadecimal (del log capturado):

```
[>] Enviando: 47 72 62 6c 20 31 2e 31 68 20 5b 27 24 27 20 66 6f 72 20 68 65 6c 70 5d 0d 0a
[<] Recibido (1 bytes): 18
[*] Soft-Reset (0x18). Reenviando saludo GRBL.
[>] Enviando: 47 72 62 6c 20 31 2e 31 68 20 5b 27 24 27 20 66 6f 72 20 68 65 6c 70 5d 0d 0a
[<] Recibido (3 bytes): 24 47 0a
[*] Comando: '$G'
```

### 11.6 Ejemplo de conexión y comandos

Desde la captura de log del servidor grbl_tcp_server6.py:

```
[+] Conexión desde 192.168.1.39:43750
[>] Enviando: 47 72 62 6c 20 31 2e 31 68 20 5b 27 24 27 20 66 6f 72 20 68 65 6c 70 5d 0d 0a
[<] Recibido (1 bytes): 18
[*] Soft-Reset (0x18). Reenviando saludo GRBL.
[>] Enviando: 47 72 62 6c 20 31 2e 31 68 20 5b 27 24 27 20 66 6f 72 20 68 65 6c 70 5d 0d 0a
[<] Recibido (3 bytes): 24 47 0a
[*] Comando: '$G'
```

### 11.7 Configuración de red

Para que la comunicación Ethernet funcione:

1. El Raspberry Pi debe tener activado el puerto serie/OVERLAY (aunque se usa Ethernet, algunos drivers pueden necesitarlo)
2. El servidor `grbl_tcp_server6.py` debe estar en ejecución en la Raspberry Pi
3. El cliente ncSender debe configurarse con la IP y puerto del Raspberry Pi
4. El firewall debe permitir conexiones entrantes al puerto 2323

```bash
# Ejecutar servidor en Raspberry Pi
python3 grbl_tcp_server6.py

# El cliente ncSender se conectaría a:
# IP: 192.168.1.x (dirección del Raspberry Pi)
# Puerto: 2323
```

### 11.8 Diferencias entre UART y Ethernet

| Aspecto | UART (/dev/ttyAMA0) | Ethernet (TCP 2323) |
|---------|-------------------|---------------------|
| Conexión | Physical serial cable | TCP/IP network |
| Dirección | Puerto device | IP + puerto |
| Secuencia inicial | `0x18` al abrir puerto | `0x18` después de conectar TCP |
| Reconectar | Reabrir puerto | Reestablecer conexión TCP |
| Latencia | Directa (baño 115200) | Depende de la red LAN |
| Distancia | Corta (metros) | Larga (red local/internet) |

### 11.9 Depuración en Ethernet

Para depurar la comunicación TCP:

```bash
# Ejecutar servidor con verbose
python3 grbl_tcp_server6.py

# Usar nc/netcat para probar la conexión
nc 192.168.1.x 2323

# Ver logs del servidor
# Los logs aparecen en consola donde se ejecuta el servidor
# Formato: [TIME] [Level] [Componente] mensaje
```