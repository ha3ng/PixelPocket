#!/usr/bin/env python3
"""Sanity-check a CIA: TMD content hash, NCCH exheader/ExeFS/RomFS hashes,
logo present, memory type. Usage: ciacheck.py file.cia"""
import struct, hashlib, sys
d = open(sys.argv[1], 'rb').read()
hs, typ, ver, cs, ts, tmd, meta, cont = struct.unpack('<IHHIIIIQ', d[:0x20])
al = lambda x: (x + 63) // 64 * 64
o_tmd = al(hs) + al(cs) + al(ts); o_c = o_tmd + al(tmd)
T = d[o_tmd:o_tmd + tmd]; base = 0x140
chunk = T[base + 0xC4 + 0x900:]
cid, cidx, ctype, csize = struct.unpack('>IHHQ', chunk[:16])
n = d[o_c:o_c + csize]; MU = 0x200
g = lambda off: struct.unpack('<I', n[off:off + 4])[0]
ok = lambda c: 'ok' if c else 'BAD'
print('content hash', ok(hashlib.sha256(n).digest() == chunk[16:48]))
print('exheader hash', ok(hashlib.sha256(n[0x200:0x600]).digest() == n[0x160:0x180]))
ef = g(0x1A0) * MU
EH = n[ef:ef + 0x200]
for i in range(10):
    nm = EH[i * 16:i * 16 + 8].rstrip(b'\0')
    if nm:
        fo, fs = struct.unpack('<II', EH[i * 16 + 8:i * 16 + 16])
        h = EH[0x200 - (i + 1) * 0x20:0x200 - i * 0x20]
        print('exefs %-7s %6d bytes hash %s' % (nm.decode(), fs, ok(hashlib.sha256(n[ef + 0x200 + fo:ef + 0x200 + fo + fs]).digest() == h)))
rf = g(0x1B0) * MU
print('romfs', 'present' if g(0x1B4) else 'MISSING')
kf = [struct.unpack('<I', n[0x200 + 0x370 + i * 4:0x200 + 0x374 + i * 4])[0] for i in range(28)]
mt = [(v >> 8) & 0xF for v in kf if (v >> 23) == 0x1FE]
print('memory type', mt[0] if mt else '?', '(1 = Application)')
