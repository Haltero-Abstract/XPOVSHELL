# XPOVSHELL: POV-Ray 2.2 for the Atari Falcon 030

> **Modified and unofficial version of POV-Ray 2.2**, by Haltero / Abstract.
> It is not supported by the POV-Ray Team.

[Français](README.md) | **English**

![The XPOVSHELL interface with the RICK.POV scene loaded](docs/xpovshell-en.png)

*XPOVSHELL running in Hatari (Falcon, 640x480 VGA screen).*

## Contents

| Folder | Contents |
|---|---|
| `bin/` | The programs, ready to copy to the Falcon |
| `src/` | The complete source code (`ATARI.DOC`, in French: history and build notes) |
| `scenes/` | A sample scene, `RICKMUR.POV` |
| `docs/` | The screenshots |
| `POVLEGAL.DOC` | The POV-Ray 2.2 licence |

## Programs

| File | Purpose |
|---|---|
| `XPOVSHEL.PRG` | GEM interface, start here (FPU required) |
| `POVVIEW.PRG` | Gouraud previewer, used by the Preview button |
| `POVRAY.TTP` | Renderer using the FPU and the DSP |
| `POVRAY_FPU.TTP` | Renderer using the FPU, without the DSP |
| `POVSOFT.TTP` | Renderer for machines without an FPU, much slower |

Copy the five files into the same folder, then run `XPOVSHEL.PRG`.

`XPOVSHEL.PRG` follows the language of the TOS: French on a French TOS, English
on any other. To force it, write `lang=en` or `lang=fr` in `XPOVSHEL.CFG` (the
default is `lang=auto`).

## Speed

Compared with the official version 2.2, built for the Falcon without our
optimisations (same compiler, using the FPU). The images are bit-for-bit
identical.

| Scene | Official 2.2 | XPOVSHELL | Time saved | Speed |
|---|---|---|---|---|
| Character made of boxes, reflective floor, 320x240 | 10 min 03 s | 3 min 30 s | 65% | x 2.9 |
| Same scene, 160x120 | 3 min 27 s | 1 min 11 s | 66% | x 2.9 |
| `scenes/RICKMUR.POV`, 160x120 | 1 min 56 s | 42 s | 64% | x 2.8 |
| Four reflective spheres on a chequered floor, 160x120 | 5 min 06 s | 2 min 54 s | 43% | x 1.8 |

Measured in Hatari (16 MHz Falcon, 68882, DSP) with `+A0.3 +J0.4 +R3`. Nothing
has been measured on a real Falcon yet.

### Scenes with many objects

Once the scene is parsed, the program groups neighbouring objects by itself. The
`.POV` file is not modified. Measured at 80x60, identical images:

| Scene | Official 2.2 | XPOVSHELL | Time saved |
|---|---|---|---|
| 40 boxes placed one by one | 26 s | 10 s | 62% |
| 40 spheres placed one by one | 26 s | 10 s | 62% |
| 6 characters (90 boxes), `union` without `bounded_by` | 40 s | 20 s | 50% |
| 6 characters (90 boxes), `union` with `bounded_by` | 1 min 08 s | 20 s | 71% |
| 120 loose boxes, spheres and cylinders | 39 s | 22 s | 44% |

The gain is smaller, sometimes zero, with a lot of glass, CSG shapes, area lights
or complex textures. The environment variable `POVAUTO=0` turns grouping off.

Layered textures, `normal`, `specular`, `crand`, spotlights, area lights and fog
use the original, slower lighting code.

## Building

With GCC 13 `m68k-atari-mintelf`, MiNTLib and fdlibm:

```sh
cd src
touch pvis.h pvtx.h           # avoids calling the DSP assembler (rg-asm)
make -f atari.mak             # povray.ttp: FPU + DSP
make -f atari.mak clean
make -f atari.mak nodsp       # povray.ttp: FPU only
make -f atari.mak ui          # xpovshel.prg and povview.prg
```

The version without FPU needs libraries built with `-msoft-float`: see
`src/ATARI.DOC`.

## Changes

All changes are described in `src/ATARI.DOC` (in French).

- Modified POV-Ray files, marked at the top: `boxes.c`, `frame.h`,
  `lighting.c`, `objects.c`, `povproto.h`, `povray.c`, `ray.c`, `render.c`.
- Added files: `atari.c`, `atari.mak`, `config.h`, `boxfast.*`, `shade.c`, `autogrp.c`,
  `dspvis.*`, `pvis.*`, `meshexp.c`, `povshell.c`, `povview.c`, `povparse.c`,
  `povdsp.c`, `pvtx.*`, `traps.h`.
- The other files in `src/` are the unchanged POV-Ray 2.2 files.

## Official POV-Ray

- Version 2.2, with documentation and scenes:
  <https://www.povray.org/ftp/pub/povray/Old-Versions/Official-2.2/>
- Current version: <https://www.povray.org/download/>

## Licence and support

POV-Ray belongs to the POV-Ray Team and is based on DKBTrace by David K. Buck
and Aaron A. Collins. This repository follows the conditions of `POVLEGAL.DOC`
for custom versions. POV-Ray code may not be reused in other software, and
commercial distribution requires the team's permission.

Questions and bugs for this version:
[Issues](https://github.com/Haltero-Abstract/XPOVSHELL/issues). Please do not
contact the POV-Ray Team about it.
