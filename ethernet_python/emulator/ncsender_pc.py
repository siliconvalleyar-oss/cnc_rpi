#!/usr/bin/env python3
"""
ncSender PC Emulator
Envía la secuencia handshake ncSender desde una PC hacia la Raspberry Pi
A través del puerto serie (usando FT232RL).

Se ejecuta desde una PC con conexión serial a la Raspberry Pi.
El firmware en la Raspberry Pi debe estar ejecutándose:
    sudo ./bin/App
"""

import sys
import os
import serial
import time

# Configuración del puerto serie
# La PC con FT232RL suele usar /dev/ttyUSB0 en Linux o COM3 en Windows
# La Raspberry Pi usa /dev/ttyAMA0 (o /dev/ttyS0)
# Ajustar PORT según el equipo que ejecuta este script

# Opción A: Si se ejecuta DESDE una PC con FT232RL conectada a la Raspberry Pi:
# PORT = "/dev/ttyUSB0"  # Linux

# Opción B: Si se ejecuta EN la misma Raspberry Pi:
PORT = "/dev/ttyAMA0"  # Raspberry Pi usa este puerto por defecto

# Alternativa para Windows: PORT = "COM3"

BAUD_RATE = 115200
TIMEOUT = 5


def send_handshake(ser):
    """Envía la secuencia handshake completa ncSender"""
    print("=" * 50)
    print("ncSender PC Emulator - Handshake Sequence")
    print("=" * 50)
    print(f"Conectando a {PORT} a {BAUD_RATE} baud...")
    print("Asegúrate de que la Raspberry Pi ejecute: sudo ./bin/App")
    print()

    try:
        ser = serial.Serial(PORT, BAUD_RATE, timeout=5)
        print(f"✅ Puerto serie abierto: {PORT}")
        time.sleep(1)  # Esperar estabilización

        print("\n--- Enviando secuencia ncSender ---\n")

        # 1. Soft reset (0x18) - primer comando ncSender
        print("1. Soft reset (0x18)...")
        ser.write(b'\x18')
        time.sleep(0.5)
        # Leer cualquier respuesta
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Respuesta: {len(data)} bytes: {data[:50]}")
        else:
            print("   No inmediata respuesta (esperado)")

        time.sleep(0.5)

        # 2. $G command - G-code modes
        print("2. Enviando $G (modos G-code)...")
        ser.write(b'$G\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Respuesta: {len(data)} bytes: {data[:100]}")
        else:
            print("   No respuesta todavía")

        time.sleep(0.5)

        # 3. $# command - parameters
        print("3. Enviando $# (parámetros)...")
        ser.write(b'$#\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Respuesta: {len(data)} bytes: {data[:100]}")
        else:
            print("   No respuesta todavía")

        time.sleep(0.5)

        # 4. $$ command - all settings
        print("4. Enviando $$ (todos los ajustes)...")
        ser.write(b'$$\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Respuesta: {len(data)} bytes: {data[:100]}")
        else:
            print("   No respuesta todavía")

        time.sleep(0.5)

        # 5. $N0 command - line number start
        print("5. Enviando $N0 (línea número inicial)...")
        ser.write(b'$N0\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Respuesta: {len(data)} bytes: {data[:100]}")
        else:
            print("   No respuesta todavía")

        print("\n--- Handshake completado ---")
        print("Revisa la consola de la Raspberry Pi para ver las respuestas.")
        ser.close()

    except serial.SerialException as e:
        print(f"\n❌ Error: No se pudo abrir el puerto {PORT}")
        print(f"   Error: {e}")
        print("Posibles causas:")
        print("1. El puerto serie incorrecto - revisar PORT en el script")
        print("2. La Raspberry Pi no está ejecutando './bin/App'")
        print("3. Sin permisos: sudo chmod 666 /dev/ttyAMA0")
        sys.exit(1)
    except KeyboardInterrupt:
        print("\n\nInterrumpido por el usuario")
        try:
            if 'ser' in locals() and ser.isOpen():
                ser.close()
        except:
            pass
        sys.exit(0)


if __name__ == "__main__":
    main()
PYEOF
echo "Archivo creado exitosamente en /mnt/disk/src/raspberry_src/pick_and_place/ethernet_python/emulator/ncsender_pc.py"