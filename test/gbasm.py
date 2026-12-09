#!/usr/bin/env python3
"""Tiny two-pass Game Boy (SM83) assembler for Pixel Pocket's test ROMs.

    from gbasm import Asm
    a = Asm(); a.org(0x150); a('ld a,$12'); a.label('loop'); a('jr loop')
    rom = a.build(header=dict(title=b'TEST', cgb=0xC0, cart=0x1B, ram=0x02))

Supports every documented opcode (incl. CB-prefixed), labels, `db`/`dw`,
numbers as 123 / $7F / 0x7F, and label+offset expressions."""
import re

R8 = ['b', 'c', 'd', 'e', 'h', 'l', '(hl)', 'a']
R16 = ['bc', 'de', 'hl', 'sp']
R16P = ['bc', 'de', 'hl', 'af']
ALU = ['add', 'adc', 'sub', 'sbc', 'and', 'xor', 'or', 'cp']
ROT = ['rlc', 'rrc', 'rl', 'rr', 'sla', 'sra', 'swap', 'srl']
CC = ['nz', 'z', 'nc', 'c']
FIXED = {
    'nop': [0x00], 'halt': [0x76], 'di': [0xF3], 'ei': [0xFB], 'stop': [0x10, 0x00],
    'rlca': [0x07], 'rrca': [0x0F], 'rla': [0x17], 'rra': [0x1F], 'daa': [0x27],
    'cpl': [0x2F], 'scf': [0x37], 'ccf': [0x3F], 'ret': [0xC9], 'reti': [0xD9],
    'jp (hl)': [0xE9], 'jp hl': [0xE9], 'ld sp,hl': [0xF9],
    'ld (c),a': [0xE2], 'ld a,(c)': [0xF2], 'ldh (c),a': [0xE2], 'ldh a,(c)': [0xF2],
    'ld (hl+),a': [0x22], 'ld (hli),a': [0x22], 'ld a,(hl+)': [0x2A], 'ld a,(hli)': [0x2A],
    'ld (hl-),a': [0x32], 'ld (hld),a': [0x32], 'ld a,(hl-)': [0x3A], 'ld a,(hld)': [0x3A],
    'ld (bc),a': [0x02], 'ld (de),a': [0x12], 'ld a,(bc)': [0x0A], 'ld a,(de)': [0x1A],
}

class Asm:
    def __init__(self):
        self.rom = bytearray(0x8000)
        self.pc = 0
        self.labels = {}
        self.items = []          # (addr, kind, payload)

    def org(self, addr): self.pc = addr
    def label(self, name):
        if name in self.labels: raise ValueError('duplicate label ' + name)
        self.labels[name] = self.pc
    def db(self, *vals): self.items.append((self.pc, 'db', vals)); self.pc += len(vals)
    def dw(self, *vals): self.items.append((self.pc, 'dw', vals)); self.pc += 2 * len(vals)

    def __call__(self, *lines):
        for text in lines:
            for line in text.split(';'):
                line = line.strip()
                if line:
                    size = len(self._encode(line, dry=True))
                    self.items.append((self.pc, 'ins', line))
                    self.pc += size

    # ---- expression evaluation ----
    def _val(self, s, dry):
        s = s.strip()
        m = re.fullmatch(r'([A-Za-z_.][\w.]*)\s*([+-])\s*(.+)', s)
        if m:
            base = self._val(m.group(1), dry); off = self._val(m.group(3), dry)
            return base + off if m.group(2) == '+' else base - off
        if s.startswith('$'): return int(s[1:], 16)
        if s.lower().startswith('0x'): return int(s, 16)
        if s.lower().startswith('%'): return int(s[1:], 2)
        if re.fullmatch(r'-?\d+', s): return int(s)
        if s in self.labels: return self.labels[s]
        if dry: return 0
        raise ValueError('unknown symbol ' + s)

    def _encode(self, line, dry=False):
        t = re.sub(r'\s*,\s*', ',', line.lower().strip())
        t = re.sub(r'\s+', ' ', t)
        if t in FIXED: return list(FIXED[t])
        op, _, args = t.partition(' ')
        a = args.split(',') if args else []
        orig = re.sub(r'\s*,\s*', ',', line.strip()).split(' ', 1)
        oa = orig[1].split(',') if len(orig) > 1 else []
        v = lambda i: self._val(re.sub(r'^\((.*)\)$', r'\1', oa[i]), dry)
        n8 = lambda i: v(i) & 0xFF
        n16 = lambda i: [v(i) & 0xFF, v(i) >> 8 & 0xFF]
        if op == 'ld':
            d, s = a
            if d in R8 and s in R8:
                if d == s == '(hl)': raise ValueError(line)
                return [0x40 + R8.index(d) * 8 + R8.index(s)]
            if d in R8: return [0x06 + R8.index(d) * 8, n8(1)]
            if d == 'hl' and s.startswith('sp+'): return [0xF8, self._val(s[3:], dry) & 0xFF]
            if d in R16: return [0x01 + R16.index(d) * 16] + n16(1)
            if d == 'a' and s.startswith('('): return [0xFA] + n16(1)
            if s == 'a' and d.startswith('('): return [0xEA] + n16(0)
            if s == 'sp' and d.startswith('('): return [0x08] + n16(0)
        if op == 'ldh':
            d, s = a
            if d == 'a': return [0xF0, n8(1)]
            return [0xE0, n8(0)]
        if op in ALU:
            if op == 'add' and a[0] == 'hl': return [0x09 + R16.index(a[1]) * 16]
            if op == 'add' and a[0] == 'sp': return [0xE8, n8(1)]
            src = a[-1]; i = len(a) - 1
            if src in R8: return [0x80 + ALU.index(op) * 8 + R8.index(src)]
            return [0xC6 + ALU.index(op) * 8, n8(i)]
        if op in ('inc', 'dec'):
            r = a[0]
            if r in R8: return [(0x04 if op == 'inc' else 0x05) + R8.index(r) * 8]
            return [(0x03 if op == 'inc' else 0x0B) + R16.index(r) * 16]
        if op in ('push', 'pop'):
            return [(0xC5 if op == 'push' else 0xC1) + R16P.index(a[0]) * 16]
        if op in ROT: return [0xCB, ROT.index(op) * 8 + R8.index(a[0])]
        if op in ('bit', 'res', 'set'):
            base = {'bit': 0x40, 'res': 0x80, 'set': 0xC0}[op]
            return [0xCB, base + int(a[0]) * 8 + R8.index(a[1])]
        if op == 'jr':
            cc = a[0] if len(a) == 2 else None
            opc = 0x18 if cc is None else 0x20 + CC.index(cc) * 8
            target = v(len(a) - 1)
            rel = target - (self._cur + 2)
            if not dry and not -128 <= rel <= 127: raise ValueError('jr out of range: ' + line)
            return [opc, rel & 0xFF]
        if op in ('jp', 'call'):
            if len(a) == 2:
                base = 0xC2 if op == 'jp' else 0xC4
                return [base + CC.index(a[0]) * 8] + n16(1)
            return [0xC3 if op == 'jp' else 0xCD] + n16(0)
        if op == 'ret' and a: return [0xC0 + CC.index(a[0]) * 8]
        if op == 'rst': return [0xC7 + (v(0) & 0x38)]
        raise ValueError('cannot assemble: ' + line)

    def build(self, header=None):
        for addr, kind, payload in self.items:
            self._cur = addr
            if kind == 'ins': data = self._encode(payload)
            elif kind == 'db': data = [self._val(str(x), False) & 0xFF if not isinstance(x, int) else x & 0xFF for x in payload]
            else: data = sum(([self._val(str(x), False) & 0xFF, self._val(str(x), False) >> 8 & 0xFF] if not isinstance(x, int) else [x & 0xFF, x >> 8 & 0xFF] for x in payload), [])
            self.rom[addr:addr + len(data)] = bytes(data)
        h = header or {}
        self.rom[0x134:0x134 + len(h.get('title', b'TEST'))] = h.get('title', b'TEST')
        self.rom[0x143] = h.get('cgb', 0x00)
        self.rom[0x147] = h.get('cart', 0x00)
        self.rom[0x148] = 0x00
        self.rom[0x149] = h.get('ram', 0x00)
        c = 0
        for b in self.rom[0x134:0x14D]: c = (c - b - 1) & 0xFF
        self.rom[0x14D] = c
        return bytes(self.rom)
    _cur = 0
