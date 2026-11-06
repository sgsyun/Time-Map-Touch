#!/usr/bin/env python3
"""Patch the ESP-IDF 5.4 bootloader for the XMC-compatible 16 MiB flash.

Some low-cost ESP32-S3 boards use an XMC-compatible flash whose JEDEC
manufacturer/type bytes do not match ESP-IDF's strict XMC table.  The stock
bootloader then aborts in bootloader_flash_xmc_startup(), or (if that call is
skipped) keeps the ROM's default 2 MiB chip size and rejects the 16 MiB
partition table.

This script is a board-support workaround, not an application change:
  * skip bootloader_flash_xmc_startup() and return ESP_OK;
  * set rom_spiflash_legacy_data->chip.chip_size = 16 MiB.

It patches the bootloader ELF by symbol (not a hard-coded file offset), then
regenerates bootloader.bin with esptool so the image checksum/hash stays valid.

Usage:
  python tools/patch_bootloader_xmc.py \
      --elf build-main/bootloader/bootloader.elf \
      --out-elf build-main/bootloader/bootloader-xmc.elf \
      --out-bin build-main/bootloader/bootloader.bin \
      --flash-mode dio --flash-freq 40m --flash-size 16MB
"""
from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile


def find_symbol_file_offset(elf_path: Path, symbol: str) -> tuple[int, int]:
    with elf_path.open("rb") as fh:
        elf = ELFFile(fh)
        symtab = elf.get_section_by_name(".symtab")
        if symtab is None:
            raise SystemExit("ELF has no .symtab")
        matches = symtab.get_symbol_by_name(symbol)
        if not matches:
            raise SystemExit(f"symbol not found: {symbol}")
        sym = matches[0]
        addr = int(sym["st_value"])
        for sec in elf.iter_sections():
            start = int(sec["sh_addr"])
            size = int(sec["sh_size"])
            if start <= addr < start + size:
                off = int(sec["sh_offset"]) + (addr - start)
                return off, addr
    raise SystemExit(f"no section contains {symbol}")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--elf", required=True)
    ap.add_argument("--out-elf", required=True)
    ap.add_argument("--out-bin", required=True)
    ap.add_argument("--flash-mode", default="dio")
    ap.add_argument("--flash-freq", default="40m")
    ap.add_argument("--flash-size", default="16MB")
    args = ap.parse_args()

    src = Path(args.elf)
    out_elf = Path(args.out_elf)
    out_bin = Path(args.out_bin)
    data = bytearray(src.read_bytes())

    off, addr = find_symbol_file_offset(src, "bootloader_flash_xmc_startup")
    # Function prologue in IDF 5.4:
    #   entry a1, 32
    #   l32r a7, rom_spiflash_legacy_data
    #   l32i a8, a7, 0
    #   l32i a10, a8, 0
    #   call8 is_xmc_chip_strict
    # Keep the first 9 bytes (through the a8 pointer load).  From there:
    #   movi.n a10, 0x400
    #   slli   a10, a10, 14       ; 0x400 << 14 = 16 MiB
    #   s32i.n a10, a8, 4         ; rom_spiflash_legacy_data->chip.chip_size
    #   movi.n a2, 0              ; ESP_OK
    #   retw.n
    if data[off:off + 3] != bytes.fromhex("36 41 00"):
        raise SystemExit(
            f"unexpected bootloader prologue at {addr:#x}: {data[off:off + 8].hex(' ')}"
        )
    patch = bytes.fromhex("a2 a4 00 20 aa 11 a9 18 0c 02 1d f0")
    data[off + 9:off + 9 + len(patch)] = patch
    out_elf.parent.mkdir(parents=True, exist_ok=True)
    out_elf.write_bytes(data)

    cmd = [
        sys.executable, "-m", "esptool", "--chip", "esp32s3", "elf2image",
        "--flash_mode", args.flash_mode,
        "--flash_freq", args.flash_freq,
        "--flash_size", args.flash_size,
        "-o", str(out_bin), str(out_elf),
    ]
    print("+", " ".join(cmd))
    subprocess.run(cmd, check=True)
    print(f"patched {src} -> {out_elf} / {out_bin} (symbol @ {addr:#x})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
