#!/usr/bin/env python3
"""
Servidor GRBL para ncSender v6.
Simula un controlador grblHAL para completar la vinculación.
"""

import argparse
import socket
import sys
import threading

GRBL_VERSION = "1.1h"
WELCOME_MSG  = "Grbl {} ['$' for help]\r\n".format(GRBL_VERSION).encode()
PORT_DEFECTO = 2323
HOST         = "0.0.0.0"

SETTINGS = [
    "$0=10", "$1=25", "$2=0", "$3=0", "$4=0", "$5=0", "$6=0",
    "$10=1", "$11=0.010", "$12=0.002", "$13=0", "$20=0",
    "$21=0", "$22=0", "$23=0", "$24=25.0", "$25=500.0",
    "$26=250", "$27=1.0", "$30=1000", "$31=0", "$32=0",
    "$100=250", "$101=250", "$102=250", "$110=1000", "$111=1000",
    "$112=1000", "$120=500", "$121=500", "$122=500", "$130=200",
    "$131=200", "$132=200",
]

COORD_SYSTEMS = [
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

# --- NUEVO: Respuesta de estado compatible con grblHAL ---
# Incluye WCO (Work Coordinate Offset) y Ov (Overrides)
STATUS_REPORT = "<Idle|MPos:0.000,0.000,0.000|FS:0,0|WCO:0.000,0.000,0.000|Ov:100,100,100>"

def enviar(conn, texto):
    try:
        data = (texto + "\r\n").encode("utf-8")
        print("[>] Enviando: {}".format(data.hex(" ")))
        conn.sendall(data)
    except OSError:
        pass

def manejar_conexion(conn, addr):
    print("\n[+] Conexión desde {}:{}".format(addr[0], addr[1]))
    enviar(conn, WELCOME_MSG.decode().strip())

    buffer = b""
    try:
        while True:
            datos = conn.recv(1024)
            if not datos:
                print("[i] Cliente cerró la conexión.")
                break

            print("[<] Recibido ({} bytes): {}".format(len(datos), datos.hex(" ")))

            # Soft-Reset
            if b"\x18" in datos:
                print("[*] Soft-Reset (0x18). Reenviando saludo GRBL.")
                enviar(conn, WELCOME_MSG.decode().strip())
                buffer = b""
                datos = datos.replace(b"\x18", b"")
                if not datos:
                    continue

            # Comando en tiempo real '?' (estado)
            if b"?" in datos:
                for _ in range(datos.count(b"?")):
                    # --- CORREGIDO: Enviar reporte de estado completo ---
                    enviar(conn, STATUS_REPORT)
                datos = datos.replace(b"?", b"")
                if not datos:
                    continue

            buffer += datos

            # Comandos de línea
            while b"\r\n" in buffer or b"\n" in buffer or b"\r" in buffer:
                if b"\r\n" in buffer:
                    linea, buffer = buffer.split(b"\r\n", 1)
                elif b"\n" in buffer:
                    linea, buffer = buffer.split(b"\n", 1)
                else:
                    linea, buffer = buffer.split(b"\r", 1)

                cmd = linea.decode("utf-8", errors="replace").strip()
                if not cmd:
                    continue
                print("[*] Comando: {!r}".format(cmd))

                if cmd == "$G":
                    enviar(conn, "[GC:G0 G54 G17 G21 G90 G94 M5 M9 T0 F0 S0]")
                    enviar(conn, "ok")
                elif cmd == "$I":
                    # --- CORREGIDO: Añadir FIRMWARE:grblHAL ---
                    enviar(conn, "[VER:1.1h.20190825:]")
                    enviar(conn, "[OPT:V,15,128]")
                    enviar(conn, "[NEWOPT:ENUMS,RT+,HOME,ES,REBOOT,EXPR,TC,SED,RTC,ETH,YM,TMC=15,SD]") # Ejemplo de NEWOPT
                    enviar(conn, "[FIRMWARE:grblHAL]")
                    enviar(conn, "ok")
                elif cmd == "$$":
                    for s in SETTINGS:
                        enviar(conn, s)
                    enviar(conn, "ok")
                elif cmd == "$#":
                    for c in COORD_SYSTEMS:
                        enviar(conn, c)
                    enviar(conn, "ok")
                elif cmd == "$N":
                    enviar(conn, "$N0=")
                    enviar(conn, "$N1=")
                    enviar(conn, "ok")
                elif cmd == "$L":
                    enviar(conn, "[MSG:Reset to continue]")
                    enviar(conn, "ok")
                elif cmd == "$X":
                    enviar(conn, "[MSG:Caution: Unlocked]")
                    enviar(conn, "ok")
                elif cmd == "$H":
                    enviar(conn, "[MSG:Starting homing cycle]")
                    enviar(conn, "[MSG:Homing complete]")
                    enviar(conn, "ok")
                else:
                    enviar(conn, "ok")

    except (ConnectionResetError, BrokenPipeError) as e:
        print("[i] Conexión reseteada: {}".format(e))
    finally:
        conn.close()
        print("[-] Conexión cerrada: {}:{}\n".format(addr[0], addr[1]))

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
        print("[ERROR] No se puede abrir el puerto {}: {}".format(args.puerto, e),
              file=sys.stderr)
        sys.exit(1)

    print("[OK] Servidor GRBL (grblHAL) escuchando en {}:{}".format(args.host, args.puerto))
    print("[INFO] Ctrl+C para detener.\n")

    try:
        while True:
            conn, addr = srv.accept()
            t = threading.Thread(target=manejar_conexion, args=(conn, addr),
                                 daemon=True)
            t.start()
    except KeyboardInterrupt:
        print("\n[INFO] Detenido.")
    finally:
        srv.close()

if __name__ == "__main__":
    main()
