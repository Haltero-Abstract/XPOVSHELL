# Makefile for POV-Ray 2.2 on Atari Falcon 030 (68030 + 68882 FPU + DSP 56001)
#
#   make -f atari.mak            FPU + DSP broad phase   -> povray.ttp
#   make -f atari.mak nodsp      FPU only (no DSPVIS)    -> povray.ttp
#                                (make -f atari.mak clean between the two)
#   make -f atari.mak ui         GEM shell and viewer    -> xpovshel.prg povview.prg
#
# Files (all lowercase when cross-compiling on a case-sensitive host):
#   original POV sources (unzip -L POVSRC.ZIP), then over them:
#   ataricon.h -> config.h ; atari.c dspvis.c dspvis.h pvis.h pvis.s56
#   render.c povray.c  (patched versions of the originals)
#
# pvis.h is the DSP code as a C array.  It is shipped pre-built; it is
# rebuilt from pvis.s56 with rg-asm when pvis.s56 is newer.

CC     = m68k-atari-mintelf-gcc
RGASM  = rg-asm
# GCC 13 defaults to the 68000: -m68030 -m68881 is required for the FPU.
# -std=gnu89 keeps the K&R style definitions of POV-Ray 2.2 happy.
CFLAGS = -c -O3 -m68030 -m68881 -std=gnu89 -w -fomit-frame-pointer -fno-math-errno -fno-strict-aliasing -DATARI -DBOXFAST -DDSPVIS
LFLAGS = -o povray.ttp -m68030 -m68881
OBJ    = o
MACHINE_OBJ = atari.$(OBJ) boxfast.$(OBJ) dspvis.$(OBJ)

.c.o :
	$(CC) $(CFLAGS) $*.c

POVOBJS = povray.$(OBJ) bezier.$(OBJ) blob.$(OBJ) bound.$(OBJ) boxes.$(OBJ)  \
	  camera.$(OBJ) colour.$(OBJ) cones.$(OBJ) csg.$(OBJ) discs.$(OBJ)   \
	  dump.$(OBJ) express.$(OBJ) gif.$(OBJ) gifdecod.$(OBJ)              \
	  hfield.$(OBJ) iff.$(OBJ) image.$(OBJ) lighting.$(OBJ)              \
	  matrices.$(OBJ) meshexp.$(OBJ) normal.$(OBJ) objects.$(OBJ) parse.$(OBJ)          \
	  pigment.$(OBJ) planes.$(OBJ) point.$(OBJ) poly.$(OBJ)              \
	  quadrics.$(OBJ) raw.$(OBJ) ray.$(OBJ) render.$(OBJ) spheres.$(OBJ) \
	  targa.$(OBJ) texture.$(OBJ) tokenize.$(OBJ) triangle.$(OBJ)        \
	  txttest.$(OBJ) vect.$(OBJ) $(MACHINE_OBJ)

povray.ttp: $(POVOBJS)
	$(CC) $(LFLAGS) $(POVOBJS) -lm

pvis.h: pvis.s56
	$(RGASM) --cpu=56001 --format=c.4 --entry-symbol=pvis_code pvis.s56 -o pvis.h

# boxfast.c (it includes shade.c) uses C99 declarations
boxfast.$(OBJ): boxfast.c shade.c autogrp.c boxfast.h config.h frame.h povproto.h vector.h
	$(CC) $(CFLAGS) -std=gnu99 boxfast.c

dspvis.$(OBJ): dspvis.c dspvis.h pvis.h config.h frame.h povproto.h vector.h
render.$(OBJ) povray.$(OBJ) lighting.$(OBJ): dspvis.h boxfast.h

$(POVOBJS): config.h frame.h povproto.h vector.h

# FPU only: same sources, DSPVIS not defined, dspvis.c not linked
nodsp:
	$(MAKE) -f atari.mak CFLAGS="-c -O3 -m68030 -m68881 -std=gnu89 -w -fomit-frame-pointer -fno-math-errno -fno-strict-aliasing -DATARI -DBOXFAST" \
	        MACHINE_OBJ="atari.$(OBJ) boxfast.$(OBJ)"

# GEM interface: povview.c is linked in xpovshel.prg too, as a library (PV_LIB)
UIFLAGS = -O2 -m68030 -m68881 -w
ui: xpovshel.prg povview.prg

xpovshel.prg: povshell.c povview.c povdsp.c povparse.c pvtx.h traps.h
	$(CC) $(UIFLAGS) -DPV_LIB -c povview.c -o pvlib.$(OBJ)
	$(CC) $(UIFLAGS) povshell.c pvlib.$(OBJ) povdsp.c povparse.c -o xpovshel.prg -lm

povview.prg: povview.c povdsp.c povparse.c pvtx.h traps.h
	$(CC) $(UIFLAGS) povview.c povdsp.c povparse.c -o povview.prg -lm

clean:
	rm -f *.$(OBJ) povray.ttp xpovshel.prg povview.prg
