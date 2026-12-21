#!/usr/bin/env python3
"""
Servidor GRBL completo para ncSender v6.
Simula un controlador grblHAL para completar la vinculación.
Compatible con el protocolo ncSender y la secuencia de inicialización.

Soporte de características:
- Secuencia de inicialización ncSender (0x18, $G, $#, $$, $N0)
- Reportes de estado compatibles con ncSender
- Configuración $# y $$ completa
- Seguimiento de posición (MPos, WPos, WCO)
- Comandos G-code básicos (G0, G1, G28, G30)
- M-code support (M3, M5, M8, M9)
- Jogging ($J)
- Homing ($H)
- Feed hold (!) y resume (~)
- Seguimiento de línea de comando $N
- Formato de respuesta grblHAL
"""

import argparse
import socket
import sys
import threading
import time
from collections import deque


# --- Configuración ---
GRBL_VERSION = "1.1h"
WELCOME_MSG = "Grbl {} ['$' for help]\r\n".format(GRBL_VERSION).encode()
PORT_DEFECTO = 2323
HOST = "0.0.0.0"

# --- Configuración GRBL (valores típicos) ---
SETTINGS_DEFAULT = {
    "$0": "10",   # Max spindle speed
    "$1": "25",   # Max feed rate
    "$2": "0",    # Max rush speed
    "$3": "0",    # Acceleration X
    "$4": "0",    # Acceleration Y
    "$5": "0",    # Acceleration Z
    "$6": "0",    # Status reports
    "$10": "1",   # X soft limit (mm)
    "$11": "0.010", # X home offset (mm)
    "$12": "0.002", # Y home offset (mm)
    "$13": "0",   # Units (0=mm, 1=in)
    "$20": "0",   # X max travel (mm)
    "$21": "0",   # Y max travel (mm)
    "$22": "0",   # Z max travel (mm)
    "$23": "0",   # X home dir neg
    "$24": "25.0", # Y home dir neg
    "$25": "500.0", # Z home dir neg
    "$26": "250", # Homing seek rate (mm/min)
    "$27": "1.0", # Home search offset (mm)
    "$30": "1000", # X max velocity (mm/min)
    "$31": "0",   # Y max velocity (mm/min)
    "$32": "0",   # Z max velocity (mm/min)
    "$100": "250", # X step/mm
    "$101": "250", # Y step/mm
    "$102": "250", # Z step/mm
    "$110": "1000", # X max velocity throwaway
    "$111": "1000", # Y max velocity throwaway
    "$112": "1000", # Z max velocity throwaway
    "$120": "500", # X accel (mm/s2)
    "$121": "500", # Y accel (mm/s2)
    "$122": "500", # Z accel (mm/s2)
    "$130": "200", # A max velocity
    "$131": "200", # B max velocity
    "$132": "200", # C max velocity
}

# Sistemas de coordenadas por defecto
COORD_SYSTEMS_DEFAULT = [
    "[G54:0.000,0.000,0.000]",
    "[G55:0.000,0.000,0.000]",
    "[G56:0.000,0.000,0.000]",
    "[G57:0.000,0.000,0.000]",
    "[G58:0.000,0.000,0.000]",
    "[G59:0.000,0.000,0.000]",
    "[G28:0.000,0.000,0.000]",
    "[G30:0.000,0.000,0.000]",
    "[G92:0.000,0.000,0.000]",
    "[TLO:0.000]",
    "[PRB:0.000,0.000,0.000:0]",
]

# Estado interno
class GrblState:
    def __init__(self):
        self.status = "Idle"          # Idle, Run, Hold, Alarm, Home
        self.homed = 1                # 1 si todos los ejes homed
        self.mpos = [0.0, 0.0, 0.0] # Posición de máquina X,Y,Z
        self.wpos = [0.0, 0.0, 0.0] # Posición de trabajo X,Y,Z
        self.wco = [0.0, 0.0, 0.0]  # Offset trabajo X,Y,Z
        self.feed = 0                 # Tasa de avance actual
        self.speed = 0                # Velocidad de husillo actual
        self.tool = 0                 # Número de herramienta
        self.line_num = 0             # Número de línea actual
        self.gc_modes = "G0 G17 G21 G90 G94 M5 M9 T0 F0 S0" # Modos G-code
        self.motion_queue = deque()   # Cola de movimientos pendientes
        self.spindle_on = False       # Estado del husillo
        self.coolant_on = False       # Estado del refrigerante
        self.last_update = time.time()
        
    def update_position(self, dx, dy, dz):
        """Actualizar posición de máquina (movimiento relativo)"""
        self.mpos[0] = round(self.mpos[0] + dx, 3)
        self.mpos[1] = round(self.mpos[1] + dy, 3)
        self.mpos[2] = round(self.mpos[2] + dz, 3)
        self.wpos = list(self.mpos)  # WPos = MPos cuando no hay WCO
        self.last_update = time.time()
        
    def set_status(self, status):
        self.status = status
        
    def set_tool(self, tool_num):
        self.tool = tool_num
        
    def set_feed_speed(self, feed, speed):
        self.feed = feed
        self.speed = speed


# Instancia global de estado
grbl_state = GrblState()


# --- Formato de respuestas ---

def fmt_status_report():
    """Generar reporte de estado compatible con ncSender"""
    # Formato: <Status:Status=Idle|Homed:1|MPos:0,0,0|WPos:0,0,0|WCO:0,0,0|FS:feed,speed,T0|T:0|Pn:...|Ln:42|...>
    fs = "{},{}".format(grbl_state.feed, grbl_state.speed) if grbl_state.feed or grbl_state.speed else "0,0"
    pn = ",".join(["0"] * 8)  # Estados de pines GPIO genéricos
    return ("<Status:Status={}|Homed:1|MPos:{:.3f},{:.3f},{:.3f}|WPos:{:.3f},{:.3f},{:.3f}|WCO:{:.3f},{:.3f},{:.3f}|FS:{}|T:{}|Pn:{}|Ln:{}>".format(
        grbl_state.status,
        *grbl_state.mpos,
        *grbl_state.wpos,
        *grbl_state.wco,
        fs,
        grbl_state.tool,
        pn,
        grbl_state.line_num
    ))


def fmt_gc_modes():
    """Formato [GC:G0 G17 G21 G90 G94 M5 M9 T0 F0 S0]"""
    return "[GC:{}]".format(grbl_state.gc_modes)


def send_status(conn):
    """Enviar reporte de estado completo"""
    report = fmt_status_report()
    gc = fmt_gc_modes()
    conn.sendall((report + "\r\n").encode("utf-8"))
    conn.sendall((gc + "\r\n").encode("utf-8"))


def send_ok(conn):
    """Enviar respuesta ok"""
    conn.sendall((b"ok\r\n"))


# --- Manejo de comandos ---

def handle_command(cmd, conn):
    """Procesar un comando recibido"""
    cmd = cmd.strip()
    print("[*] Comando: {!r}".format(cmd))
    
    if cmd == "$G":
        """Modos G-code"""
        send_ok(conn)
        conn.sendall((fmt_gc_modes() + "\r\n").encode("utf-8"))
        
    elif cmd == "$I":
        """Información del firmware"""
        conn.sendall(("[VER:1.1h.20190825:]\r\n").encode("utf-8"))
        conn.sendall(("[OPT:V,15,128]\r\n").encode("utf-8"))
        conn.sendall(("[NEWOPT:ENUMS,RT+,HOME,ES,REBOOT,EXPR,TC,SED,RTC,ETH,YM,TMC=15,SD]\r\n").encode("utf-8"))
        conn.sendall(("[FIRMWARE:grblHAL]\r\n").encode("utf-8"))
        send_ok(conn)
        
    elif cmd == "$$":
        """Todas las configuraciones"""
        for key, val in SETTINGS_DEFAULT.items():
            conn.sendall((key + "=" + val + "\r\n").encode("utf-8"))
        send_ok(conn)
        
    elif cmd == "$#":
        """Parámetros del sistema"""
        for sys_line in COORD_SYSTEMS_DEFAULT:
            conn.sendall((sys_line + "\r\n").encode("utf-8"))
        send_ok(conn)
        
    elif cmd == "$N":
        """Número de línea inicial"""
        conn.sendall((b"$N0=\r\n$N1=\r\nok\r\n").encode("utf-8"))
        
    elif cmd == "$L":
        """Línea actual del programa"""
        conn.sendall(("[MSG:Reset to continue]\r\n").encode("utf-8"))
        send_ok(conn)
        
    elif cmd == "$X":
        """Estado bloqueado"""
        conn.sendall(("[MSG:Caution: Unlocked]\r\n").encode("utf-8"))
        send_ok(conn)
        
    elif cmd == "$H":
        """Homing"""
        grbl_state.set_status("Home")
        conn.sendall(("[MSG:Starting homing cycle]\r\n").encode("utf-8"))
        # Simular homing
        grbl_state.mpos = [0.0, 0.0, 0.0]
        grbl_state.wpos = [0.0, 0.0, 0.0]
        grbl_state.homed = 1
        grbl_state.set_status("Idle")
        conn.sendall(("[MSG:Homing complete]\r\n").encode("utf-8"))
        send_ok(conn)
        
    elif cmd == "!" or cmd == "!":
        """Feed hold"""
        grbl_state.set_status("Hold")
        send_ok(conn)
        
    elif cmd == "~":
        """Resume"""
        grbl_state.set_status("Run")
        send_ok(conn)
        
    elif cmd.startswith("$J="):
        """Jogging - $J=X10 F100 o $J=Y-5 F200"""
        # Parsear: $J=X10 F100 o $J=Y-5 F200
        parts = cmd[4:].split()
        axis = parts[0][0] if parts else ''
        dist = float(parts[0][1:]) if len(parts[0]) > 1 else 0.0
        feed = 100  # valor por defecto
        if len(parts) > 1 and parts[1].startswith('F'):
            try:
                feed = float(parts[1][1:])
            except:
                pass
        
        # Ejecutar movimiento
        dx, dy, dz = 0, 0, 0
        if axis == 'X':
            dx = dist
        elif axis == 'Y':
            dy = dist
        elif axis == 'Z':
            dz = dist
            
        grbl_state.update_position(dx, dy, dz)
        grbl_state.set_status("Run")
        send_ok(conn)
        
    elif cmd.startswith("G0") or cmd.startswith("G1"):
        """Línea rápida o lineal G0/G1"""
        # Parsear coordenadas
        args = cmd[2:].strip()
        dx, dy, dz = 0, 0, 0
        feed = 0
        
        for arg in args.split():
            if arg.startswith('X'):
                try:
                    dx = float(arg[1:])
                except:
                    pass
            elif arg.startswith('Y'):
                try:
                    dy = float(arg[1:])
                except:
                    pass
            elif arg.startswith('Z'):
                try:
                    dz = float(arg[1:])
                except:
                    pass
            elif arg.startswith('F'):
                try:
                    feed = float(arg[1:])
                except:
                    pass
        
        grbl_state.update_position(dx, dy, dz)
        grbl_state.set_status("Run")
        send_ok(conn)
        
    elif cmd == "G28":
        """Retornar a origen (homing)"""
        grbl_state.mpos = [0.0, 0.0, 0.0]
        grbl_state.wpos = [0.0, 0.0, 0.0]
        grbl_state.homed = 1
        grbl_state.set_status("Idle")
        send_ok(conn)
        
    elif cmd == "G30":
        """Retornar a sensor Z"""
        grbl_state.mpos = [0.0, 0.0, 0.0]
        grbl_state.wpos = [0.0, 0.0, 0.0]
        send_ok(conn)
        
    elif cmd.startswith("M3") or cmd.startswith("M4") or cmd.startswith("M5"):
        """Control de husillo"""
        # M3 S<rpm> - Husillo en CW
        # M4 S<rpm> - Husillo en CCW
        # M5 - Husillo off
        parts = cmd[1:].strip().split()
        rpm = 0
        if len(parts) > 1:
            try:
                rpm = float(parts[1])
            except:
                pass
        
        if cmd.startswith('M3'):
            grbl_state.spindle_on = True
        elif cmd.startswith('M4'):
            grbl_state.spindle_on = True
        elif cmd.startswith('M5'):
            grbl_state.spindle_on = False
            
        send_ok(conn)
        
    elif cmd.startswith("M8") or cmd.startswith("M9"):
        """Control de refrigerante"""
        if cmd.startswith('M8'):
            grbl_state.coolant_on = True
        elif cmd.startswith('M9'):
            grbl_state.coolant_on = False
        send_ok(conn)
        
    elif cmd == "?":
        """Solicitud de estado"""
        send_status(conn)
        
    elif cmd == "\x18" or cmd == "ctrl+x":
        """Soft reset"""
        grbl_state = GrblState()  # Resetear estado
        grbl_state.set_status("Idle")
        send_ok(conn)
        # Enviar greeting
        conn.sendall(WELCOME_MSG.decode("utf-8").encode("latin-1"))
        
    else:
        """Comando desconocido - responder ok"""
        send_ok(conn)


def handle_client(conn, addr):
    """Manejar una conexión de cliente"""
    print("\n[+] Conexión desde {}:{}".format(addr[0], addr[1]))
    
    # Enviar greeting inmediatamente
    conn.sendall(WELCOME_MSG)
    
    buffer = b""
    try:
        while True:
            datos = conn.recv(4096)
            if not datos:
                print("[i] Cliente cerró la conexión.")
                break
            
            print("[<] Recibido ({} bytes): {}".format(len(datos), datos.hex(" ")))
            buffer += datos
            
            # Procesar líneas completas (terminadas en \r\n)
            while b"\r\n" in buffer:
                linea, buffer = buffer.split(b"\r\n", 1)
                cmd = linea.decode("utf-8", errors="replace").strip()
                
                if not cmd:
                    continue
                
                print("[*] Comando: {!r}".format(cmd))
                
                # Manejar soft reset como primer comando
                if cmd == "" and buffer.startswith(b"\x18"):
                    # Byte 0x18 al inicio - soft reset
                    grbl_state = GrblState()
                    grbl_state.set_status("Idle")
                    conn.sendall(WELCOME_MSG)
                    buffer = buffer[1:]  # Remover el 0x18
                    continue
                
                handle_command(cmd, conn)
                
    except (ConnectionResetError, BrokenPipeError) as e:
        print("[i] Conexión reseteada: {}".format(e))
    except Exception as e:
        print("[ERROR] Excepción: {}".format(e))
    finally:
        conn.close()
        print("[-] Conexión cerrada: {}:{}\n".format(addr[0], addr[1]))


def main():
    ap = argparse.ArgumentParser(description="Servidor GRBL para ncSender v6")
    ap.add_argument("-p", "--puerto", type=int, default=PORT_DEFECTO,
                    help="Puerto TCP para escuchar (default: 2323)")
    ap.add_argument("-H", "--host", default=HOST,
                    help="Dirección IP para enlazar (default: 0.0.0.0)")
    args = ap.parse_args()
    
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    
    try:
        srv.bind((args.host, args.puerto))
        srv.listen(5)
    except OSError as e:
        print("[ERROR] No se puede abrir el puerto {}: {}".format(args.puerto, e),
              file=sys.stderr)
        sys.exit(1)
    
    print("[OK] Servidor GRBL (grblHAL) escuchando en {}:{}".format(args.host, args.puerto))
    print("[INFO] Ctrl+C para detener.\n")
    
    try:
        while True:
            conn, addr = srv.accept()
            t = threading.Thread(target=handle_client, args=(conn, addr),
                                 daemon=True)
            t.start()
    except KeyboardInterrupt:
        print("\n[INFO] Detenido.")
    finally:
        srv.close()


if __name__ == "__main__":
    main()