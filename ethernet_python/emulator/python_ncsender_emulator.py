"""
Python ncSender Emulator for Raspberry Pi CNC Controller
Communicates via /dev/ttyS0 or /dev/ttyAMA0 at 115200 baud
Sends the ncSender handshake sequence and responds to status queries.
"""

import serial
import time
import sys

def main():
    # Configuration
    port = "/dev/ttyAMA0"  # or "/dev/ttyAMA0"
    baud_rate = 115200
    timeout = 5
    
    print(f"ncSender Emulator")
    print(f"Connecting to {port} at {baud_rate} baud...")
    
    try:
        ser = serial.Serial(port, baud_rate, timeout=timeout)
        print(f"Connected to {port}!")
        time.sleep(1)  # Wait for device initialization
        
        # ncSender handshake sequence
        print("\n--- Sending ncSender Handshake Sequence ---")
        
        # 1. Soft reset (0x18) - first thing ncSender sends
        print("1. Sending soft reset (0x18)...")
        ser.write(b'\x18')
        time.sleep(0.5)
        # Read any response
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Response: {len(data)} bytes: {data[:50]}")
        else:
            print("   No immediate response (expected)")
        
        time.sleep(0.5)
        
        # 2. $G command - G-code modes
        print("2. Sending $G (G-code modes)...")
        ser.write(b'$G\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Response: {len(data)} bytes: {data[:100]}")
        else:
            print("   No response yet")
        
        time.sleep(0.5)
        
        # 3. $# command - parameters
        print("3. Sending $# (parameters)...")
        ser.write(b'$#\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Response: {len(data)} bytes: {data[:100]}")
        else:
            print("   No response yet")
        
        time.sleep(0.5)
        
        # 4. $$ command - all settings
        print("4. Sending $$ (all settings)...")
        ser.write(b'$$\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Response: {len(data)} bytes: {data[:100]}")
        else:
            print("   No response yet")
        
        time.sleep(0.5)
        
        # 5. $N0 command - line number start
        print("5. Sending $N0 (line number start)...")
        ser.write(b'$N0\n')
        time.sleep(0.5)
        if ser.in_waiting > 0:
            data = ser.read(ser.in_waiting)
            print(f"   Response: {len(data)} bytes: {data[:100]}")
        else:
            print("   No response yet")
        
        print("\n--- Emulator Complete ---")
        ser.close()
        
    except serial.SerialException as e:
        print(f"Error: Could not open serial port {port}: {e}")
        print("   Try /dev/ttyAMA0 instead of /dev/ttyS0")
        sys.exit(1)
    except KeyboardInterrupt:
        print("\nInterrupted by user")
        try:
            ser.close()
        except:
            pass
        sys.exit(0)

if __name__ == "__main__":
    main()
