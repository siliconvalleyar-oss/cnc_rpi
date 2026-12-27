#!/usr/bin/env python3
"""
Barrido de velocidades SCLK para ST7920, basado en st7920.py que ya funciona.

Cada --period segundos (def: 3) cambia T_HALF, reinicializa el LCD y
reenvía un texto que INCLUYE la velocidad activa. En consola se marca
qué velocidad se está probando en cada paso.

Uso:
    python3 st7920_sweep.py                       # CS activo HIGH (como el original)
    python3 st7920_sweep.py --cs-active-low       # CS activo LOW
    python3 st7920_sweep.py --period 3            # 3 s por velocidad (def)
    python3 st7920_sweep.py --init-graphic        # añade 0x34/0x36 al init
    python3 st7920_sweep.py --once                # una sola vuelta y sale
"""
import argparse
import sys
import time

try:
    import gpiod
    from gpiod.line import Direction, Value
except ImportError:
    print("ERROR: falta gpiod v2. Instalar con 'pip install gpiod'")
    sys.exit(1)

# ---------------------------------------------------------------------------
# Configuración de pines (BCM) — idéntica a st7920.py
# ---------------------------------------------------------------------------
CHIP       = "/dev/gpiochip0"
CS_GPIO    = 8
CLK_GPIO   = 11
DATA_GPIO  = 10

# Direcciones DDRAM del ST7920 en modo texto (4 filas × 16 columnas)
DDRAM_BASE = (0x80, 0x90, 0x88, 0x98)

# Lista de velocidades a barrer. T_HALF = duración de cada semiciclo SCLK.
# De más rápida a más lenta. SCLK nominal = 1 / (2 * T_HALF).
SPEEDS = [
    2e-6,     # ~250 kHz
    5e-6,     # ~100 kHz  (default del st7920.py que funcionó)
    10e-6,    # ~50 kHz
    20e-6,    # ~25 kHz
    50e-6,    # ~10 kHz
    100e-6,   # ~5 kHz
]


# ---------------------------------------------------------------------------
# Driver — copia exacta del que funcionó
# ---------------------------------------------------------------------------
class ST7920:
    def __init__(self, req, cs_gpio, clk_gpio, data_gpio,
                 cs_active_low, t_half):
        self.req       = req
        self.cs_gpio   = cs_gpio
        self.clk_gpio  = clk_gpio
        self.data_gpio = data_gpio
        self.cs_low    = cs_active_low
        self.t_half    = t_half

    def _cs(self, active: bool):
        if self.cs_low:
            v = Value.INACTIVE if active else Value.ACTIVE
        else:
            v = Value.ACTIVE if active else Value.INACTIVE
        self.req.set_value(self.cs_gpio, v)

    def _clk(self, v: bool):
        self.req.set_value(self.clk_gpio,
                           Value.ACTIVE if v else Value.INACTIVE)

    def _data(self, v: bool):
        self.req.set_value(self.data_gpio,
                           Value.ACTIVE if v else Value.INACTIVE)

    def _send_byte(self, b: int):
        for i in range(7, -1, -1):
            self._data((b >> i) & 1)
            time.sleep(self.t_half)
            self._clk(True)
            time.sleep(self.t_half)
            self._clk(False)
            time.sleep(self.t_half)

    def _send_frame(self, sync: int, payload: int):
        self._cs(True)
        time.sleep(self.t_half)
        self._send_byte(sync)
        self._send_byte(payload & 0xF0)
        self._send_byte((payload << 4) & 0xF0)
        time.sleep(self.t_half)
        self._cs(False)
        time.sleep(80e-6)

    def cmd(self, c: int):
        self._send_frame(0xF8, c)

    def data(self, d: int):
        self._send_frame(0xFA, d)

    def init(self, extended: bool = False):
        time.sleep(0.05)
        self.cmd(0x30); time.sleep(0.010)
        self.cmd(0x30); time.sleep(0.0001)
        self.cmd(0x30); time.sleep(0.0001)
        if extended:
            self.cmd(0x34); time.sleep(0.0001)
            self.cmd(0x36); time.sleep(0.0001)
        self.cmd(0x0C); time.sleep(0.0001)
        self.cmd(0x01); time.sleep(0.002)
        self.cmd(0x06); time.sleep(0.0001)

    def clear(self):
        self.cmd(0x01)
        time.sleep(0.002)

    def set_cursor(self, col: int, row: int):
        row &= 3
        col &= 0x0F
        self.cmd(DDRAM_BASE[row] | col)

    def write_str(self, s: str):
        for ch in s:
            self.data(ord(ch) & 0xFF)


# ---------------------------------------------------------------------------
# Reserva de líneas — idéntica a st7920.py
# ---------------------------------------------------------------------------
def request_gpio():
    cfg = {
        CS_GPIO:   gpiod.LineSettings(direction=Direction.OUTPUT,
                                      output_value=Value.INACTIVE),
        CLK_GPIO:  gpiod.LineSettings(direction=Direction.OUTPUT,
                                      output_value=Value.INACTIVE),
        DATA_GPIO: gpiod.LineSettings(direction=Direction.OUTPUT,
                                      output_value=Value.INACTIVE),
    }
    try:
        return gpiod.request_lines(CHIP, consumer="st7920-sweep", config=cfg)
    except Exception as e:
        print(f"ERROR reservando GPIOs: {e}")
        print("Causa probable: SPI0 reclamando GPIO 8 (CS0). Soluciones:")
        print("  a) añadir 'dtoverlay=spi0-0cs' a /boot/firmware/config.txt y reboot")
        print("  b) o deshabilitar SPI0: 'dtparam=spi=off' y reboot")
        print("  c) o mover CS a otro GPIO libre y editar CS_GPIO en este script")
        sys.exit(1)


# ---------------------------------------------------------------------------
# Una prueba concreta: reinicia el LCD a la velocidad dada y escribe texto
# que INCLUYE el T_HALF activo (visible en el propio LCD).
# ---------------------------------------------------------------------------
def probe(req, cs_low: bool, t_half: float, extended: bool, cycle: int):
    lcd = ST7920(req, CS_GPIO, CLK_GPIO, DATA_GPIO,
                 cs_active_low=cs_low, t_half=t_half)
    lcd.init(extended=extended)

    us = t_half * 1e6
    kHz = 1 / (2 * t_half) / 1000

    lcd.set_cursor(0, 0); lcd.write_str(f"ciclo {cycle:03d}")
    lcd.set_cursor(0, 1); lcd.write_str(f"T_HALF={us:.0f}us")
    lcd.set_cursor(0, 2); lcd.write_str(f"~{kHz:.0f}kHz")
    lcd.set_cursor(0, 3); lcd.write_str("ST7920 sweep")


# ---------------------------------------------------------------------------
# main
# ---------------------------------------------------------------------------
def main():
    ap = argparse.ArgumentParser(description="Sweep de velocidades ST7920")
    ap.add_argument("--cs-active-low", action="store_true",
                    help="CS activo BAJO (por defecto: activo HIGH, como st7920.py)")
    ap.add_argument("--init-graphic", action="store_true",
                    help="incluye 0x34/0x36 (extended/graphic mode)")
    ap.add_argument("--period", type=float, default=3.0,
                    help="segundos por velocidad (def: 3)")
    ap.add_argument("--once", action="store_true",
                    help="una sola vuelta y sale")
    args = ap.parse_args()

    cs_low = args.cs_active_low
    cs_str = "LOW" if cs_low else "HIGH"
    print(f"CS activo {cs_str} | init graphic = {args.init_graphic} | "
          f"period = {args.period:.1f} s")
    print("Velocidades:", ", ".join(f"{t*1e6:.0f}µs" for t in SPEEDS))
    print("Cada cambio de velocidad reinicializa el LCD y reenvía el texto.\n")

    req = request_gpio()
    cycle = 0
    with req:
        try:
            while True:
                cycle += 1
                for t_half in SPEEDS:
                    us = t_half * 1e6
                    kHz = 1 / (2 * t_half) / 1000
                    print(f"[ciclo {cycle:03d}] PROBANDO  T_HALF = "
                          f"{us:6.1f} µs   (SCLK ~ {kHz:6.1f} kHz)   "
                          f"-> mirá el LCD AHORA")
                    probe(req, cs_low, t_half, args.init_graphic, cycle)
                    time.sleep(args.period)
                if args.once:
                    print("\n--once: fin del barrido.")
                    return
        except KeyboardInterrupt:
            print("\nBye")


if __name__ == "__main__":
    main()
