#!/usr/bin/env python3
"""Original test ROM (MBC1 + 8 KB battery RAM) that increments a byte in
cartridge RAM every frame, to exercise save-RAM autosave. No copyrighted data."""
import sys
rom = bytearray(0x8000)
rom[0x100:0x104] = bytes([0x00, 0xC3, 0x50, 0x01])
rom[0x134:0x13A] = b"PPSRAM"
rom[0x147] = 0x03   # MBC1 + RAM + battery
rom[0x148] = 0x00   # 32 KB ROM
rom[0x149] = 0x02   # 8 KB RAM
code = bytes([
    0xF3, 0x31, 0xFE, 0xFF,          # di; ld sp,$FFFE
    0x3E, 0x0A, 0xEA, 0x00, 0x00,    # ld a,$0A; ld ($0000),a  -> enable cart RAM
    0x21, 0x00, 0xA0,                # ld hl,$A000
    # loop: wait for LY==144, inc (hl), wait for LY!=144
    0xF0, 0x44, 0xFE, 0x90, 0x20, 0xFA,
    0x34,                            # inc (hl)
    0xF0, 0x44, 0xFE, 0x90, 0x28, 0xFA,
    0x18, 0xF1,                      # jr loop (-15)
])
rom[0x150:0x150 + len(code)] = code
c = 0
for b in rom[0x134:0x14D]: c = (c - b - 1) & 0xFF
rom[0x14D] = c
open(sys.argv[1] if len(sys.argv) > 1 else "ppsram.gb", "wb").write(rom)
