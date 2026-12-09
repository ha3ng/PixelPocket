#!/usr/bin/env python3
"""Original test ROMs for core optimization work (no copyrighted data).

ppcgbstress.gbc  CGB double-speed load test: BG + window + 40 tall sprites,
                 CGB palettes, OAM DMA every frame, all sound channels and a
                 busy CPU loop that never HALTs (a "heavy GBC game" stand-in).
ppfuzz_dmg.gb    Random instruction streams (nearly every opcode, CB ones
ppfuzz_cgb.gbc   too) on DMG / CGB double speed. Only used to compare two
                 builds of the core for identical behaviour."""
import random, sys, os
sys.path.insert(0, os.path.dirname(__file__))
from gbasm import Asm, R8, ALU, ROT

def common_init(a, double_speed, cgb):
    a('di; ld sp,$DFF0')
    if double_speed:
        a('ld a,1; ldh ($4D),a; stop')
    a.label('wv'); a('ldh a,($44); cp 144; jr nz,wv')
    a('xor a; ldh ($40),a')
    # tile data $8000-$8FFF: pattern
    a('ld hl,$8000; ld bc,$1000')
    a.label('tl'); a('ld a,l; rlca; xor h; xor c; ld (hl+),a; dec bc; ld a,b; or c; jr nz,tl')
    # maps $9800-$9FFF
    a('ld hl,$9800; ld bc,$0800')
    a.label('ml'); a('ld a,l; and $3F; ld (hl+),a; dec bc; ld a,b; or c; jr nz,ml')
    if cgb:
        a('ld a,1; ldh ($4F),a; ld hl,$9800; ld bc,$0800')   # VRAM bank 1: attributes
        a.label('al'); a('ld a,l; and $07; ld (hl+),a; dec bc; ld a,b; or c; jr nz,al')
        a('xor a; ldh ($4F),a')
        a('ld a,$80; ldh ($68),a; ld b,64; ld c,$13')        # BG palettes
        a.label('bp'); a('ld a,c; ldh ($69),a; add a,$35; ld c,a; dec b; jr nz,bp')
        a('ld a,$80; ldh ($6A),a; ld b,64; ld c,$71')        # OBJ palettes
        a.label('op'); a('ld a,c; ldh ($6B),a; add a,$29; ld c,a; dec b; jr nz,op')
    # sound: all four channels
    a('ld a,$80; ldh ($26),a; ld a,$77; ldh ($24),a; ld a,$FF; ldh ($25),a')
    a('ld hl,$FF30; ld b,16; ld a,$01')
    a.label('wr'); a('ld (hl+),a; add a,$11; dec b; jr nz,wr')
    a('ld a,$80; ldh ($11),a; ld a,$F0; ldh ($12),a; ld a,$00; ldh ($13),a; ld a,$87; ldh ($14),a')
    a('ld a,$40; ldh ($16),a; ld a,$F0; ldh ($17),a; ld a,$80; ldh ($18),a; ld a,$86; ldh ($19),a')
    a('ld a,$80; ldh ($1A),a; ld a,$20; ldh ($1C),a; ld a,$00; ldh ($1D),a; ld a,$87; ldh ($1E),a')
    a('ld a,$F0; ldh ($21),a; ld a,$21; ldh ($22),a; ld a,$80; ldh ($23),a')
    a('ld a,$E4; ldh ($47),a; ldh ($48),a; ldh ($49),a')
    a('ld a,72; ldh ($4A),a; ld a,87; ldh ($4B),a')
    a('ld a,$F7; ldh ($40),a')                              # LCD+BG+OBJ 8x16+window

def stress_rom():
    a = Asm()
    a.org(0x40); a('jp vblank')
    a.org(0x100); a('nop; jp start')
    a.org(0x150); a.label('start')
    common_init(a, True, True)
    # OAM shadow at $C100: 40 sprites, 4 rows of 10 (tall sprites -> 10 per line)
    a('ld hl,$C100; ld b,0')
    a.label('oi'); a('ld a,b; and $03; swap a; add a,40; ld (hl+),a')   # y
    a('ld a,b; srl a; srl a; ld c,a; add a,a; add a,a; add a,a; add a,c; add a,8; ld (hl+),a')  # x
    a('ld a,b; add a,a; ld (hl+),a; ld a,b; and $07; ld (hl+),a; inc b; ld a,b; cp 40; jr nz,oi')
    # DMA routine in HRAM
    a('ld hl,$FF80; ld de,dmasrc; ld b,dmaend-dmasrc')
    a.label('dc'); a('ld a,(de); ld (hl+),a; inc de; dec b; jr nz,dc')
    a('ld a,$01; ldh ($FF),a; ei')
    a.label('main')
    a('ld hl,$C200; ld de,$C400; ld b,96')
    a.label('cp1'); a('ld a,(hl+); add a,c; swap a; xor e; ld (de),a; inc de; rl c; dec b; jr nz,cp1')
    a('ld hl,$1234; ld bc,$0101; ld d,24')
    a.label('m2'); a('add hl,bc; push hl; pop bc; inc c; bit 0,c; jr z,m2s; res 1,b'); a.label('m2s'); a('dec d; jr nz,m2')
    a('call sub; ld a,($C000); inc a; ld ($C000),a; ld a,(hl); ld ($C001),a')
    a('jr main')
    a.label('sub'); a('ld a,b; daa; cpl; scf; ccf; rra; sla a; sra a; ret')
    a.label('vblank'); a('push af; push bc; push de; push hl')
    a('ld a,$C1; call $FF80')
    a('ldh a,($43); inc a; ldh ($43),a; ldh a,($42); add a,2; ldh ($42),a')
    a('ld hl,$C101; ld b,40')
    a.label('mv'); a('inc (hl); inc l; inc l; inc l; inc l; dec b; jr nz,mv')
    a('pop hl; pop de; pop bc; pop af; reti')
    a.label('dmasrc'); a('ldh ($46),a; ld a,40')
    a.label('dw_'); a('dec a; jr nz,dw_; ret'); a.label('dmaend')
    # fix the HRAM-relative loop: dma code is copied to $FF80, so its jr is relative (ok)
    return a.build(header=dict(title=b'PPCGBSTRESS', cgb=0xC0, cart=0x1B, ram=0x02))

SAFE_LDH = [0x42, 0x43, 0x12, 0x13, 0x17, 0x18, 0x21, 0x22, 0x24, 0x25, 0x4A, 0x4B] + list(range(0x80, 0xF0))

def rand_ins(r):
    k = r.randrange(16)
    reg = lambda: r.choice(R8)
    if k == 0:
        d, s = reg(), reg()
        if d == s == '(hl)': s = 'a'
        return 'ld %s,%s' % (d, s)
    if k == 1: return 'ld %s,$%02X' % (reg(), r.randrange(256))
    if k == 2: return '%s a,%s' % (r.choice(ALU), reg())
    if k == 3: return '%s a,$%02X' % (r.choice(ALU), r.randrange(256))
    if k == 4: return '%s %s' % (r.choice(['inc', 'dec']), reg())
    if k == 5: return '%s %s' % (r.choice(['inc', 'dec']), r.choice(['bc', 'de', 'hl']))
    if k == 6: return 'add hl,%s' % r.choice(['bc', 'de', 'hl', 'sp'])
    if k == 7: return '%s %s' % (r.choice(ROT), reg())
    if k == 8: return '%s %d,%s' % (r.choice(['bit', 'res', 'set']), r.randrange(8), reg())
    if k == 9: return r.choice(['daa', 'cpl', 'scf', 'ccf', 'rla', 'rra', 'rlca', 'rrca', 'nop'])
    if k == 10: return r.choice(['ld a,(hl+)', 'ld a,(hl-)', 'ld (hl+),a', 'ld (hl-),a', 'ld a,(bc)', 'ld a,(de)'])
    if k == 11: return '%s %s' % (r.choice(['push', 'pop']), r.choice(['bc', 'de', 'hl', 'af']))
    if k == 12: return 'ldh a,($%02X)' % r.randrange(256)
    if k == 13: return 'ldh ($%02X),a' % r.choice(SAFE_LDH)
    if k == 14: return 'ld hl,sp+%d' % r.randrange(-8, 8)
    return 'ld a,($%04X); ld ($%04X),a' % (0xC000 + r.randrange(0x1000), 0xC000 + r.randrange(0x1000))

def fuzz_rom(cgb, seed):
    r = random.Random(seed)
    a = Asm()
    a.org(0x40); a('reti')
    a.org(0x50); a('reti')
    a.org(0x100); a('nop; jp start')
    a.org(0x150); a.label('start')
    common_init(a, cgb, cgb)
    a('ld a,$05; ldh ($FF),a; ei')               # vblank + timer interrupts
    a('ld a,$05; ldh ($07),a')                   # timer on
    a.label('top')
    n = 0
    while a.pc < 0x3E00:
        a('ld sp,$DFF0; ld hl,$%04X; ld bc,$%04X; ld de,$%04X' % (0xC000 + r.randrange(0x1000),
          0xC000 + r.randrange(0x1000), 0xC000 + r.randrange(0x1000)))
        for _ in range(40):
            a(rand_ins(r))
        lbl = 'b%d' % n; n += 1
        a('jr %s,%s' % (r.choice(['nz', 'z', 'nc', 'c']), lbl)); a('nop'); a.label(lbl)
    a('jp top')
    return a.build(header=dict(title=b'PPFUZZ', cgb=0xC0 if cgb else 0x00, cart=0x1B, ram=0x02))

out = os.path.dirname(os.path.abspath(__file__))
open(os.path.join(out, 'ppcgbstress.gbc'), 'wb').write(stress_rom())
open(os.path.join(out, 'ppfuzz_dmg.gb'), 'wb').write(fuzz_rom(False, 1))
open(os.path.join(out, 'ppfuzz_cgb.gbc'), 'wb').write(fuzz_rom(True, 2))
print('ok')
