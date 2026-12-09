<p align="center"><img src="preview_art.png" alt="Pixel Pocket banner and icon"></p>

# Pixel Pocket

A clean, easy Game Boy / Game Boy Color player for the Nintendo 3DS, built to run
full speed on the **Old 3DS**. Emulation is done by a speed-tuned copy of the
[Gambatte](https://github.com/libretro/gambatte-libretro) core (GPLv2); the UI and
all 3DS-side code are new.

> **Made with AI assistance.** Pixel Pocket was built with heavy help from an AI coding
> assistant (Claude by Anthropic), which wrote most of the code, including the core
> optimizations. Direction, design decisions and testing on real Old 3DS hardware were done
> by the author.

[한국어 설명](README.ko.md)

## Features
- **Game browser** with All / Recent / Favorites tabs, save-state thumbnails, touch scrolling
- **One-tap display buttons** on the bottom screen while playing: screen size, filter
  (incl. sharp bilinear done on the GPU), palette / GBC color fix
- **Quick save / load** (3 slots with previews), fast forward, **auto-resume** on sleep or HOME
- **Button mapping**: give X / Y / L / R any bottom-screen action
- Battery saves are written in the background, so games never hitch while saving
- Optional FPS / speed / timing readout
- Korean and English UI (follows the system language on first run)
- Installable **CIA** with its own icon and banner, or a **3DSX** for the Homebrew Launcher

## Speed on Old 3DS: a heavily optimized Gambatte core
Pixel Pocket isn't just a new UI around stock Gambatte. The core's hottest paths were
rewritten by hand for the Old 3DS's 268 MHz ARM11:

- **Sound**: the sound channels mark only the samples where the output changes, and the
  resampler skips every stretch with no change instead of working through each sample.
  Music-heavy games gained the most.
- **CPU interpreter**: the Game Boy registers stay in ARM registers while instructions run,
  instead of being written back to memory all the time.
- **Memory reads**: special-case cartridge checks are moved out of the per-instruction read path.
- **Noise channel**: the LFSR stepping loop is rewritten to be much lighter.

Every change was verified with a harness that hashes the whole emulator state, the picture
and the sound on every frame. Six test ROMs, including GBC double speed and random-instruction
fuzz ROMs, stay **bit-identical** to the original core, so accuracy is unchanged.
Core time per frame, measured on ARM:

| Test | Original Gambatte | Pixel Pocket |
|---|---|---|
| GBC double speed, sprites + all sound channels | 9.6 ms | 6.0 ms |
| Dense noise-channel audio | 7.7 ms | 5.2 ms |
| Idle CPU, silent | 4.9 ms | 1.4 ms |

On a real Old 3DS, Dragon Quest III went from 30 ms+ to under 10 ms per frame.
Details and the test tools are in [tools/corebench](tools/corebench/README.md).

## Install
**CIA** (shows on the HOME Menu): install `PixelPocket.cia` with FBI.
**3DSX**: copy `PixelPocket.3dsx` to `/3ds/` on the SD card and start it from the Homebrew Launcher.

Then:
1. Put your own `.gb` / `.gbc` files in `/roms/gb/` (or `/roms/gbc/`, `/3ds/PixelPocket/roms/`).
2. For sound, `/3ds/dspfirm.cdc` must exist — run [DSP1](https://github.com/zoogie/DSP1) once if it doesn't.

Saves, states and settings live in `/3ds/PixelPocket/`.
No games are included; please dump your own cartridges.

## Controls
| Where | Buttons |
|---|---|
| Browser | A play · Y favorite · X or ☰ settings · L/R tabs · ←/→ page · START quit · touch to scroll / pick |
| In game | Game Boy buttons as usual · bottom-screen buttons (save / load / fast forward / menu, size / filter / palette) · ZL menu |
| Defaults | L menu · R fast forward (change in Settings → button mapping) |
| Menu | ↑↓ select · ←→ change · A confirm · B back to game |

## Building
Needs [devkitPro](https://devkitpro.org/wiki/Getting_Started) with devkitARM, libctru, citro2d and citro3d.

```sh
make                 # PixelPocket.3dsx
make cia             # PixelPocket.cia (needs makerom + bannertool)
make art             # redraw icon.png / cia/banner.png from tools/make_art.py
```

`make cia` looks for the tools in `../tools` by default; point it elsewhere with
`make cia MAKEROM=/path/to/makerom BANNERTOOL=/path/to/bannertool`.

Note: a CIA must keep the stock Homebrew logo (`cia/app.rsf`). Real hardware rejects
CIAs with no logo or a modified one with "SD card removed".

## License
GPLv2, see [LICENSE](LICENSE). Pixel Pocket includes a modified Gambatte core
(© Sindre Aamås and the libretro contributors); every change is marked
`Pixel Pocket` in `core/gambatte/libgambatte`.

Game Boy is a trademark of Nintendo. This project is not affiliated with or endorsed by Nintendo.
