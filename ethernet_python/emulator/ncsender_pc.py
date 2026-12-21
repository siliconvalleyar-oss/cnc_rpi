#!/usr/bin/env python3
"""
ncSender PC Emulator
Envía la secuencia handshake ncSender desde una PC hacia la Raspberry Pi
A través del puerto serie /dev/ttyAMA0 (o /dev/ttyS0).

Se ejecuta desde una PC con conexión serial a la Raspberry Pi.
El firmware en la Raspberry Pi ya está preparado para recibir el handshake.

Usage:
    python3 ncsender_pc.py
    
El firmware debe estar corriendo en la Raspberry Pi:
    sudo ./bin/App
"""

import sys
import os
import serial
import time

# Configuración del puerto serie
# La Raspberry Pi usa /dev/ttyAMA0 (RPi 3/4/5) o /dev/ttyS0 (compatibilidad)
# Desde una PC con adapter USB-serial, el puerto depende del sistema:
# - Linux: /dev/ttyUSB0 o /dev/ttyACM0
# - Windows: COM3, COM4, etc.

# Configuración por defecto - ajustar según la conexión real
#PORT = "/dev/ttyAMA0"  # Cuando se ejecuta en la propia Raspberry Pi
PORT = "/dev/ttyUSB0"  # Cuando se ejecuta desde PC con adapter USB-serial
# PORT = "COM3"  # Cuando se ejecuta desde PC con Windows

BAUD_RATE = 115200
TIMEOUT = 5

def send_handshake(ser):
    """Envía la secuencia completa handshake ncSender"""
    print("=" * 50)
    print("ncSender PC Emulator - Handshake Sequence")
    print("=" * 50)
    print(f"Conectando a {PORT} a {BAUD_RATE} baud...")
    print("Asegúrate de que la Raspberry Pi ejecute: sudo ./bin/App")
    print()
    
    try:
        ser = serial.Serial(PORT, BAUD_RATE, timeout=TIMEOUT)
        print(f"✅ Puerto serie abierto: {PORT}")
        time.sleep(1)  # Esperar estabilización
        
        print("\n--- Enviando secuencia ncSender ---\n")
        
        # 1. Soft reset (0x18) - primer comando ncSender
        print("1. Soft reset (0x18)...")
        ser.write(b'\x18')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Respuesta: {len(data)} bytes: {data[:80]}")
        
        time.sleep(0.5)
        
        # 2. $G - G-code modes
        print("2. $G (modos G-code)...")
        ser.write(b'$G\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Respuesta: {len(data)} bytes: {data[:100]}")
        
        time.sleep(0.5)
        
        # 3. $# command - parameters
        print("3. $# (parámetros)...")
        ser.write(b'$#\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Respuesta: {len(data)} bytes: {data[:100]}")
        
        time.sleep(0.5)
        
        # 4. $$ command - all settings
        print("4. $$ (todos los ajustes)...")
        ser.write(b'$$\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Respuesta: {len(data)} bytes: {data[:100]}")
        
        time.sleep(0.5)
        
        # 5. $N0 command - line number start
        print("5. $N0 (número de línea inicial)...")
        ser.write(b'$N0\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Respuesta: {len(data)} bytes: {data[:100]}")
        
        print("\n--- Handshake completado ---")
        print("Revisa la consola de la Raspberry Pi para ver las respuestas.")
        
        ser.close()
        return True
        
    except serial.SerialException as e:
        print(f"\n❌ Error de puerto serie: {e}")
        print("Posibles causas:")
        print("1. El puerto serie incorrecto - revisar PORT en el script")
        print("2. La Raspberry Pi no está ejecutando './bin/App'")
        print("3. Sin permisos: sudo chmod 666 /dev/ttyAMA0")
        print("4. El firmware aún no ha inicializado el serial")
        return False
    except KeyboardInterrupt:
        print("\n\nInterrumpido por el usuario")
        try:
            if 'ser' in locals() and ser.isOpen():
                ser.close()
        except:
            pass
        return False

def main():
    print("=" * 50)
    print("ncSender PC Emulator - para Raspberry Pi CNC")
    print("=" * 50)
    print()
    print("Este script se ejecuta DESDE una PC y se comunica")
    print("con la Raspberry Pi a través del puerto serie.")
    print("El firmware en la RPi debe estar ya ejecutándose.")
    print()
    print("Handshake ncSender sequence:")
    print("  1. 0x18 (soft reset)")
    print("  2. $G (G-code modes)")
    print("  3. $# (parameters)")
    print("  4. $$ (all settings)")
    print("  5. $N0 (line number start)")
    print()
    
    # Intentar conectar
    success = send_handshake(None)
    
    if success:
        print("\n✅ Secuencia ncSender completada desde PC")
    else:
        print("\n❌ No se pudo completar la secuencia")
        print("Revisar configuración de puerto serie")
    
    print("\n--- Fin del emulador PC ---")

if __name__ == "__main__":
    main()
