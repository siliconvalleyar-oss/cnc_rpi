#!/usr/bin/env python3
"""
Servidor GRBL para ncSender.
Maneja Soft-Reset (0x18), comandos de línea ($G, $$, etc.)
y comandos en tiempo real como ? (0x3F).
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

            # 1. Soft-Reset (0x18)
            if b"\x18" in datos:
                print("[*] Soft-Reset (0x18) detectado. Reenviando saludo GRBL.")
                enviar(conn, WELCOME_MSG.decode().strip())
                buffer = b""
                datos = datos.replace(b"\x18", b"")
                if not datos:
                    continue

            # 2. Comando en tiempo real '?' (0x3F): se procesa al instante
            if b"?" in datos:
                print("[*] Comando en tiempo real '?' detectado. Enviando estado.")
                # Se responde una vez por cada '?' recibido en este bloque
                for _ in range(datos.count(b"?")):
                    enviar(conn, "<Idle|MPos:0.000,0.000,0.000|FS:0,0>")
                # Se eliminan los '?' del flujo para que no interfieran
                datos = datos.replace(b"?", b"")
                if not datos:
                    continue

            buffer += datos

            # 3. Líneas completas (comandos normales)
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
                elif cmd == "$$":
                    for s in SETTINGS:
                        enviar(conn, s)
                    enviar(conn, "ok")
                elif cmd == "$I":
                    enviar(conn, "[VER:1.1h.20190825:]")
                    enviar(conn, "[OPT:V,15,128]")
                    enviar(conn, "ok")
                elif cmd == "$X":
                    enviar(conn, "[MSG:Caution: Unlocked]")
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

    print("[OK] Servidor GRBL escuchando en {}:{}".format(args.host, args.puerto))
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
