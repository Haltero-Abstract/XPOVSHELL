# XPOVSHELL: POV-Ray 2.2 for the Atari Falcon 030

> **Modified and unofficial version of POV-Ray 2.2**, by Haltero / Abstract.
> It is not supported by the POV-Ray Team.

[Français](README.md) | **English**

![The POVSHELL interface with the RICK.POV scene loaded](docs/povshell.png)

*POVSHELL running in Hatari (Falcon, 640x480 VGA screen).*

## Contents

| Folder | Contents |
|---|---|
| `bin/` | The programs, ready to copy to the Falcon |
| `src/` | The complete source code (`ATARI.DOC`, in French: history and build notes) |
| `scenes/` | A sample scene, `RICKMUR.POV` |
| `docs/` | The screenshot |
| `POVLEGAL.DOC` | The POV-Ray 2.2 licence |

## Programs

| File | Purpose |
|---|---|
| `POVSHELL.PRG` | GEM interface, start here (FPU required) |
| `POVVIEW.PRG` | Gouraud previewer, used by the Preview button |
| `POVRAY.TTP` | Renderer using the FPU and the DSP |
| `POVRAY_FPU.TTP` | Renderer using the FPU, without the DSP |
| `POVSOFT.TTP` | Renderer for machines without an FPU, much slower |

Copy the five files into the same folder, then run `POVSHELL.PRG`.

## The interface in English

The interface is in French. These are its labels:

| Label | Meaning |
|---|---|
| Scene... / Image... | Choose the scene / the output image |
| Taille | Image size |
| Antialias, seuil / Jitter / Prof. | Antialiasing and its threshold / jitter / depth |
| Brouillon (rapide) | Fast draft mode |
| DSP actif | Use the DSP |
| Temps limite, s | Time limit, in seconds |
| Sans reflets | No reflection or transparency (with the time limit) |
| Affichage | Show the image while rendering |
| Abandon / Continuer | Allow aborting with a key / continue an interrupted render |
| Biblio +L / Extra | Library path / extra command-line options |
| Rendu | Render |
| Sauver / Charger / Quitter | Save settings / load settings / quit |

## Speed

Measured in Hatari (16 MHz Falcon, 68882, DSP), before and after the v32
optimisation. The images are bit-for-bit identical.

| Scene | Before | v32 |
|---|---|---|
| Character made of boxes, 320x240, `+A0.3 +J0.4 +R3` | 10 min 11 s | 3 min 32 s |
| Same scene, 160x120 | 3 min 28 s | 1 min 12 s |

v32 has not been tried on a real Falcon yet.

For fast scenes:

- Group boxes in a `union { }` with a single rotate/scale/translate at the end,
  and add `bounded_by { box { } }`.
- Add `bounded_by { box { } }` to cylinders, cones and other shapes too. A
  single unbounded object turns the shadow and reflection areas off.
- Layered textures, `normal`, `specular`, `crand`, spotlights, area lights and
  fog use the original, slower lighting code.
- With more than 25 objects outside unions, there is almost no gain.

## Building

With GCC 13 `m68k-atari-mintelf`, MiNTLib and fdlibm:

```sh
cd src
touch pvis.h pvtx.h           # avoids calling the DSP assembler (rg-asm)
make -f atari.mak             # povray.ttp: FPU + DSP
make -f atari.mak clean
make -f atari.mak nodsp       # povray.ttp: FPU only
make -f atari.mak ui          # povshell.prg and povview.prg
```

The version without FPU needs libraries built with `-msoft-float`: see
`src/ATARI.DOC`.

## Changes

All changes are described in `src/ATARI.DOC` (in French).

- Modified POV-Ray files, marked at the top: `boxes.c`, `frame.h`,
  `lighting.c`, `objects.c`, `povproto.h`, `povray.c`, `ray.c`, `render.c`.
- Added files: `atari.c`, `atari.mak`, `config.h`, `boxfast.*`, `shade.c`,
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
