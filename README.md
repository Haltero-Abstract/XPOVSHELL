# XPOVSHELL : POV-Ray 2.2 pour Atari Falcon 030

> **Version modifiée et non officielle de POV-Ray 2.2**, par Haltero / Abstract.
> L'équipe POV-Ray n'en assure pas le support.

**Français** | [English](README.en.md)

![L'interface XPOVSHELL avec la scène RICK.POV chargée](docs/xpovshell.png)

*XPOVSHELL sous Hatari (Falcon, écran VGA 640x480).*

L'interface s'affiche en français sur un TOS français, et en anglais sur les
autres.

## Contenu

| Dossier | Contenu |
|---|---|
| `bin/` | Les programmes prêts à copier sur le Falcon |
| `src/` | Les sources complètes (`ATARI.DOC` : historique et compilation) |
| `scenes/` | Une scène d'exemple, `RICKMUR.POV` |
| `docs/` | Les captures d'écran |
| `POVLEGAL.DOC` | La licence de POV-Ray 2.2 |

## Programmes

| Fichier | Rôle |
|---|---|
| `XPOVSHEL.PRG` | Interface GEM, à lancer en premier (FPU obligatoire) |
| `POVVIEW.PRG` | Aperçu Gouraud, utilisé par le bouton Preview |
| `POVRAY.TTP` | Rendu avec FPU et DSP |
| `POVRAY_FPU.TTP` | Rendu avec FPU, sans DSP |
| `POVSOFT.TTP` | Rendu sans FPU, beaucoup plus lent |

Copier les cinq fichiers dans un même dossier, puis lancer `XPOVSHEL.PRG`.

`XPOVSHEL.PRG` choisit sa langue d'après celle du TOS. Pour l'imposer, écrire
`lang=fr` ou `lang=en` dans `XPOVSHEL.CFG` (`lang=auto` par défaut).

## Vitesse

Comparaison avec la version officielle 2.2, compilée pour le Falcon sans nos
optimisations (même compilateur, avec le FPU). Les images sont identiques au
bit près.

| Scène | 2.2 officielle | XPOVSHELL | Temps gagné | Vitesse |
|---|---|---|---|---|
| Personnage en boîtes, sol réfléchissant, 320x240 | 10 min 03 s | 3 min 30 s | 65 % | x 2,9 |
| La même, 160x120 | 3 min 27 s | 1 min 11 s | 66 % | x 2,9 |
| `scenes/RICKMUR.POV`, 160x120 | 1 min 56 s | 42 s | 64 % | x 2,8 |
| Quatre sphères avec reflets sur un damier, 160x120 | 5 min 06 s | 2 min 54 s | 43 % | x 1,8 |

Mesures sous Hatari (Falcon 16 MHz, 68882, DSP) avec `+A0.3 +J0.4 +R3`. Rien
n'a encore été mesuré sur un vrai Falcon.

### Scènes avec beaucoup d'objets

Le programme regroupe lui-même les objets voisins après la lecture de la scène,
sans modifier le fichier `.POV`. Mesures en 80x60, images identiques :

| Scène | 2.2 officielle | XPOVSHELL | Temps gagné |
|---|---|---|---|
| 40 boîtes posées une par une | 26 s | 10 s | 62 % |
| 40 sphères posées une par une | 26 s | 10 s | 62 % |
| 6 personnages (90 boîtes), `union` sans `bounded_by` | 40 s | 20 s | 50 % |
| 6 personnages (90 boîtes), `union` avec `bounded_by` | 1 min 08 s | 20 s | 71 % |
| 120 boîtes, sphères et cylindres en vrac | 39 s | 22 s | 44 % |

Le gain est plus faible, parfois nul, avec beaucoup de verre, de découpes (CSG),
de lumières étendues ou de textures complexes. La variable d'environnement
`POVAUTO=0` coupe le regroupement. Autres conseils : `bin/LISEZMOI.TXT`.

## Compilation

Avec GCC 13 `m68k-atari-mintelf`, MiNTLib et fdlibm :

```sh
cd src
touch pvis.h pvtx.h           # évite d'appeler l'assembleur DSP (rg-asm)
make -f atari.mak             # povray.ttp : FPU + DSP
make -f atari.mak clean
make -f atari.mak nodsp       # povray.ttp : FPU seul
make -f atari.mak ui          # xpovshel.prg et povview.prg
```

La version sans FPU demande des bibliothèques compilées en `-msoft-float` :
voir `src/ATARI.DOC`.

## Modifications

Toutes les modifications sont décrites dans `src/ATARI.DOC`.

- Fichiers de POV-Ray modifiés, marqués en tête : `boxes.c`, `frame.h`,
  `lighting.c`, `objects.c`, `povproto.h`, `povray.c`, `ray.c`, `render.c`.
- Fichiers ajoutés : `atari.c`, `atari.mak`, `config.h`, `boxfast.*`, `shade.c`, `autogrp.c`,
  `dspvis.*`, `pvis.*`, `meshexp.c`, `povshell.c`, `povview.c`, `povparse.c`,
  `povdsp.c`, `pvtx.*`, `traps.h`.
- Les autres fichiers de `src/` sont ceux de POV-Ray 2.2, inchangés.

## POV-Ray officiel

- Version 2.2, avec documentation et scènes :
  <https://www.povray.org/ftp/pub/povray/Old-Versions/Official-2.2/>
- Version actuelle : <https://www.povray.org/download/>

## Licence et support

POV-Ray est la propriété de la POV-Ray Team, d'après DKBTrace de David K. Buck
et Aaron A. Collins. Ce dépôt suit les conditions de `POVLEGAL.DOC` pour les
versions modifiées. Il est interdit de reprendre du code de POV-Ray dans un
autre logiciel, et une diffusion commerciale demande l'accord de l'équipe.

Questions et bugs de cette version :
[Issues](https://github.com/Haltero-Abstract/XPOVSHELL/issues). Merci de ne pas
écrire à l'équipe POV-Ray à son sujet.
