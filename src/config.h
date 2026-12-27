/****************************************************************************
*                ataricon.h
*
*  POV-Ray 2.2 - machine configuration for the Atari Falcon 030
*  (68030 + 68882 FPU, DSP 56001, 16 bit true colour display).
*
*  Copy this file to SOURCE/config.h before building.
*
*  Build flags (GCC / MiNTLib):  -m68030 -m68881 -O2
*  Host test build (no Atari):   -DATARI_HOST_TEST
*****************************************************************************/

#ifndef ATARICON_H
#define ATARICON_H

#include <stdlib.h>
#include <math.h>

/* ANSI prototypes */
#define PARAMS(x) x

/* With -m68881 GCC defines __HAVE_68881__.  math-68881.h then replaces
   sqrt, sin, cos, pow, fabs... by inline FPU instructions (fsqrt, fsin ...).
   POV-Ray calls sqrt() directly in many places (VLength, VNormalize,
   Intersect_Sphere...), so no change to the engine is needed. */
#if defined(__HAVE_68881__) && !defined(ATARI_NO_INLINE_FPU)
#include <math-68881.h>
#define ATARI_FPU 1
#endif

#define EPSILON 1.0e-5

/* TARGA.C, DUMP.C and RAW.C reopen the image after each line.  On TOS without
   MiNT the freopen() of MiNTLib leaves a file handle open every time, until
   none is left for POVRAY.LOG: close and open again instead (ATARI.C). */
#define freopen atari_freopen

#define FILENAME_SEPARATOR "\\"
#define READ_FILE_STRING   "rb"
#define WRITE_FILE_STRING  "wb"
#define APPEND_FILE_STRING "ab"

#define STARTUP_POVRAY    atari_init_POVRAY();
#define TEST_ABORT        atari_test_abort();
#define FINISH_POVRAY     atari_finish_POVRAY();
#define WAIT_FOR_KEYPRESS atari_wait_key();

#ifdef ATARI_FPU
#define COMPILER_VER ".atari.fpu"
#else
#define COMPILER_VER ".atari"
#endif

void atari_init_POVRAY PARAMS((void));
void atari_finish_POVRAY PARAMS((void));
void atari_test_abort PARAMS((void));
void atari_wait_key PARAMS((void));

#endif /* ATARICON_H */
