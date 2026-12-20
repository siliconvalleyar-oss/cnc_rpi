#!/usr/bin/env python3
"""
Consola serie interactiva para /dev/ttyAMA0 a 115200 baudios.
Envía comandos por línea y muestra en tiempo real todo lo recibido.
"""

import sys
import threading
import time
import serial

# ------------------ Configuración ------------------
PUERTO     = "/dev/ttyAMA0"
BAUDRATE   = 115200
TIMEOUT    = 0.1          # segundos para readline interno
FIN_LINEA  = "\r\n"       # terminador que espera el dispositivo (ajusta si hace falta)
# ---------------------------------------------------

# Evento para detener el hilo lector al salir
ejecutando = True


def lector(ser: serial.Serial) -> None:
    """Hilo que lee continuamente del puerto y muestra lo recibido."""
    global ejecutando
    buffer = b""
    while ejecutando:
        try:
            # Leer lo que haya disponible (no bloqueante gracias al timeout)
            datos = ser.read(ser.in_waiting or 1)
            if datos:
                buffer += datos
                # Imprimir todo lo recibido, tal cual, sin esperar a '\n'
                # para no perder información si el dispositivo no termina en salto
                sys.stdout.write(datos.decode("utf-8", errors="replace"))
                sys.stdout.flush()
        except serial.SerialException as e:
            print(f"\n[ERROR] Puerto serie: {e}", file=sys.stderr)
            ejecutando = False
            break
        except Exception as e:
            print(f"\n[ERROR] Lector: {e}", file=sys.stderr)
            ejecutando = False
            break
    # Aviso cuando se sale del bucle
    if not ejecutando:
        print("\n[Lector detenido]")


def main() -> None:
    global ejecutando

    # 1. Abrir el puerto
    try:
        ser = serial.Serial(
            port=PUERTO,
            baudrate=BAUDRATE,
            bytesize=serial.EIGHTBITS,
            parity=serial.PARITY_NONE,
            stopbits=serial.STOPBITS_ONE,
            timeout=TIMEOUT,
            xonxoff=False,
            rtscts=False,
            dsrdtr=False,
        )
    except serial.SerialException as e:
        print(f"[ERROR] No se puede abrir {PUERTO}: {e}", file=sys.stderr)
        sys.exit(1)

    print(f"[OK] Conectado a {PUERTO} a {BAUDRATE} baudios.")
    print("Escribe un comando y pulsa Enter para enviarlo.")
    print("Comandos especiales: salir / exit / Ctrl+C para terminar.\n")

    # 2. Lanzar hilo lector en segundo plano
    hilo = threading.Thread(target=lector, args=(ser,), daemon=True)
    hilo.start()

    try:
        # 3. Bucle principal: leer del teclado y enviar
        while True:
            try:
                linea = input()
            except EOFError:
                break
            if linea.strip().lower() in ("salir", "exit", "quit"):
                break
            # Añadir terminador y codificar
            mensaje = (linea + FIN_LINEA).encode("utf-8")
            try:
                ser.write(mensaje)
                ser.flush()
            except serial.SerialException as e:
                print(f"\n[ERROR] Envío: {e}", file=sys.stderr)
                break
    except KeyboardInterrupt:
        print("\n[INFO] Interrumpido por el usuario.")
    finally:
        # 4. Cierre ordenado
        ejecutando = False
        time.sleep(0.2)          # dar tiempo al hilo lector
        try:
            ser.close()
        except Exception:
            pass
        print("[OK] Puerto cerrado. Fin.")


if __name__ == "__main__":
    main()
