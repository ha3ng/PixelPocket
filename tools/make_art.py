#!/usr/bin/env python3
"""Draws Pixel Pocket's home-menu icon (48x48, opaque) and the top-screen
banner (256x128, transparent) from one shared vector model of a classic
grey handheld, so both always match.

Colours follow the real DMG-01 parts: warm grey shell, slate bezel with the
berry/navy stripes, red power LED, pea-green LCD, burgundy A/B buttons, black
d-pad, grey rubber Start/Select. No logos or trademarks are drawn.

Pure Python (no Pillow): 4x4 supersampling, then ordered dithering down to
the target pixel format (RGB565 icon, RGBA4444 banner) so gradients don't band.

Usage: make_art.py [icon.png] [cia/banner.png] [preview.png]
"""
import math, struct, sys, zlib

# ---- palette (sampled from photos of DMG-01 parts) ------------------------
SHELL_HI = (0xDA, 0xD8, 0xD1)
SHELL    = (0xC6, 0xC4, 0xBD)
SHELL_LO = (0xA9, 0xA7, 0xA0)
SHELL_ED = (0x86, 0x84, 0x7E)
GROOVE   = (0xA2, 0xA0, 0x99)
BEZEL    = (0x5D, 0x5F, 0x70)
BEZEL_LO = (0x4C, 0x4E, 0x5E)
STRIPE_B = (0x8C, 0x24, 0x56)   # berry
STRIPE_N = (0x2C, 0x34, 0x7F)   # navy
LED      = (0xE5, 0x2A, 0x2E)
LCD = [(0x0F, 0x38, 0x0F), (0x30, 0x62, 0x30), (0x8B, 0xAC, 0x0F), (0x9B, 0xBC, 0x0F)]
DPAD     = (0x26, 0x26, 0x2C)
DPAD_HI  = (0x44, 0x44, 0x4C)
BTN      = (0x9E, 0x23, 0x55)
BTN_HI   = (0xC4, 0x4A, 0x7C)
BTN_LO   = (0x6E, 0x14, 0x3A)
RUBBER   = (0x86, 0x85, 0x8E)
GRILLE   = (0x6E, 0x6C, 0x68)
BG_A, BG_B = (0x2E, 0x3C, 0x86), (0x8E, 0x2C, 0x60)   # navy -> berry (bezel stripes)
WHITE = (0xFF, 0xFF, 0xFF)

def lerp(a, b, t):
    t = 0.0 if t < 0 else 1.0 if t > 1 else t
    return tuple(a[k] + (b[k] - a[k]) * t for k in range(3))

# ---- shapes (local coordinates) -------------------------------------------
def rrect(x0, y0, x1, y1, r):
    """Rounded rect; r = radius or (tl, tr, br, bl)."""
    tl, tr, br, bl = r if isinstance(r, tuple) else (r, r, r, r)
    def f(u, v):
        if u < x0 or u > x1 or v < y0 or v > y1: return False
        for rad, cx, cy, inx, iny in ((tl, x0 + tl, y0 + tl, u < x0 + tl, v < y0 + tl),
                                      (tr, x1 - tr, y0 + tr, u > x1 - tr, v < y0 + tr),
                                      (br, x1 - br, y1 - br, u > x1 - br, v > y1 - br),
                                      (bl, x0 + bl, y1 - bl, u < x0 + bl, v > y1 - bl)):
            if rad and inx and iny:
                return (u - cx) ** 2 + (v - cy) ** 2 <= rad * rad
        return True
    return f, (x0, y0, x1, y1)

def circle(cx, cy, r):
    return (lambda u, v: (u - cx) ** 2 + (v - cy) ** 2 <= r * r), (cx - r, cy - r, cx + r, cy + r)

def capsule(x0, y0, x1, y1, r):
    """Thick line segment with round ends."""
    dx, dy = x1 - x0, y1 - y0; L2 = dx * dx + dy * dy
    def f(u, v):
        t = max(0.0, min(1.0, ((u - x0) * dx + (v - y0) * dy) / L2))
        return (u - x0 - t * dx) ** 2 + (v - y0 - t * dy) ** 2 <= r * r
    return f, (min(x0, x1) - r, min(y0, y1) - r, max(x0, x1) + r, max(y0, y1) + r)

def poly(pts):
    def f(u, v):
        inside = False; j = len(pts) - 1
        for i in range(len(pts)):
            xi, yi = pts[i]; xj, yj = pts[j]
            if (yi > v) != (yj > v) and u < (xj - xi) * (v - yi) / (yj - yi) + xi:
                inside = not inside
            j = i
        return inside
    xs = [p[0] for p in pts]; ys = [p[1] for p in pts]
    return f, (min(xs), min(ys), max(xs), max(ys))

def union(*shapes):
    fs = [s[0] for s in shapes]
    bb = (min(s[1][0] for s in shapes), min(s[1][1] for s in shapes),
          max(s[1][2] for s in shapes), max(s[1][3] for s in shapes))
    return (lambda u, v: any(f(u, v) for f in fs)), bb

def minus(a, b):
    return (lambda u, v: a[0](u, v) and not b[0](u, v)), a[1]

# ---- canvas ---------------------------------------------------------------
class Canvas:
    def __init__(self, w, h, ss=4):
        self.w, self.h, self.ss = w, h, ss
        W, H = w * ss, h * ss
        self.W, self.H = W, H
        self.px = [[0.0, 0.0, 0.0, 0.0] for _ in range(W * H)]   # premultiplied
        self.m = (1, 0, 0, 0, 1, 0)                               # local -> canvas

    def transform(self, scale=1.0, angle=0.0, tx=0.0, ty=0.0, pivot=(0, 0)):
        c, s = math.cos(math.radians(angle)) * scale, math.sin(math.radians(angle)) * scale
        px, py = pivot
        # canvas = R*S*(local - pivot) + (tx, ty)
        self.m = (c, -s, tx - c * px + s * py, s, c, ty - s * px - c * py)

    def fill(self, shape, color, alpha=1.0):
        f, (x0, y0, x1, y1) = shape
        a, b, c, d, e, g = self.m
        det = a * e - b * d
        ia, ib, id_, ie = e / det, -b / det, -d / det, a / det
        corners = [(a * x + b * y + c, d * x + e * y + g) for x in (x0, x1) for y in (y0, y1)]
        S = self.ss
        X0 = max(0, int(min(p[0] for p in corners) * S) - 1); X1 = min(self.W, int(max(p[0] for p in corners) * S) + 2)
        Y0 = max(0, int(min(p[1] for p in corners) * S) - 1); Y1 = min(self.H, int(max(p[1] for p in corners) * S) + 2)
        const = isinstance(color, tuple)
        for Y in range(Y0, Y1):
            cy = (Y + 0.5) / S - g
            row = Y * self.W
            for X in range(X0, X1):
                cx = (X + 0.5) / S - c
                u = ia * cx + ib * cy; v = id_ * cx + ie * cy
                if not f(u, v): continue
                col = color if const else color(u, v)
                if col is None: continue
                if len(col) == 4: al = alpha * col[3]; col = col[:3]
                else: al = alpha
                p = self.px[row + X]; k = 1 - al
                p[0] = col[0] * al + p[0] * k; p[1] = col[1] * al + p[1] * k
                p[2] = col[2] * al + p[2] * k; p[3] = 255 * al + p[3] * k

    def resolve(self):
        """Box-filter down to the final size; returns straight RGBA floats."""
        S, out = self.ss, []
        n = S * S
        for y in range(self.h):
            for x in range(self.w):
                r = g = b = a = 0.0
                for yy in range(S):
                    row = (y * S + yy) * self.W + x * S
                    for xx in range(S):
                        p = self.px[row + xx]
                        r += p[0]; g += p[1]; b += p[2]; a += p[3]
                a /= n
                if a > 0.5:
                    k = 255.0 / (a * n); out.append([r * k, g * k, b * k, a])
                else:
                    out.append([0.0, 0.0, 0.0, 0.0])
        return out

BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]

def quantize(px, w, h, bits, alpha_bits=None):
    """Ordered dither to `bits` per channel (tuple r,g,b); expands back to 8-bit."""
    out = []
    for y in range(h):
        for x in range(w):
            t = (BAYER[y & 3][x & 3] + 0.5) / 16 - 0.5
            p = px[y * w + x]; q = []
            for ch, nb in enumerate(bits + ((alpha_bits,) if alpha_bits else ())):
                lv = (1 << nb) - 1
                v = round(max(0, min(lv, p[ch] / 255 * lv + t)))
                q.append(int(round(v * 255 / lv)))
            if not alpha_bits: q.append(int(round(p[3])))
            out.append(q)
    return out

def bleed(px, w, h, passes=3):
    """Give fully transparent pixels their neighbours' colour, so texture
    filtering doesn't pull dark fringes into the edges."""
    for _ in range(passes):
        upd = []
        for y in range(h):
            for x in range(w):
                p = px[y * w + x]
                if p[3] > 0 or p[0] or p[1] or p[2]: continue
                acc = [0, 0, 0]; n = 0
                for dy in (-1, 0, 1):
                    for dx in (-1, 0, 1):
                        X, Y = x + dx, y + dy
                        if 0 <= X < w and 0 <= Y < h:
                            q = px[Y * w + X]
                            if q[3] > 0 or q[0] or q[1] or q[2]:
                                acc[0] += q[0]; acc[1] += q[1]; acc[2] += q[2]; n += 1
                if n: upd.append((y * w + x, [acc[0] / n, acc[1] / n, acc[2] / n]))
        for i, c in upd: px[i][:3] = c
    return px

def write_png(path, px, w, h, rgba):
    rows = []
    for y in range(h):
        r = bytearray(b'\0')
        for x in range(w):
            p = px[y * w + x]
            r += bytes(int(max(0, min(255, round(c)))) for c in (p[:4] if rgba else p[:3]))
        rows.append(bytes(r))
    def chunk(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)
    png = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6 if rgba else 2, 0, 0, 0))
           + chunk(b'IDAT', zlib.compress(b''.join(rows), 9)) + chunk(b'IEND', b''))
    open(path, 'wb').write(png)

# ---- the handheld (local units: 30 x 44 body, origin top-left) ------------
# Screen art, 4 LCD shades, 18 x 13: a sun, rolling hills and a tiny hero.
SCREEN_ART = [
    "333333333333333333",
    "333333333333322333",
    "333333333333222233",
    "333333333333222233",
    "333333333333322333",
    "333333333333333333",
    "333333311333333333",
    "333333111133333333",
    "331331111113333113",
    "311111111111331111",
    "111111111111111111",
    "000000000000000000",
    "000000000000000000",
]
HERO = {(4, 7): 0, (4, 8): 0, (3, 8): 0, (5, 8): 0, (4, 9): 0, (3, 10): 0, (5, 10): 0}

def draw_handheld(cv, detail=1.0):
    """detail>1 adds fine features that only read at banner size."""
    W, H = 30.0, 44.0
    body = rrect(0, 0, W, H, (2.2, 2.2, 9.0, 2.2))
    # drop shadow
    cv.fill(rrect(0.9, 1.2, W + 0.9, H + 1.2, (2.2, 2.2, 9.0, 2.2)), (0, 0, 0, 0.35))
    # shell with a soft vertical gradient and darker rim
    cv.fill(body, SHELL_ED)
    cv.fill(rrect(0.45, 0.45, W - 0.45, H - 0.45, (1.9, 1.9, 8.6, 1.9)),
            lambda u, v: lerp(SHELL_HI, SHELL_LO, (v / H) * 0.85 + (u / W) * 0.15))
    # top groove (the power-switch rail)
    cv.fill(rrect(0.6, 2.6, W - 0.6, 3.05, 0), GROOVE)
    # bezel, rounded bottom-right like the real one
    cv.fill(rrect(2.3, 4.6, W - 2.3, 22.6, (1.0, 1.0, 4.2, 1.0)),
            lambda u, v: lerp(BEZEL, BEZEL_LO, (v - 4.6) / 18))
    # berry + navy stripes across the top of the bezel
    cv.fill(rrect(3.6, 5.55, W - 3.6, 6.05, 0), STRIPE_B)
    cv.fill(rrect(3.6, 6.4, W - 3.6, 6.9, 0), STRIPE_N)
    # power LED
    cv.fill(circle(4.1, 12.5, 0.7), LED)
    if detail > 1:
        cv.fill(circle(3.92, 12.3, 0.28), (0xFF, 0x9A, 0x8A))
    # LCD with pixel art
    sx0, sy0, sx1, sy1 = 5.9, 7.8, 24.1, 20.8   # centred in the bezel
    def lcd(u, v):
        gx = int((u - sx0) / (sx1 - sx0) * 18); gy = int((v - sy0) / (sy1 - sy0) * 13)
        gx = min(17, max(0, gx)); gy = min(12, max(0, gy))
        shade = HERO.get((gx, gy))
        if shade is None: shade = int(SCREEN_ART[gy][gx])
        return LCD[shade]
    cv.fill(rrect(sx0, sy0, sx1, sy1, 0.3), lcd)
    if detail > 1:  # faint glass sheen
        cv.fill(poly([(sx0, sy0), (sx0 + 7, sy0), (sx0, sy0 + 6)]), (255, 255, 255, 0.10))
    # d-pad (with a pale well around it)
    cx, cy = 7.2, 30.0
    cv.fill(circle(cx, cy, 5.0), (0xB4, 0xB2, 0xAB))
    cross = union(rrect(cx - 1.45, cy - 4.3, cx + 1.45, cy + 4.3, 0.5),
                  rrect(cx - 4.3, cy - 1.45, cx + 4.3, cy + 1.45, 0.5))
    cv.fill(cross, DPAD)
    if detail > 1:
        cv.fill(circle(cx, cy, 0.9), DPAD_HI)
    # A / B, set on a diagonal with a clear gap
    for bx, by in ((25.0, 27.6), (19.6, 30.4)):
        cv.fill(circle(bx + 0.25, by + 0.35, 2.45), BTN_LO)
        cv.fill(circle(bx, by, 2.35), lambda u, v, bx=bx, by=by:
                lerp(BTN_HI, BTN, ((u - bx) + (v - by) + 2.4) / 3.2))
    # Start / Select pills
    for px_ in (11.4, 16.0):
        cv.fill(capsule(px_, 38.4, px_ + 2.4, 37.3, 0.62), RUBBER)
    # speaker grille: six slanted slots by the big corner
    for i in range(6):
        # Six equal slots at right angles to the Start/Select pills (~25 deg),
        # lined up along that same slant below A/B -- as on the real unit.
        bx, by = 21.2 + i * 1.31, 42.2 - i * 0.61
        tx, ty = bx - 1.31, by - 2.81
        cv.fill(capsule(bx + 0.2, by + 0.15, tx + 0.2, ty + 0.15, 0.36), SHELL_HI)  # lit lip
        cv.fill(capsule(bx, by, tx, ty, 0.36), GRILLE)

# ---- pixel font (5x7) for the banner title --------------------------------
FONT = {
    'P': ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    'I': ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    'X': ["10001", "10001", "01010", "00100", "01010", "10001", "10001"],
    'E': ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    'L': ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
    'O': ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
    'C': ["01110", "10001", "10000", "10000", "10000", "10001", "01110"],
    'K': ["10001", "10010", "10100", "11000", "10100", "10010", "10001"],
    'T': ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    'G': ["01110", "10001", "10000", "10111", "10001", "10001", "01111"],
    'B': ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
    'A': ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
    'Y': ["10001", "10001", "01010", "00100", "00100", "00100", "00100"],
    'R': ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
    '/': ["00001", "00010", "00010", "00100", "01000", "01000", "10000"],
    ' ': ["00000"] * 7,
}

def text_width(s, scale, gap=1):
    return (len(s) * (5 + gap) - gap) * scale

def draw_text(cv, s, x, y, scale, color, gap=1, shadow=None):
    cells = []
    for i, ch in enumerate(s):
        g = FONT[ch]
        for r in range(7):
            for c in range(5):
                if g[r][c] == '1':
                    cells.append((x + (i * (5 + gap) + c) * scale, y + r * scale))
    if shadow:
        sc, off = shadow
        for (cx, cy) in cells:
            cv.fill(rrect(cx + off, cy + off, cx + scale + off, cy + scale + off, 0), sc)
    for (cx, cy) in cells:
        cv.fill(rrect(cx, cy, cx + scale, cy + scale, 0), color)

# ---- cartridge with the title label ---------------------------------------
def draw_cartridge(cv, x0, y0, w, h):
    x1, y1 = x0 + w, y0 + h
    notch = w * 0.12
    outline = poly([(x0 + 1.5, y0), (x1 - notch, y0), (x1, y0 + notch), (x1, y1 - 2),
                    (x1 - 2, y1), (x0 + 2, y1), (x0, y1 - 2), (x0, y0 + 1.5)])
    cv.fill(poly([(p[0] + 2, p[1] + 2.4) for p in
                  [(x0 + 1.5, y0), (x1 - notch, y0), (x1, y0 + notch), (x1, y1 - 2),
                   (x1 - 2, y1), (x0 + 2, y1), (x0, y1 - 2), (x0, y0 + 1.5)]]), (0, 0, 0, 0.35))
    cv.fill(outline, SHELL_ED)
    inner = poly([(x0 + 2.4, y0 + 1.1), (x1 - notch - 0.5, y0 + 1.1), (x1 - 1.1, y0 + notch + 0.5),
                  (x1 - 1.1, y1 - 2.6), (x1 - 2.6, y1 - 1.1), (x0 + 2.6, y1 - 1.1),
                  (x0 + 1.1, y1 - 2.6), (x0 + 1.1, y0 + 2.4)])
    cv.fill(inner, lambda u, v: lerp(SHELL_HI, SHELL_LO, (v - y0) / h))
    # grip ridges along the top
    for i in range(5):
        yy = y0 + 4 + i * 2.2
        cv.fill(rrect(x0 + 6, yy, x1 - notch - 6, yy + 0.9, 0.45), SHELL_LO)
    # recessed label
    lx0, ly0, lx1, ly1 = x0 + 6, y0 + 17, x1 - 6, y1 - 15
    cv.fill(rrect(lx0 - 1.5, ly0 - 1.5, lx1 + 1.5, ly1 + 1.5, 3), SHELL_LO)
    cv.fill(rrect(lx0, ly0, lx1, ly1, 2.4),
            lambda u, v: lerp(BG_A, BG_B, ((u - lx0) / (lx1 - lx0)) * 0.6 + ((v - ly0) / (ly1 - ly0)) * 0.4))
    # thin LCD-green band at the label's foot
    cv.fill(rrect(lx0, ly1 - 5.5, lx1, ly1 - 3.5, 0), LCD[2])
    # embossed arrow below the label
    ax = (x0 + x1) / 2; ay = y1 - 9
    cv.fill(poly([(ax, ay - 3.2), (ax + 4, ay + 1.6), (ax - 4, ay + 1.6)]), SHELL_LO)
    return lx0, ly0, lx1, ly1

def make_icon(path):
    cv = Canvas(48, 48)
    cv.fill(rrect(-1, -1, 49, 49, 0), lambda u, v: lerp(BG_A, BG_B, (u + v) / 96))
    cv.transform(scale=1.0, tx=9.0, ty=2.0)
    draw_handheld(cv)
    px = cv.resolve()
    px = quantize(px, 48, 48, (5, 6, 5))
    write_png(path, px, 48, 48, rgba=False)
    return px

def make_banner(path):
    cv = Canvas(256, 128)
    cv.transform(scale=2.45, angle=-7.0, tx=72.0, ty=66.0, pivot=(15, 22))
    draw_handheld(cv, detail=2)
    cv.transform()
    lx0, ly0, lx1, ly1 = draw_cartridge(cv, 128, 10, 118, 110)
    cx = (lx0 + lx1) / 2
    for word, yy in (("PIXEL", ly0 + 7), ("POCKET", ly0 + 7 + 7 * 3 + 5)):
        w = text_width(word, 3)
        draw_text(cv, word, cx - w / 2, yy, 3, WHITE, shadow=((0x14, 0x10, 0x30, 0.55), 1.0))
    sub = "GB / GBC PLAYER"
    sw = text_width(sub, 1)
    draw_text(cv, sub, cx - sw / 2, ly1 - 15.5, 1, (0xF0, 0xE6, 0xF4))
    px = cv.resolve()
    px = bleed(px, 256, 128)
    px = quantize(px, 256, 128, (4, 4, 4), alpha_bits=4)
    write_png(path, px, 256, 128, rgba=True)
    return px

def make_preview(path, icon_px, banner_px):
    """Banner over a HOME-like backdrop, plus the icon at 1x and 3x."""
    W, H = 256 * 2 + 24 + 48 * 3 + 24, 128 * 2 + 24
    out = [[0xE8, 0xE9, 0xEE, 255] for _ in range(W * H)]
    for y in range(256):
        for x in range(512):
            p = banner_px[(y // 2) * 256 + x // 2]; a = p[3] / 255
            o = out[(y + 12) * W + x + 12]
            for k in range(3): o[k] = p[k] * a + o[k] * (1 - a)
    ox = 512 + 36
    for y in range(144):
        for x in range(144):
            out[(y + 12) * W + ox + x][:3] = icon_px[(y // 3) * 48 + x // 3][:3]
    for y in range(48):
        for x in range(48):
            out[(y + 12 + 160) * W + ox + 48 + x][:3] = icon_px[y * 48 + x][:3]
    write_png(path, out, W, H, rgba=True)

if __name__ == '__main__':
    a = sys.argv[1:] + [None] * 3
    ip = make_icon(a[0] or 'icon.png')
    bp = make_banner(a[1] or 'cia/banner.png')
    make_preview(a[2] or 'preview_art.png', ip, bp)
