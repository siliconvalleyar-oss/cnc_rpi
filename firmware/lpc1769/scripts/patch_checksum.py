#!/usr/bin/env python3
"""Escribe el checksum de arranque del LPC176x en el .bin.

El bootloader del LPC1768/1769 comprueba que la suma de las primeras 8
palabras de la flash sea 0. La palabra 7 (offset 0x1C) es reservada por
Cortex-M3, así que se usa para el complemento a 2 de la suma de las palabras
0 a 6.
"""

import struct
import sys


def main(path: str) -> int:
    with open(path, "rb") as handle:
        data = bytearray(handle.read())

    if len(data) < 32:
        print(f"Error: {path} es demasiado corto para una tabla de vectores.")
        return 1

    words = list(struct.unpack_from("<8I", data, 0))
    checksum = (-sum(words[:7])) & 0xFFFFFFFF
    struct.pack_into("<I", data, 0x1C, checksum)

    with open(path, "wb") as handle:
        handle.write(data)

    total = (sum(words[:7]) + checksum) & 0xFFFFFFFF
    print(f"Checksum LPC en 0x1C: 0x{checksum:08X} (suma primeras 8 = {total})")
    return 0 if total == 0 else 1


if __name__ == "__main__":
    if len(sys.argv) != 2:
        print(f"Uso: {sys.argv[0]} firmware.bin")
        raise SystemExit(2)
    raise SystemExit(main(sys.argv[1]))
