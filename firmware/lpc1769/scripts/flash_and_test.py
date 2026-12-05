#!/usr/bin/env python3
"""Flashea el LPC1769 por ISP y ejecuta la prueba automática del eje.

Pasos:

1. Localiza (o compila con --build) ``build/cnc_lpc1769.bin`` y verifica el
   checksum de arranque del LPC en 0x1C.
2. Detecta el puerto USB-serie y programa la placa con ``lpc21isp``. El
   LPC1769 debe estar en modo ISP: **P2.10 a GND al resetear**.
3. Espera la línea de arranque (versión y calibración en flash), envía
   ``PROBE`` y comprueba que informa de los dos sensores (P0.7 y P0.8).
4. Con ``--home`` envía ``G28``, espera la calibración, contrasta el
   recorrido medido con la tabla de referencia (``--expected-travel``,
   ``--travel-tolerance``) y verifica el origen y un ``M114``.
5. Con ``--persist`` pide pulsar RESET y comprueba que la flash conserva la
   calibración (mismos pasos de recorrido y origen).

Uso típico:

    ./scripts/flash_and_test.py --build --home --persist
    ./scripts/flash_and_test.py --home --expected-travel 620 --travel-tolerance 15

Sin placa conectada, ``--check`` informa del entorno y ``--selftest`` valida
los parsers de la consola sin abrir el puerto.

Códigos de salida: 0 correcto, 1 fallo de prueba, 2 entorno incompleto.
"""

from __future__ import annotations

import argparse
import glob
import os
import re
import shutil
import struct
import subprocess
import sys
import time

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
FIRMWARE_DIR = os.path.dirname(SCRIPT_DIR)
BIN_PATH = os.path.join(FIRMWARE_DIR, "build", "cnc_lpc1769.bin")

BAUD = 115200
ISP_SPEED = "115200"
ISP_XTAL = "12000"

# Tabla de referencia de docs/HARDWARE.md (calibración simulada, --release 40
# y antirrebote de 5 muestras). En placa se acepta una diferencia pequeña.
REFERENCE_TRAVEL = 604
REFERENCE_TOLERANCE = 10

# Salidas del firmware (main.cpp / gcode_interpreter.cpp).
# La línea de arranque trae versión y calibración juntas: es la única que hay
# que leer para saber el firmware y la flash.
RE_START = re.compile(
    r"CNC Controller v(?P<version>\S+)[^\n]*?: "
    r"(?:recorrido (?P<travel>\d+) pasos, origen (?P<origin>-?\d+) pasos"
    r"|(?P<nocal>sin calibración[^\n]*))"
)
RE_P07 = re.compile(
    r"P0\.7 derecho\s*:\s*(ACTIVO|libre)\s*\(nivel (HIGH|LOW)\)"
)
RE_P08 = re.compile(
    r"P0\.8 izquierdo\s*:\s*(ACTIVO|libre)\s*\(nivel (HIGH|LOW)\)"
)
# G28 puede acabar bien o informar calibración incompleta: se esperan ambas
# a la vez para no quedarse esperando el timeout de un final que ya llegó.
RE_G28_ANY = re.compile(
    r"(?P<ok>G28: origen en el paso (-?\d+), recorrido (\d+) pasos)"
    r"|(?P<fail>G28: calibración incompleta)"
)
RE_M114 = re.compile(r"X = (-?[\d.]+) mm \(paso (-?\d+), recorrido \d+ pasos\)")
RE_UART_DROPPED = re.compile(r"UART: (\d+) caracteres descartados")
RE_PROMPT = re.compile(r">\s*$", re.MULTILINE)

OK = "  [ OK ]"
FAIL = "  [FALLO]"
WARN = "  [AVISO]"


class EnvError(Exception):
    """Falta una herramienta, el puerto o el binario."""


# ---------------------------------------------------------------------------
# Utilidades
# ---------------------------------------------------------------------------


def say(message: str) -> None:
    print(message, flush=True)


def travel_within(travel: int, expected: int, tolerance: int) -> bool:
    """¿El recorrido medido cae dentro de la tolerancia de la referencia?"""
    return abs(travel - expected) <= tolerance


def check_bin_checksum(path: str) -> int:
    """Comprueba que la suma de las 8 primeras palabras sea 0."""
    with open(path, "rb") as handle:
        data = handle.read(32)
    if len(data) < 32:
        raise EnvError(f"{path} es demasiado corto para tener vector table.")
    words = struct.unpack_from("<8I", data, 0)
    total = sum(words) & 0xFFFFFFFF
    if total != 0:
        raise EnvError(
            f"checksum de arranque inválido en {path}: "
            f"la suma de las 8 primeras palabras es 0x{total:08X}."
        )
    return words[7]


def find_port(explicit: str | None) -> str:
    if explicit:
        if not os.path.exists(explicit):
            raise EnvError(f"el puerto {explicit} no existe.")
        return explicit

    candidates = sorted(glob.glob("/dev/ttyUSB*") + glob.glob("/dev/ttyACM*"))
    if not candidates:
        raise EnvError(
            "no hay puerto USB-serie (/dev/ttyUSB* ni /dev/ttyACM*). "
            "Conecte el adaptador y vuelva a intentarlo."
        )
    if len(candidates) > 1:
        raise EnvError(
            "hay varios puertos serie: " + ", ".join(candidates) +
            ". Elija uno con --port."
        )
    return candidates[0]


def build_firmware() -> None:
    say("Compilando el firmware...")
    result = subprocess.run(
        ["make", "-C", FIRMWARE_DIR],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
    )
    if result.returncode != 0:
        say(result.stdout)
        raise EnvError("la compilación del firmware falló.")
    for line in result.stdout.splitlines():
        if "text" in line and "data" in line:
            say("  " + line.strip())


# ---------------------------------------------------------------------------
# Consola serie
# ---------------------------------------------------------------------------


class Console:
    def __init__(self, port: str, echo: bool = True) -> None:
        import serial  # importado aquí para que --selftest funcione sin pyserial

        self.echo = echo
        self.ser = serial.Serial(port, BAUD, timeout=0.1)
        # No se descarta el buffer de entrada: la placa puede haber impreso el
        # banner entre el final de lpc21isp y la apertura del puerto.
        self.pending = ""  # texto recibido y aún no consumido por wait_for

    def close(self) -> None:
        self.ser.close()

    def send(self, line: str) -> None:
        say(f">>> {line}")
        self.ser.write((line + "\r\n").encode("ascii"))
        self.ser.flush()

    def wait_for(self, pattern: re.Pattern[str], timeout: float,
                 label: str) -> re.Match[str] | None:
        """Lee hasta que ``pattern`` aparezca o venza el tiempo.

        Lo que llega después del patrón queda en ``self.pending`` para la
        siguiente espera: un mismo bloque de la consola puede traer varias
        líneas (por ejemplo las de PROBE).
        """
        deadline = time.time() + timeout
        while True:
            match = pattern.search(self.pending)
            if match:
                self.pending = self.pending[match.end():]
                return match
            if time.time() >= deadline:
                break
            chunk = self.ser.read(self.ser.in_waiting or 1)
            if not chunk:
                continue
            text = chunk.decode("utf-8", "replace")
            self.pending += text
            if len(self.pending) > 8192:
                self.pending = self.pending[-4096:]
            if self.echo:
                sys.stdout.write(text)
                sys.stdout.flush()
        say(f"\n  (sin respuesta esperando {label} tras {timeout:.0f} s)")
        return None


# ---------------------------------------------------------------------------
# Pruebas
# ---------------------------------------------------------------------------


def wait_ready(console: Console) -> str | None:
    """Espera la línea de arranque; si ya estaba arrancada, el prompt."""
    start = console.wait_for(RE_START, 15.0, "la línea de arranque")
    if start:
        say(f"{OK} firmware {start.group('version')} en marcha")
        if start.group("nocal"):
            say(f"{WARN} la flash no tiene calibración; use --home para G28.")
        else:
            say(f"{OK} flash: recorrido {start.group('travel')} pasos, "
                f"origen {start.group('origin')} pasos")
        return start.group("version")

    # El banner solo se imprime al arrancar: si la placa ya estaba en marcha
    # (por ejemplo con --no-flash) basta con el prompt.
    console.send("")
    if console.wait_for(RE_PROMPT, 3.0, "el prompt"):
        say(f"{WARN} la placa ya estaba arrancada; no se vio el banner. "
            "Reinicie para comprobar la versión.")
        return None

    raise AssertionError(
        "no llegó el banner. Compruebe que el jumper de ISP está retirado, "
        "que el firmware arrancó (checksum válido) y que el puerto es el "
        "correcto."
    )


def test_probe(console: Console) -> None:
    say("\n== PROBE: sensores ==")
    console.send("PROBE")
    right = console.wait_for(RE_P07, 5.0, "P0.7")
    left = console.wait_for(RE_P08, 5.0, "P0.8")

    if not right or not left:
        raise AssertionError("PROBE no informó de los dos sensores.")

    for name, match in (("P0.7 (derecho)", right), ("P0.8 (izquierdo)", left)):
        level = match.group(2)
        active = match.group(1) == "ACTIVO"
        say(f"{OK} {name}: {match.group(1)} (nivel {level})")
        # Un eje apoyado en un tope puede arrancar activo; solo avisamos.
        if active and level == "LOW":
            say(f"{WARN} {name} ya está activo en reposo: revise el tope o "
                "el cableado antes de mover el eje.")

    dropped = console.wait_for(RE_UART_DROPPED, 5.0, "el contador UART")
    if not dropped:
        say(f"{WARN} el firmware no informa de caracteres descartados.")
    elif int(dropped.group(1)) > 0:
        say(f"{WARN} se descartaron {dropped.group(1)} caracteres: el buffer "
            "de 256 B se llenó (revise el flujo de comandos).")
    else:
        say(f"{OK} UART: 0 caracteres descartados")


def test_home(console: Console, timeout: float, expected_travel: int,
              tolerance: int) -> tuple[int, int]:
    say("\n== G28: calibración de los dos topes ==")
    say("El eje se moverá hasta los topes. No introduzca las manos.")
    console.send("G28")
    match = console.wait_for(RE_G28_ANY, timeout, "el fin de G28")
    if not match:
        raise AssertionError(
            f"G28 no terminó en {timeout:.0f} s; revise topes, cableado y "
            "que el driver reciba alimentación."
        )
    if match.group("fail"):
        raise AssertionError(
            "G28 informó calibración incompleta: algún tope no se detectó."
        )
    origin, travel = int(match.group(2)), int(match.group(3))
    if travel <= 0:
        raise AssertionError(f"recorrido inválido: {travel} pasos.")
    say(f"{OK} G28: origen {origin}, recorrido {travel} pasos")

    # Contraste con la tabla de referencia de docs/HARDWARE.md.
    if expected_travel <= 0:
        say(f"{WARN} comprobación del recorrido desactivada "
            f"(--expected-travel 0).")
    elif not travel_within(travel, expected_travel, tolerance):
        raise AssertionError(
            f"recorrido medido {travel} pasos fuera de la referencia "
            f"{expected_travel} ± {tolerance} pasos "
            f"(diferencia {travel - expected_travel:+d}). Revise rozamiento, "
            "corriente del driver o pasos perdidos; si la mecánica es "
            "distinta, ajuste --expected-travel o --travel-tolerance."
        )
    else:
        say(f"{OK} recorrido {travel} pasos dentro de la referencia "
            f"{expected_travel} ± {tolerance} pasos "
            f"({travel - expected_travel:+d})")

    console.send("M114")
    m114 = console.wait_for(RE_M114, 5.0, "M114")
    if not m114:
        raise AssertionError("M114 no informó de la posición.")
    if int(m114.group(2)) != origin:
        raise AssertionError(
            f"M114 dice paso {m114.group(2)} pero G28 dejó el eje en {origin}."
        )
    say(f"{OK} M114: X = {m114.group(1)} mm (paso {m114.group(2)})")
    return origin, travel


def test_persistence(console: Console, origin: int, travel: int) -> None:
    say("\n== Persistencia en flash ==")
    say("Pulse RESET en la placa (o desconecte y reconecte la alimentación) "
        "para reiniciar el firmware.")
    start = None
    for attempt in range(1, 3):
        console.ser.reset_input_buffer()
        console.pending = ""
        start = console.wait_for(RE_START, 45.0,
                                 "la línea de arranque tras el reset")
        if start:
            break
        if attempt == 1:
            say("  Pulse RESET otra vez mientras el script espera.")
    if not start:
        raise AssertionError(
            "no reinició: pulse RESET y compruebe que la consola sigue a 115200."
        )
    if start.group("nocal"):
        raise AssertionError(
            "tras el reset no se leyó una calibración válida de la flash."
        )
    saved_travel = int(start.group("travel"))
    saved_origin = int(start.group("origin"))
    if (saved_travel, saved_origin) != (travel, origin):
        raise AssertionError(
            f"la flash conserva recorrido {saved_travel} y origen "
            f"{saved_origin}; se esperaba {travel} y {origin}."
        )
    say(f"{OK} flash: recorrido {saved_travel}, origen {saved_origin} tras reset")


# ---------------------------------------------------------------------------
# Modos
# ---------------------------------------------------------------------------


def selftest() -> int:
    """Valida los parsers con salidas de ejemplo, sin hardware."""
    samples = [
        (RE_START, "CNC Controller v1.1.0-lpc1769 (LPC1769): recorrido 604 "
                   "pasos, origen -45 pasos\n", 4),
        (RE_START, "CNC Controller v1.1.0-lpc1769 (LPC1769): recorrido 604 "
                   "pasos, origen -45 pasos (7.55 mm)\n", 4),
        (RE_START, "CNC Controller v1.1.0-lpc1769 (LPC1769): sin calibración "
                   "en flash; ejecute G28\n", 4),
        (RE_P07, "      P0.7 derecho  : libre (nivel HIGH)\n", 2),
        (RE_P08, "      P0.8 izquierdo: ACTIVO (nivel LOW)\n", 2),
        (RE_G28_ANY, "G28: origen en el paso -45, recorrido 604 pasos.\n", 4),
        (RE_G28_ANY, "G28: calibración incompleta; el eje no quedó "
                     "referenciado.\n", 4),
        (RE_UART_DROPPED, "      UART: 3 caracteres descartados\n", 1),
        (RE_M114, "X = 0.000 mm (paso -45, recorrido 604 pasos)\n", 2),
    ]
    failures = 0
    for pattern, text, groups in samples:
        match = pattern.search(text)
        if not match or (groups and len(match.groups()) != groups):
            say(f"{FAIL} el parser {pattern.pattern!r} no acepta {text!r}")
            failures += 1
        else:
            say(f"{OK} {pattern.pattern}")

    if RE_P07.search("      P0.7 derecho  : libre HIGH\n"):
        say(f"{FAIL} RE_P07 acepta una línea sin nivel crudo")
        failures += 1
    else:
        say(f"{OK} RE_P07 rechaza líneas incompletas")

    # Tolerancia del recorrido contra la referencia.
    tolerance_failures = 0
    for travel, expected, tolerance, ok in (
        (604, 604, 10, True),
        (614, 604, 10, True),
        (594, 604, 10, True),
        (615, 604, 10, False),
        (593, 604, 10, False),
        (604, 604, 0, True),
        (605, 604, 0, False),
    ):
        if travel_within(travel, expected, tolerance) != ok:
            say(f"{FAIL} travel_within({travel}, {expected}, {tolerance}) "
                f"debería ser {ok}")
            tolerance_failures += 1
    if tolerance_failures:
        failures += tolerance_failures
    else:
        say(f"{OK} tolerancia del recorrido "
            f"(referencia {REFERENCE_TRAVEL} pasos)")

    if failures:
        say(f"\n{failures} comprobación(es) fallida(s).")
        return 1
    say("\nParsers correctos.")
    return 0


def check_environment(args: argparse.Namespace) -> int:
    say("Comprobando el entorno de flasheo:")
    problems = 0

    for tool in ("make", "arm-none-eabi-g++"):
        if shutil.which(tool):
            say(f"{OK} {tool}")
        else:
            say(f"{FAIL} falta {tool}")
            problems += 1

    if shutil.which("lpc21isp"):
        say(f"{OK} lpc21isp")
    else:
        say(f"{FAIL} falta lpc21isp (paquete lpc21isp)")
        problems += 1

    try:
        import serial  # noqa: F401
        say(f"{OK} pyserial {serial.__version__}")
    except ImportError:
        say(f"{FAIL} falta pyserial (pip install pyserial)")
        problems += 1

    if os.path.exists(BIN_PATH):
        try:
            checksum = check_bin_checksum(BIN_PATH)
            size = os.path.getsize(BIN_PATH)
            say(f"{OK} {BIN_PATH} ({size} B, checksum 0x{checksum:08X})")
        except EnvError as error:
            say(f"{FAIL} {error}")
            problems += 1
    else:
        say(f"{WARN} {BIN_PATH} no existe; use --build")

    try:
        port = find_port(args.port)
        say(f"{OK} puerto serie {port}")
    except EnvError as error:
        say(f"{FAIL} {error}")
        problems += 1

    plan = "flash + PROBE"
    if args.home:
        plan += " + G28"
        if args.expected_travel > 0:
            plan += (f" (recorrido {args.expected_travel} ± "
                     f"{args.travel_tolerance} pasos)")
    if args.persist:
        plan += " + persistencia"
    say("\nPlan de prueba: " + plan)
    return 0 if problems == 0 else 2


def flash(port: str, args: argparse.Namespace) -> None:
    if not os.path.exists(BIN_PATH):
        raise EnvError(f"no existe {BIN_PATH}; ejecute con --build.")
    check_bin_checksum(BIN_PATH)

    say(f"\n== Flasheo por ISP en {port} ==")
    say("Ponga P2.10 a GND y resetee la placa para entrar en modo ISP.")
    if not args.yes:
        try:
            input("Pulse Enter cuando la placa esté en modo ISP... ")
        except EOFError:
            raise EnvError("se necesita confirmación; use --yes.") from None

    command = [
        "lpc21isp", BIN_PATH, port, args.isp_speed, args.isp_xtal,
    ]
    say("$ " + " ".join(command))
    result = subprocess.run(command, text=True)
    if result.returncode != 0:
        raise AssertionError(
            f"lpc21isp terminó con código {result.returncode}. Revise el "
            "jumper de ISP, el puerto y que ningún terminal tenga abierto "
            "el dispositivo."
        )
    say(f"{OK} firmware grabado; retire el jumper de P2.10 y resetee.")


def main(argv: list[str]) -> int:
    parser = argparse.ArgumentParser(
        description="Flashea y prueba el firmware LPC1769 del eje calibrado."
    )
    parser.add_argument("--port", help="puerto serie (por defecto autodetecta)")
    parser.add_argument("--build", action="store_true",
                        help="compila antes de flashear")
    parser.add_argument("--no-flash", action="store_true",
                        help="no programa la placa, solo prueba")
    parser.add_argument("--home", action="store_true",
                        help="ejecuta G28 (mueve el eje hasta los topes)")
    parser.add_argument("--persist", action="store_true",
                        help="tras G28 pide RESET y verifica la flash "
                             "(implica --home)")
    parser.add_argument("--yes", action="store_true",
                        help="no pide confirmación del modo ISP")
    parser.add_argument("--timeout", type=float, default=180.0,
                        help="segundos máximos para G28 (180 por defecto)")
    parser.add_argument("--expected-travel", type=int,
                        default=REFERENCE_TRAVEL,
                        help="recorrido de referencia en pasos de la tabla de "
                             f"docs/HARDWARE.md ({REFERENCE_TRAVEL}); 0 para "
                             "no comprobarlo")
    parser.add_argument("--travel-tolerance", type=int,
                        default=REFERENCE_TOLERANCE,
                        help="tolerancia del recorrido en pasos "
                             f"({REFERENCE_TOLERANCE})")
    parser.add_argument("--isp-speed", default=ISP_SPEED,
                        help=f"velocidad de lpc21isp ({ISP_SPEED})")
    parser.add_argument("--isp-xtal", default=ISP_XTAL,
                        help=f"cristal en kHz para lpc21isp ({ISP_XTAL})")
    parser.add_argument("--check", action="store_true",
                        help="solo comprueba herramientas, binario y puerto")
    parser.add_argument("--selftest", action="store_true",
                        help="valida los parsers sin hardware")
    args = parser.parse_args(argv)

    if args.selftest:
        return selftest()
    if args.persist:
        args.home = True

    if args.check:
        return check_environment(args)

    try:
        if args.build:
            build_firmware()

        if not os.path.exists(BIN_PATH):
            raise EnvError(f"no existe {BIN_PATH}; use --build.")

        port = find_port(args.port)

        if not args.no_flash:
            flash(port, args)
            time.sleep(0.5)
        else:
            say(f"{WARN} --no-flash: se prueba el firmware ya grabado.")

        console = Console(port)
        try:
            say("\n== Arranque ==")
            wait_ready(console)
            test_probe(console)
            origin = travel = None
            if args.home:
                origin, travel = test_home(
                    console, args.timeout,
                    args.expected_travel, args.travel_tolerance,
                )
            if args.persist:
                test_persistence(console, origin, travel)
        finally:
            console.close()

    except EnvError as error:
        say(f"\n{FAIL} {error}")
        return 2
    except AssertionError as error:
        say(f"\n{FAIL} {error}")
        return 1
    except KeyboardInterrupt:
        say("\nInterrumpido por el usuario.")
        return 130

    say("\nPrueba completada correctamente.")
    if not args.home:
        say("Siguiente paso recomendado: repetir con --home --persist.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
