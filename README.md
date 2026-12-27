# XPOVSHELL : POV-Ray 2.2 pour Atari Falcon 030

> **Version modifiée et non officielle de POV-Ray 2.2**, par Haltero / Abstract.
> L'équipe POV-Ray n'en assure pas le support.

**Français** | [English](README.en.md)

![L'interface POVSHELL avec la scène RICK.POV chargée](docs/povshell.png)

*POVSHELL sous Hatari (Falcon, écran VGA 640x480).*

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
| `POVSHELL.PRG` | Interface GEM, à lancer en premier (FPU obligatoire) |
| `POVVIEW.PRG` | Aperçu Gouraud, utilisé par le bouton Preview |
| `POVRAY.TTP` | Rendu avec FPU et DSP |
| `POVRAY_FPU.TTP` | Rendu avec FPU, sans DSP |
| `POVSOFT.TTP` | Rendu sans FPU, beaucoup plus lent |

Copier les cinq fichiers dans un même dossier, puis lancer `POVSHELL.PRG`.

`POVSHELL.PRG` choisit sa langue d'après celle du TOS. Pour l'imposer, écrire
`lang=fr` ou `lang=en` dans `POVSHELL.CFG` (`lang=auto` par défaut).

## Vitesse

Mesures sous Hatari (Falcon 16 MHz, 68882, DSP), avant et après l'optimisation
de la v32. Les images sont identiques au bit près.

| Scène | Avant | v32 |
|---|---|---|
| Personnage en boîtes, 320x240, `+A0.3 +J0.4 +R3` | 10 min 11 s | 3 min 32 s |
| La même, 160x120 | 3 min 28 s | 1 min 12 s |

La v32 n'a pas encore été essayée sur un vrai Falcon. Le gain est presque nul
au-delà de 25 objets hors union. Conseils pour des scènes rapides :
`bin/LISEZMOI.TXT`.

## Compilation

Avec GCC 13 `m68k-atari-mintelf`, MiNTLib et fdlibm :

```sh
cd src
touch pvis.h pvtx.h           # évite d'appeler l'assembleur DSP (rg-asm)
make -f atari.mak             # povray.ttp : FPU + DSP
make -f atari.mak clean
make -f atari.mak nodsp       # povray.ttp : FPU seul
make -f atari.mak ui          # povshell.prg et povview.prg
```

La version sans FPU demande des bibliothèques compilées en `-msoft-float` :
voir `src/ATARI.DOC`.

## Modifications

Toutes les modifications sont décrites dans `src/ATARI.DOC`.

- Fichiers de POV-Ray modifiés, marqués en tête : `boxes.c`, `frame.h`,
  `lighting.c`, `objects.c`, `povproto.h`, `povray.c`, `ray.c`, `render.c`.
- Fichiers ajoutés : `atari.c`, `atari.mak`, `config.h`, `boxfast.*`, `shade.c`,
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
