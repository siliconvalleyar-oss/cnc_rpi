#!/usr/bin/env python3
"""
Emulador de ncSender para GRBL.
Envía el handshake completo y muestra respuestas en hex + texto.

Prueba la cadena:
    PC → puerto serie → (socat PTY) → TCP → Raspberry → /dev/ttyAMA0 → controladora

Uso:
    python3 test_grbl_pc.py                        # usa /dev/ttyUSB99 por defecto
    python3 test_grbl_pc.py -p /dev/ttyUSB0        # si quieres probar el FTDI real
    python3 test_grbl_pc.py -p /dev/ttyUSB99 -b 115200
"""

import argparse
import sys
import time

try:
    import serial
except ImportError:
    print("[ERROR] Falta pyserial. Instala con: pip3 install pyserial")
    sys.exit(1)


def leer_respuesta(ser, timeout=2.0, idle=0.3):
    """Lee hasta que no llegan más datos durante `idle` segundos o se agota `timeout`."""
    inicio = time.time()
    ultimo = inicio
    buf = b""
    while time.time() - inicio < timeout:
        if ser.in_waiting:
            buf += ser.read(ser.in_waiting)
            ultimo = time.time()
        else:
            if time.time() - ultimo > idle:
                break
            time.sleep(0.05)
    return buf


def enviar_y_leer(ser, cmd_bytes, etiqueta, timeout=2.0):
    print("\n[>] {}  ->  {}".format(etiqueta, cmd_bytes.hex(" ")))
    try:
        ser.write(cmd_bytes)
        ser.flush()
    except serial.SerialException as e:
        print("[!] Error al escribir: {}".format(e))
        return b""
    resp = leer_respuesta(ser, timeout=timeout)
    if resp:
        print("[<] {} bytes: {}".format(len(resp), resp.hex(" ")))
        texto = resp.decode("utf-8", errors="replace")
        for linea in texto.splitlines():
            if linea.strip():
                print("    | {}".format(linea))
    else:
        print("[<] (SIN RESPUESTA - timeout)")
    return resp


def main():
    ap = argparse.ArgumentParser(description="Test GRBL desde PC (emulando ncSender)")
    ap.add_argument("-p", "--puerto", default="/dev/ttyUSB99",
                    help="Puerto serie (def: /dev/ttyUSB99 = socat PTY)")
    ap.add_argument("-b", "--baudrate", type=int, default=115200)
    ap.add_argument("-t", "--timeout", type=float, default=2.0)
    args = ap.parse_args()

    print("[i] Abriendo {} @ {} baudios".format(args.puerto, args.baudrate))
    try:
        ser = serial.Serial(
            port=args.puerto,
            baudrate=args.baudrate,
            bytesize=serial.EIGHTBITS,
            parity=serial.PARITY_NONE,
            stopbits=serial.STOPBITS_ONE,
            timeout=0.1,
            xonxoff=False, rtscts=False, dsrdtr=False,
        )
    except serial.SerialException as e:
        print("[ERROR] No se puede abrir {}: {}".format(args.puerto, e))
        sys.exit(1)

    print("[OK] Puerto abierto")
    time.sleep(0.2)

    # Descartar datos viejos
    if ser.in_waiting:
        viejo = ser.read(ser.in_waiting)
        print("[i] Descartados {} bytes iniciales: {}".format(len(viejo), viejo.hex(" ")))

    # ================= FASE 1: Soft-reset =================
    print("\n" + "=" * 60)
    print("FASE 1: Soft-reset (0x18) — como hace ncSender")
    print("=" * 60)
    resp = enviar_y_leer(ser, b"\x18", "Soft-reset", timeout=args.timeout)
    if not resp:
        print("\n[!] Sin respuesta al soft-reset.")
        print("    Comprueba:")
        print("      - ¿Está socat corriendo en la PC?")
        print("      - ¿Está grbl_bridge.py corriendo en la Raspberry?")
        print("      - ¿Está la controladora encendida y en 115200?")
        print("      - ¿Cableado GPIO 14/15 correcto?")
        ser.close()
        sys.exit(1)

    # ================= FASE 2: Handshake GRBL =================
    print("\n" + "=" * 60)
    print("FASE 2: Handshake GRBL completo")
    print("=" * 60)

    comandos = [
        (b"$G\n", "$G   (config actual)"),
        (b"$$\n", "$$   (settings)"),
        (b"$I\n", "$I   (info firmware)"),
        (b"$#\n", "$#   (sistemas de coordenadas)"),
        (b"$13\n", "$13  (report en pulgadas?)"),
        (b"?\n", "?    (reporte de estado)"),
    ]
    ok_count = 0
    for cmd, etiqueta in comandos:
        r = enviar_y_leer(ser, cmd, etiqueta, timeout=args.timeout)
        if r and b"ok" in r:
            ok_count += 1

    print("\n" + "-" * 60)
    print("Resumen handshake: {}/{} comandos respondieron 'ok'".format(ok_count, len(comandos)))
    print("-" * 60)

    # ================= FASE 3: G-code de prueba =================
    print("\n" + "=" * 60)
    print("FASE 3: G-code de prueba")
    print("=" * 60)
    # G-code inofensivo (solo pide posición actual con G0 sin movimiento)
    enviar_y_leer(ser, b"G\n", "G (sin parámetros, info modal)", timeout=args.timeout)
    enviar_y_leer(ser, b"?\n", "? (tras G)", timeout=args.timeout)

    # ================= FASE 4: Interactivo =================
    print("\n" + "=" * 60)
    print("FASE 4: Modo interactivo")
    print("Escribe un comando (G-code o $comando) y pulsa Enter.")
    print("'salir' para terminar. Pulsa '?' sin Enter para estado en tiempo real.")
    print("=" * 60)

    try:
        while True:
            try:
                linea = input("\nGRBL> ")
            except (EOFError, KeyboardInterrupt):
                print()
                break
            linea = linea.strip()
            if not linea:
                continue
            if linea.lower() in ("salir", "exit", "quit"):
                break
            # '?' solo (sin enter) es comando en tiempo real
            if linea == "?":
                enviar_y_leer(ser, b"?", "? (tiempo real)", timeout=args.timeout)
            else:
                enviar_y_leer(ser, (linea + "\n").encode(), linea, timeout=args.timeout)
    except KeyboardInterrupt:
        print("\n[i] Interrumpido por el usuario")

    ser.close()
    print("[OK] Puerto cerrado.")


if __name__ == "__main__":
    main()

