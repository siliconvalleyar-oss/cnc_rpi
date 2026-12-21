#!/usr/bin/env python3
"""
Puente TCP <-> Serie para ncSender (GRBL/grblHAL).

Escucha en TCP (por defecto puerto 2323) y reenvía todos los bytes al
puerto serie de la Raspberry Pi (/dev/ttyAMA0 @ 115200). Las respuestas
de la controladora se reenvían de vuelta a ncSender.

Uso:
    python3 grbl_bridge.py
    python3 grbl_bridge.py -p 2323 -s /dev/ttyAMA0 -b 115200
    python3 grbl_bridge.py --simulate
"""

import argparse
import socket
import sys
import threading
import time

try:
    import serial
except ImportError:
    print("[ERROR] Falta pyserial. Instala con: pip3 install pyserial")
    sys.exit(1)


# ---------------- Configuración por defecto ----------------
TCP_HOST    = "0.0.0.0"
TCP_PORT    = 2323
SERIAL_PORT = "/dev/ttyAMA0"
BAUDRATE    = 115200
# -----------------------------------------------------------


# Datos para modo simulación
SIM_SETTINGS = [
    "$0=10", "$1=25", "$2=0", "$3=0", "$4=0", "$5=0", "$6=0",
    "$10=1", "$11=0.010", "$12=0.002", "$13=0", "$20=0",
    "$21=0", "$22=0", "$23=0", "$24=25.0", "$25=500.0",
    "$26=250", "$27=1.0", "$30=1000", "$31=0", "$32=0",
    "$100=250", "$101=250", "$102=250", "$110=1000", "$111=1000",
    "$112=1000", "$120=500", "$121=500", "$122=500", "$130=200",
    "$131=200", "$132=200",
]

SIM_COORDS = [
    "[G54:0.000,0.000,0.000]", "[G55:0.000,0.000,0.000]",
    "[G56:0.000,0.000,0.000]", "[G57:0.000,0.000,0.000]",
    "[G58:0.000,0.000,0.000]", "[G59:0.000,0.000,0.000]",
    "[G28:0.000,0.000,0.000]", "[G30:0.000,0.000,0.000]",
    "[G92:0.000,0.000,0.000]", "[TLO:0.000]",
    "[PRB:0.000,0.000,0.000:0]",
]

SIM_WELCOME = b"Grbl 1.1h ['$' for help]\r\n"
SIM_STATUS  = b"<Idle|MPos:0.000,0.000,0.000|FS:0,0|WCO:0.000,0.000,0.000|Ov:100,100,100>\r\n"


class Bridge:
    def __init__(self, tcp_host, tcp_port, serial_port, baudrate, simulate=False):
        self.tcp_host    = tcp_host
        self.tcp_port    = tcp_port
        self.serial_port = serial_port
        self.baudrate    = baudrate
        self.simulate    = simulate
        self.serial      = None
        self.serial_lock = threading.Lock()
        self.running     = True
        self.current_conn = None

    # ---------------- Serial ----------------
    def open_serial(self):
        if self.simulate:
            print("[MODE] Simulación (sin controlador real)")
            return True
        try:
            self.serial = serial.Serial(
                port=self.serial_port,
                baudrate=self.baudrate,
                bytesize=serial.EIGHTBITS,
                parity=serial.PARITY_NONE,
                stopbits=serial.STOPBITS_ONE,
                timeout=0.05,
                xonxoff=False,
                rtscts=False,
                dsrdtr=False,
            )
            return True
        except serial.SerialException as e:
            print("[ERROR] No se puede abrir {}: {}".format(self.serial_port, e),
                  file=sys.stderr)
            return False

    def close_serial(self):
        if self.serial and self.serial.is_open:
            try:
                self.serial.close()
            except Exception:
                pass

    def drain_serial(self):
        """Descarta datos estancados (p.ej. saludo de arranque viejo)."""
        if self.simulate:
            return
        try:
            for _ in range(2):
                with self.serial_lock:
                    n = self.serial.in_waiting
                    if n > 0:
                        data = self.serial.read(n)
                        print("[i] Descartados {} bytes: {}".format(n, data.hex(" ")))
                time.sleep(0.05)
        except Exception:
            pass

    # ---------------- Simulación ----------------
    def sim_response(self, cmd):
        if cmd == "$G":
            return b"[GC:G0 G54 G17 G21 G90 G94 M5 M9 T0 F0 S0]\r\nok\r\n"
        if cmd == "$I":
            return (b"[VER:1.1h.20190825:]\r\n"
                    b"[OPT:V,15,128]\r\n"
                    b"[NEWOPT:ENUMS,RT+,HOME,ES,REBOOT,EXPR,TC,SED,RTC,ETH,YM,TMC=15,SD]\r\n"
                    b"[FIRMWARE:grblHAL]\r\n"
                    b"ok\r\n")
        if cmd == "$$":
            return "\r\n".join(SIM_SETTINGS).encode() + b"\r\nok\r\n"
        if cmd == "$#":
            return "\r\n".join(SIM_COORDS).encode() + b"\r\nok\r\n"
        if cmd == "$N":
            return b"$N0=\r\n$N1=\r\nok\r\n"
        if cmd == "$L":
            return b"[MSG:Reset to continue]\r\nok\r\n"
        if cmd == "$X":
            return b"[MSG:Caution: Unlocked]\r\nok\r\n"
        if cmd == "$H":
            return b"[MSG:Starting homing cycle]\r\n[MSG:Homing complete]\r\nok\r\n"
        if cmd == "$13":
            return b"$13=0\r\nok\r\n"
        return b"ok\r\n"

    def sim_handle(self, data, conn):
        # 1. Bytes de tiempo real (0x18, 0x3F)
        for b in data:
            if b == 0x18:
                try:
                    conn.sendall(SIM_WELCOME)
                    print("[SIM] Saludo GRBL")
                except Exception:
                    pass
            elif b == 0x3F:
                try:
                    conn.sendall(SIM_STATUS)
                    print("[SIM] Status report")
                except Exception:
                    pass
        # 2. Comandos de línea
        buf = bytes(b for b in data if b not in (0x18, 0x3F))
        while b"\r\n" in buf or b"\n" in buf or b"\r" in buf:
            if b"\r\n" in buf:
                linea, buf = buf.split(b"\r\n", 1)
            elif b"\n" in buf:
                linea, buf = buf.split(b"\n", 1)
            else:
                linea, buf = buf.split(b"\r", 1)
            cmd = linea.decode("utf-8", errors="replace").strip()
            if not cmd:
                continue
            print("[SIM] Comando: {!r}".format(cmd))
            try:
                conn.sendall(self.sim_response(cmd))
            except Exception:
                pass

    # ---------------- Cliente TCP ----------------
    def handle_client(self, conn, addr):
        print("\n[+] Conexión desde {}:{}".format(addr[0], addr[1]))
        self.current_conn = conn

        try:
            conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        except OSError:
            pass

        self.drain_serial()

        stop = threading.Event()

        def tcp_reader():
            try:
                while self.running and not stop.is_set():
                    try:
                        data = conn.recv(1024)
                    except (ConnectionResetError, BrokenPipeError, OSError):
                        break
                    if not data:
                        print("[i] Cliente cerró")
                        break
                    if self.simulate:
                        self.sim_handle(data, conn)
                    else:
                        try:
                            with self.serial_lock:
                                self.serial.write(data)
                            print("[TCP->SER] {}".format(data.hex(" ")))
                        except serial.SerialException as e:
                            print("[!] Error escritura serie: {}".format(e))
                            break
            except Exception as e:
                print("[!] tcp_reader: {}".format(e))
            finally:
                stop.set()

        def serial_reader():
            if self.simulate:
                return
            try:
                while self.running and not stop.is_set():
                    try:
                        with self.serial_lock:
                            n = self.serial.in_waiting
                            data = self.serial.read(n if n > 0 else 1)
                    except (serial.SerialException, OSError):
                        break
                    if data:
                        try:
                            conn.sendall(data)
                        except (ConnectionResetError, BrokenPipeError):
                            break
                        print("[SER->TCP] {}".format(data.hex(" ")))
            except Exception as e:
                print("[!] serial_reader: {}".format(e))
            finally:
                stop.set()

        t1 = threading.Thread(target=tcp_reader, daemon=True)
        t2 = threading.Thread(target=serial_reader, daemon=True)
        t1.start()
        t2.start()

        try:
            while self.running and not stop.is_set():
                time.sleep(0.1)
        except KeyboardInterrupt:
            pass
        finally:
            stop.set()

        t1.join(timeout=1.5)
        t2.join(timeout=1.5)

        try:
            conn.close()
        except Exception:
            pass
        self.current_conn = None
        print("[-] Conexión cerrada: {}:{}\n".format(addr[0], addr[1]))

    # ---------------- Bucle principal ----------------
    def run(self):
        if not self.open_serial():
            return 1

        if not self.simulate:
            time.sleep(0.2)
            with self.serial_lock:
                n = self.serial.in_waiting
                if n > 0:
                    data = self.serial.read(n)
                    print("[i] Descartados {} bytes al arrancar: {}".format(n, data.hex(" ")))

        srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            srv.bind((self.tcp_host, self.tcp_port))
            srv.listen(1)
        except OSError as e:
            print("[ERROR] TCP {}: {}".format(self.tcp_port, e), file=sys.stderr)
            self.close_serial()
            return 1

        print("[OK] Puente GRBL activo")
        print("[OK] TCP: {}:{}".format(self.tcp_host, self.tcp_port))
        if self.simulate:
            print("[OK] Modo: SIMULACIÓN")
        else:
            print("[OK] Serie: {} @ {}".format(self.serial_port, self.baudrate))
        print("[INFO] Ctrl+C para detener.\n")

        try:
            while self.running:
                try:
                    conn, addr = srv.accept()
                except OSError:
                    break
                self.handle_client(conn, addr)
        except KeyboardInterrupt:
            print("\n[INFO] Detenido.")
        finally:
            self.running = False
            if self.current_conn:
                try:
                    self.current_conn.close()
                except Exception:
                    pass
            try:
                srv.close()
            except Exception:
                pass
            self.close_serial()
            print("[OK] Cerrado.")
        return 0


def main():
    ap = argparse.ArgumentParser(
        description="Puente TCP <-> Serie para ncSender (GRBL/grblHAL)."
    )
    ap.add_argument("-H", "--host", default=TCP_HOST,
                    help="Dirección TCP de escucha (def: {})".format(TCP_HOST))
    ap.add_argument("-p", "--puerto", type=int, default=TCP_PORT,
                    help="Puerto TCP (def: {})".format(TCP_PORT))
    ap.add_argument("-s", "--serie", default=SERIAL_PORT,
                    help="Puerto serie (def: {})".format(SERIAL_PORT))
    ap.add_argument("-b", "--baudrate", type=int, default=BAUDRATE,
                    help="Velocidad serie (def: {})".format(BAUDRATE))
    ap.add_argument("--simulate", action="store_true",
                    help="Modo simulación (no usa puerto serie)")
    args = ap.parse_args()

    bridge = Bridge(
        tcp_host=args.host,
        tcp_port=args.puerto,
        serial_port=args.serie,
        baudrate=args.baudrate,
        simulate=args.simulate,
    )
    sys.exit(bridge.run())


if __name__ == "__main__":
    main()

