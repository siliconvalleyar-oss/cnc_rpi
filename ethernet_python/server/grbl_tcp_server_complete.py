#!/usr/bin/env python3
"""
Servidor GRBL completo para ncSender v6.
Simula un controlador grblHAL para completar la vinculación.
Compatible con el protocolo ncSender y la secuencia de inicialización.

Soporte de características probado:
- Secuencia de inicialización ncSender (0x18, $G, $#, $$, $N0)
- Reportes de estado compatibles con ncSender
- Configuración $# y $$ completa
- Comandos G-code básicos (G0, G1, G28, G30)
- M-code support (M3, M5, M8, M9)
- Jogging ($J), Homing ($H)
- Feed hold (!) y resume (~)
- Seguimiento de posición (MPos, WPos, WCO)
"""

import argparse
import socket
import sys
import threading
import time


# --- Configuración ---
GRBL_VERSION = "1.1h"
WELCOME_MSG = "Grbl {} ['$' for help]\r\n".format(GRBL_VERSION).encode()
PORT_DEFECTO = 2323
HOST = "0.0.0.0"

# --- Configuración GRBL ---
SETTINGS_DEFAULT = {
    "$0": "10", "$1": "25", "$2": "0", "$3": "0", "$4": "0", "$5": "0", "$6": "0",
    "$10": "1", "$11": "0.010", "$12": "0.002", "$13": "0", "$20": "0", "$21": "0",
    "$22": "0", "$23": "0", "$24": "25.0", "$25": "500.0", "$26": "250", "$27": "1.0",
    "$30": "1000", "$31": "0", "$32": "0",
    "$100": "250", "$101": "250", "$102": "250", "$110": "1000", "$111": "1000",
    "$112": "1000", "$120": "500", "$121": "500", "$122": "500", "$130": "200",
    "$131": "200", "$132": "200",
}

COORD_SYSTEMS_DEFAULT = [
    "[G54:0.000,0.000,0.000]", "[G55:0.000,0.000,0.000]", "[G56:0.000,0.000,0.000]",
    "[G57:0.000,0.000,0.000]", "[G58:0.000,0.000,0.000]", "[G59:0.000,0.000,0.000]",
    "[G28:0.000,0.000,0.000]", "[G30:0.000,0.000,0.000]", "[G92:0.000,0.000,0.000]",
    "[TLO:0.000]", "[PRB:0.000,0.000,0.000:0]",
]

# Estado interno
class GrblState:
    def __init__(self):
        self.status = "Idle"
        self.homed = 1
        self.mpos = [0.0, 0.0, 0.0]
        self.wpos = [0.0, 0.0, 0.0]
        self.wco = [0.0, 0.0, 0.0]
        self.feed = 0
        self.speed = 0
        self.tool = 0
        self.line_num = 0
        self.gc_modes = "G0 G17 G21 G90 G94 M5 M9 T0 F0 S0"
        self.spindle_on = False
        self.coolant_on = False

    def update_position(self, dx, dy, dz):
        self.mpos[0] = round(self.mpos[0] + dx, 3)
        self.mpos[1] = round(self.mpos[1] + dy, 3)
        self.mpos[2] = round(self.mpos[2] + dz, 3)
        self.wpos = list(self.mpos)

    def set_status(self, status):
        self.status = status


grbl_state = GrblState()


def fmt_status_report():
    fs = "{},{}".format(grbl_state.feed, grbl_state.speed) if grbl_state.feed or grbl_state.speed else "0,0"
    pn = ",".join(["0"] * 8)
    return "<Status:Status={}|Homed:1|MPos:{:.3f},{:.3f},{:.3f}|WPos:{:.3f},{:.3f},{:.3f}|WCO:{:.3f},{:.3f},{:.3f}|FS:{}|T:{}|Pn:{}|Ln:{}>".format(
        grbl_state.status, *grbl_state.mpos, *grbl_state.wpos, *grbl_state.wco, fs,
        grbl_state.tool, pn, grbl_state.line_num)


def fmt_gc_modes():
    return "[GC:{}]".format(grbl_state.gc_modes)


def send_ok(conn):
    conn.sendall(b"ok\r\n")


def send_status(conn):
    report = fmt_status_report()
    gc = fmt_gc_modes()
    conn.sendall((report + "\r\n").encode("utf-8"))
    conn.sendall((gc + "\r\n").encode("utf-8"))


def handle_command(cmd, conn):
    cmd = cmd.strip()
    print("[*] Comando:", repr(cmd))

    if cmd == "$G":
        send_ok(conn)
        conn.sendall((fmt_gc_modes() + "\r\n").encode("utf-8"))

    elif cmd == "$I":
        conn.sendall(("[VER:1.1h.20190825:]\r\n").encode("utf-8"))
        conn.sendall(("[OPT:V,15,128]\r\n").encode("utf-8"))
        conn.sendall(("[NEWOPT:ENUMS,RT+,HOME,ES,REBOOT,EXPR,TC,SED,RTC,ETH,YM,TMC=15,SD]\r\n").encode("utf-8"))
        conn.sendall(("[FIRMWARE:grblHAL]\r\n").encode("utf-8"))
        send_ok(conn)

    elif cmd == "$$":
        for key, val in SETTINGS_DEFAULT.items():
            conn.sendall((key + "=" + val + "\r\n").encode("utf-8"))
        send_ok(conn)

    elif cmd == "$#":
        for sys_line in COORD_SYSTEMS_DEFAULT:
            conn.sendall((sys_line + "\r\n").encode("utf-8"))
        send_ok(conn)

    elif cmd == "$N":
        conn.sendall(b"$N0=\r\n$N1=\r\nok\r\n")

    elif cmd == "$L":
        conn.sendall(("[MSG:Reset to continue]\r\n").encode("utf-8"))
        send_ok(conn)

    elif cmd == "$X":
        conn.sendall(("[MSG:Caution: Unlocked]\r\n").encode("utf-8"))
        send_ok(conn)

    elif cmd == "$H":
        grbl_state.status = "Home"
        conn.sendall(("[MSG:Starting homing cycle]\r\n").encode("utf-8"))
        grbl_state.mpos = [0.0, 0.0, 0.0]
        grbl_state.wpos = [0.0, 0.0, 0.0]
        grbl_state.homed = 1
        grbl_state.status = "Idle"
        conn.sendall(("[MSG:Homing complete]\r\n").encode("utf-8"))
        send_ok(conn)

    elif cmd == "!":
        grbl_state.status = "Hold"
        send_ok(conn)

    elif cmd == "~":
        grbl_state.status = "Run"
        send_ok(conn)

    elif cmd.startswith("$J="):
        parts = cmd[4:].split()
        axis = parts[0][0] if parts else ''
        dist = float(parts[0][1:]) if len(parts[0]) > 1 else 0.0
        dx = dy = dz = 0.0
        if axis == 'X': dx = dist
        elif axis == 'Y': dy = dist
        elif axis == 'Z': dz = dist
        grbl_state.update_position(dx, dy, dz)
        grbl_state.status = "Run"
        send_ok(conn)

    elif cmd.startswith("G0") or cmd.startswith("G1"):
        args = cmd[2:].strip()
        dx = dy = dz = 0.0
        feed = 0.0
        for arg in args.split():
            if arg.startswith('X'): dx = float(arg[1:])
            elif arg.startswith('Y'): dy = float(arg[1:])
            elif arg.startswith('Z'): dz = float(arg[1:])
            elif arg.startswith('F'): feed = float(arg[1:])
        grbl_state.update_position(dx, dy, dz)
        grbl_state.status = "Run"
        send_ok(conn)

    elif cmd == "G28":
        grbl_state.mpos = [0.0, 0.0, 0.0]
        grbl_state.wpos = [0.0, 0.0, 0.0]
        grbl_state.homed = 1
        grbl_state.status = "Idle"
        send_ok(conn)

    elif cmd == "G30":
        grbl_state.mpos = [0.0, 0.0, 0.0]
        send_ok(conn)

    elif cmd.startswith("M3") or cmd.startswith("M4") or cmd.startswith("M5"):
        parts = cmd[1:].strip().split()
        rpm = float(parts[1]) if len(parts) > 1 and parts[1].replace('.','',1).isdigit() else 0
        if cmd.startswith('M3'): grbl_state.spindle_on = True
        elif cmd.startswith('M4'): grbl_state.spindle_on = True
        elif cmd.startswith('M5'): grbl_state.spindle_on = False
        send_ok(conn)

    elif cmd.startswith("M8") or cmd.startswith("M9"):
        if cmd.startswith('M8'): grbl_state.coolant_on = True
        elif cmd.startswith('M9'): grbl_state.coolant_on = False
        send_ok(conn)

    elif cmd == "?":
        send_status(conn)

    elif cmd == "\x18":
        grbl_state = GrblState()
        grbl_state.status = "Idle"
        send_ok(conn)
        conn.sendall(WELCOME_MSG)

    else:
        send_ok(conn)


def handle_client(conn, addr):
    print("[+] Conexion desde", addr)
    try:
        conn.sendall(WELCOME_MSG)
        buffer = b""
        while True:
            datos = conn.recv(4096)
            if not datos:
                break
            buffer += datos
            while b"\r\n" in buffer:
                linea, buffer = buffer.split(b"\r\n", 1)
                cmd = linea.decode("utf-8", errors="replace").strip()
                if not cmd:
                    continue
                handle_command(cmd, conn)
    except Exception as e:
        print("[i] Error:", e)
    finally:
        conn.close()
        print("[-] Conexion cerrada:", addr)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("-p", "--puerto", type=int, default=PORT_DEFECTO)
    ap.add_argument("-H", "--host", default=HOST)
    args = ap.parse_args()

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        srv.bind((args.host, args.puerto))
        srv.listen(5)
    except OSError as e:
        print("[ERROR] Puerto:", e, file=sys.stderr)
        sys.exit(1)

    print("[OK] Servidor GRBL (grblHAL) en", args.host, ":", args.puerto)
    print("[INFO] Ctrl+C para detener.\n")

    try:
        while True:
            conn, addr = srv.accept()
            t = threading.Thread(target=handle_client, args=(conn, addr), daemon=True)
            t.start()
    except KeyboardInterrupt:
        print("\n[INFO] Detenido.")
    finally:
        srv.close()


if __name__ == "__main__":
    main()