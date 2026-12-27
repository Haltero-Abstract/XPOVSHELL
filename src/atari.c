/****************************************************************************
*                atari.c
*
*  POV-Ray 2.2 - machine specific module for the Atari Falcon 030.
*
*  - display_init/plot/finished/close : Falcon 16 bit true colour screen
*    (RRRRRGGGGGGBBBBB), resolution kept from the current video mode
*  - TEST_ABORT : Ctrl-C polling while rendering
*  - stack size : POV's Trace() is recursive, TOS default stack is too small
*
*  Nothing here depends on osbind.h: the few TOS calls needed are done with
*  small inline trap wrappers, so it builds with GCC (MiNTLib or not).
*  With -DATARI_HOST_TEST the TOS calls become stubs (build on a PC).
*****************************************************************************/

#include <stdio.h>
#include "frame.h"
#include "povproto.h"

extern volatile int Stop_Flag;

FILE *atari_freopen (const char *name, const char *mode, FILE *f)
   {
   if (f != NULL) fclose (f);
   return fopen (name, mode);
   }

/* ------------------------------------------------------------------ */
/*  TOS trap wrappers                                                  */
/* ------------------------------------------------------------------ */

#if (defined(__mc68000__) || defined(__m68k__)) && !defined(ATARI_HOST_TEST)

long _stksize = 262144L;           /* 256 KB stack (MiNTLib convention) */

#define TRAP_CLOBBER "d1","d2","a0","a1","a2","memory","cc"

/* XBIOS / GEMDOS call without argument */
#define TRAP_0(trap, fn) __extension__ ({                          \
   register long _r __asm__("d0");                                 \
   __asm__ volatile ("movw %1,%%sp@-\n\t"                          \
                     "trap #" #trap "\n\t"                         \
                     "addql #2,%%sp"                               \
        : "=r"(_r) : "g"((short)(fn)) : TRAP_CLOBBER);             \
   _r; })

/* ... with one word argument */
#define TRAP_W(trap, fn, a) __extension__ ({                       \
   register long _r __asm__("d0");                                 \
   short _a = (short)(a);                                          \
   __asm__ volatile ("movw %2,%%sp@-\n\t"                          \
                     "movw %1,%%sp@-\n\t"                          \
                     "trap #" #trap "\n\t"                         \
                     "addql #4,%%sp"                               \
        : "=r"(_r) : "g"((short)(fn)), "r"(_a) : TRAP_CLOBBER);    \
   _r; })

/* ... with one long argument */
#define TRAP_L(trap, fn, a) __extension__ ({                       \
   register long _r __asm__("d0");                                 \
   long _a = (long)(a);                                            \
   __asm__ volatile ("movl %2,%%sp@-\n\t"                          \
                     "movw %1,%%sp@-\n\t"                          \
                     "trap #" #trap "\n\t"                         \
                     "addql #6,%%sp"                               \
        : "=r"(_r) : "g"((short)(fn)), "r"(_a) : TRAP_CLOBBER);    \
   _r; })

/* ... with one long and one word argument (stack: fn, long, word) */
#define TRAP_LW(trap, fn, a, b) __extension__ ({                   \
   register long _r __asm__("d0");                                 \
   long _a = (long)(a);                                            \
   short _b = (short)(b);                                          \
   __asm__ volatile ("movw %3,%%sp@-\n\t"                          \
                     "movl %2,%%sp@-\n\t"                          \
                     "movw %1,%%sp@-\n\t"                          \
                     "trap #" #trap "\n\t"                         \
                     "lea %%sp@(8),%%sp"                           \
        : "=r"(_r) : "g"((short)(fn)), "r"(_a), "r"(_b)            \
        : TRAP_CLOBBER);                                           \
   _r; })

/* ... with long, long, word, word (Setscreen/VsetScreen) */
#define TRAP_LLWW(trap, fn, a, b, c, d) __extension__ ({           \
   register long _r __asm__("d0");                                 \
   long _a = (long)(a), _b = (long)(b);                            \
   short _c = (short)(c), _d = (short)(d);                         \
   __asm__ volatile ("movw %5,%%sp@-\n\t"                          \
                     "movw %4,%%sp@-\n\t"                          \
                     "movl %3,%%sp@-\n\t"                          \
                     "movl %2,%%sp@-\n\t"                          \
                     "movw %1,%%sp@-\n\t"                          \
                     "trap #" #trap "\n\t"                         \
                     "lea %%sp@(14),%%sp"                          \
        : "=r"(_r) : "g"((short)(fn)), "r"(_a), "r"(_b),           \
                     "r"(_c), "r"(_d)                              \
        : TRAP_CLOBBER);                                           \
   _r; })

/* ... word, word, long (VgetRGB / VsetRGB : index, count, array) */
#define TRAP_WWL(trap, fn, a, b, c) __extension__ ({              \
   register long _r __asm__("d0");                                 \
   short _a = (short)(a), _b = (short)(b);                         \
   long _c = (long)(c);                                            \
   __asm__ volatile ("movl %4,%%sp@-\n\t"                          \
                     "movw %3,%%sp@-\n\t"                          \
                     "movw %2,%%sp@-\n\t"                          \
                     "movw %1,%%sp@-\n\t"                          \
                     "trap #" #trap "\n\t"                         \
                     "lea %%sp@(10),%%sp"                          \
        : "=r"(_r) : "g"((short)(fn)), "r"(_a), "r"(_b), "r"(_c)   \
        : TRAP_CLOBBER);                                           \
   _r; })

/* ... word, word (Setcolor : index, colour) */
#define TRAP_WW(trap, fn, a, b) __extension__ ({                   \
   register long _r __asm__("d0");                                 \
   short _a = (short)(a), _b = (short)(b);                         \
   __asm__ volatile ("movw %3,%%sp@-\n\t"                          \
                     "movw %2,%%sp@-\n\t"                          \
                     "movw %1,%%sp@-\n\t"                          \
                     "trap #" #trap "\n\t"                         \
                     "addql #6,%%sp"                               \
        : "=r"(_r) : "g"((short)(fn)), "r"(_a), "r"(_b)            \
        : TRAP_CLOBBER);                                           \
   _r; })

/* Crawcin (0x07), not Cnecin (0x08): Cnecin kills the program on ^C and the
   screen mode / palette would never be given back. */
#define Cnecin()          TRAP_0(1, 0x07)          /* GEMDOS */
#define Cconis()          TRAP_0(1, 0x0B)
#define Mxalloc(sz, mode) TRAP_LW(1, 0x44, sz, mode)
#define Mfree(addr)       TRAP_L(1, 0x49, addr)
#define Physbase()        TRAP_0(14, 2)            /* XBIOS */
#define Logbase()         TRAP_0(14, 3)
#define Vsync()           TRAP_0(14, 37)
#define VsetMode(m)       TRAP_W(14, 88, m)
#define VgetMonitor()     TRAP_0(14, 89)
#define VgetSize(m)       TRAP_W(14, 91, m)
#define VsetScreen(l,p,r,m) TRAP_LLWW(14, 5, l, p, r, m)
#define Setcolor(i,c)     TRAP_WW(14, 7, i, c)
#define Supexec(f)        TRAP_L(14, 38, f)
#define VsetRGB(i,n,p)    TRAP_WWL(14, 93, i, n, p)
#define VgetRGB(i,n,p)    TRAP_WWL(14, 94, i, n, p)

#else   /* ---------------- host test stubs ---------------- */

#define Cnecin()            0L
#define Cconis()            0L
#define Mxalloc(sz, mode)   ((long)malloc((size_t)(sz)))
#define Mfree(addr)         (free((void *)(addr)), 0L)
#define Physbase()          0L
#define Logbase()           0L
#define Vsync()             0L
#define VsetMode(m)         0L
#define VgetMonitor()       2L
#define VgetSize(m)         (320L*240L*2L)
#define VsetScreen(l,p,r,m) 0L
#define Setcolor(i,c)       0L
#define Supexec(f)          0L
#define VsetRGB(i,n,p)      0L
#define VgetRGB(i,n,p)      0L

#endif

/* ------------------------------------------------------------------ */
/*  Falcon video constants                                             */
/* ------------------------------------------------------------------ */

#define FAL_BPS_MASK  0x0007
#define FAL_BPS16     0x0004
#define FAL_COL80     0x0008
#define FAL_STMODES   0x0080
#define FAL_VGA       0x0010
#define FAL_PAL       0x0020
#define FAL_VERTFLAG  0x0100

/* ------------------------------------------------------------------ */
/*  State                                                              */
/* ------------------------------------------------------------------ */

static int  screen_ok = 0;
static long old_log, old_phys, old_mode;
static long old_pal[256];              /* Falcon palette (0x00RRGGBB)   */
static short old_st[16];               /* ST compatible palette         */
static int  pal_saved = 0;
static long hw_pal[256];               /* hardware palette registers $FFFF9800 */
static short hw_st[16];                /* hardware ST palette  $FFFF8240       */

#if (defined(__mc68000__) || defined(__m68k__)) && !defined(ATARI_HOST_TEST)
/* The palette registers are supervisor-only: read / write them under Supexec. */
static long hw_pal_get (void)
   {
   volatile long *f = (volatile long *) 0xFFFF9800L;
   volatile short *st = (volatile short *) 0xFFFF8240L;
   int i;
   for (i = 0; i < 256; i++) hw_pal[i] = f[i];
   for (i = 0; i < 16; i++) hw_st[i] = st[i];
   return 0;
   }
static long hw_pal_put (void)
   {
   volatile long *f = (volatile long *) 0xFFFF9800L;
   volatile short *st = (volatile short *) 0xFFFF8240L;
   int i;
   for (i = 0; i < 256; i++) f[i] = hw_pal[i];
   for (i = 0; i < 16; i++) st[i] = hw_st[i];
   return 0;
   }
#else
static long hw_pal_get (void) { return 0; }
static long hw_pal_put (void) { return 0; }
#endif
static long raw_block = 0;             /* Mxalloc'd block (to free)     */
static unsigned short *screen = NULL;  /* 16 bit pixels                 */
static int  scr_w = 0, scr_h = 0;

/* ------------------------------------------------------------------ */
/*  Hooks used through ataricon.h                                      */
/* ------------------------------------------------------------------ */

/* keyboard for the interactive preview: scancode<<16 | ascii, 0 = none */
long Atari_KeyPoll ()
   {
   if (Cconis () != 0L) return Cnecin ();
   return 0L;
   }

long Atari_KeyWait ()
   {
   long k = Cnecin ();
   return k ? k : 1L;
   }

/* 200 Hz system timer (GEMDOS time has only a 2 s resolution) */
static long read_hz200 (void)
   {
   return *(volatile long *) 0x4BAL;
   }

long Atari_Ticks ()
   {
   return (long) Supexec (read_hz200);
   }

void atari_init_POVRAY ()
   {
   }

void atari_finish_POVRAY ()
   {
   }

void atari_wait_key ()
   {
   Cnecin();                    /* wait for a key press */
   }

/* Called for every pixel: poll the keyboard, Ctrl-C = abort. */
void atari_test_abort ()
   {
   static int Count = 0;

   if ((++Count & 31) != 0)      /* one GEMDOS call every 32 pixels */
      return;
   if (Cconis() != 0L)
      {
      long c = Cnecin();
      if ((c & 0xFFL) == 3L)    /* ^C */
         Stop_Flag = TRUE;
      }
   }

/* ------------------------------------------------------------------ */
/*  Display                                                            */
/* ------------------------------------------------------------------ */

void display_init (width, height)
   int width, height;
   {
   long mode, bytes;

   screen_ok = 0;

   if (VgetMonitor() == 0L)
      {
      fprintf (stderr, "Monochrome monitor: no display.\n");
      return;
      }

   old_log  = Logbase();
   old_phys = Physbase();
   old_mode = VsetMode(-1);

   /* save the palette so that the desktop colours come back at the end */
   {
   int i;
   VgetRGB (0, 256, (long) old_pal);
   for (i = 0; i < 16; i++) old_st[i] = (short) Setcolor (i, -1);
   Supexec (hw_pal_get);              /* and the raw registers themselves */
#ifdef PALDEBUG
   fprintf (stderr, "PAL saved: st0=%04x st1=%04x f0=%08lx f1=%08lx\n", hw_st[0]&0xFFFF, hw_st[1]&0xFFFF, hw_pal[0], hw_pal[1]);
#endif
   pal_saved = 1;
   }

   /* switch to a known true colour mode that fits the image; the saved
      mode is put back in display_close().  VGA: 320x240 (line doubled) or
      640x480.  RGB/TV: 320x200 or 640x400 (interlaced).                */
   if (VgetMonitor() == 2L)
      {
      mode = FAL_VGA | FAL_BPS16;
      if (width <= 320 && height <= 240) mode |= FAL_VERTFLAG;     /* 320x240 */
      else mode |= FAL_COL80;                                       /* 640x480 */
      }
   else
      {
      mode = (old_mode & FAL_PAL) | FAL_BPS16;
      if (width > 320 || height > 200) mode |= FAL_COL80 | FAL_VERTFLAG;  /* 640x400 */
      }
   scr_w = (mode & FAL_COL80) ? 640 : 320;
   bytes = VgetSize((short)mode);
   scr_h = (int)(bytes / ((long)scr_w * 2L));

   raw_block = Mxalloc(bytes + 256L, 0);   /* ST-RAM for the video chip */
   if (raw_block == 0L || raw_block == -39L)
      {
      raw_block = 0L;
      fprintf (stderr, "Not enough ST-RAM for the display.\n");
      return;
      }

   screen = (unsigned short *) ((raw_block + 255L) & ~255L);
   memset (screen, 0, (size_t)bytes);

   VsetScreen ((long)screen, (long)screen, 3, (short)mode);
   Vsync();
   memset (screen, 0, (size_t)bytes);       /* black, after the mode change */

   if (width > scr_w || height > scr_h)
      fprintf (stderr, "Image %dx%d larger than screen %dx%d: clipped.\n",
               width, height, scr_w, scr_h);

   screen_ok = 1;
   }

void display_plot (x, y, Red, Green, Blue)
   int x, y;
   unsigned char Red, Green, Blue;
   {
   if (!screen_ok || x < 0 || y < 0 || x >= scr_w || y >= scr_h)
      return;

   screen[(long)y * scr_w + x] =
      (unsigned short) (((Red   & 0xF8) << 8) |
                        ((Green & 0xFC) << 3) |
                         (Blue          >> 3));
   }

void display_finished ()
   {
   if (screen_ok)
      {
      while (Cconis() != 0L)    /* flush pending keys */
         Cnecin();
      Cnecin();                 /* wait for a key press */
      }
   }

void display_close ()
   {
   if (screen_ok)
      {
      VsetScreen (old_log, old_phys, 3, (short)old_mode);
      Vsync();
      if (pal_saved)                 /* give the palette back */
         {
         int i;
         VsetRGB (0, 256, (long) old_pal);
         for (i = 0; i < 16; i++) Setcolor (i, old_st[i]);
         Vsync(); Vsync();           /* TOS applies the mode change at the next VBL */
         Supexec (hw_pal_put);
         VsetRGB (0, 256, (long) old_pal);
#ifdef PALDEBUG
         Supexec (hw_pal_get);
         fprintf (stderr, "PAL after: st0=%04x st1=%04x f0=%08lx f1=%08lx\n", hw_st[0]&0xFFFF, hw_st[1]&0xFFFF, hw_pal[0], hw_pal[1]);
#endif
         pal_saved = 0;
         }
      screen_ok = 0;
      }
   if (raw_block != 0L)
      {
      Mfree (raw_block);
      raw_block = 0L;
      }
   screen = NULL;
   }

/* ------------------------------------------------------------------ */
/* POVRAY.LOG : who did what (68030 / FPU / DSP) during the rendering  */

#include <time.h>
extern time_t tstart;
extern long Number_Of_Pixels, Number_Of_Rays, Number_Of_Pixels_Supersampled;
extern long Ray_Sphere_Tests, Ray_Plane_Tests, Ray_Triangle_Tests, Ray_Quadric_Tests,
            Ray_Blob_Tests, Ray_Box_Tests, Ray_Cone_Tests, Ray_Disc_Tests, Ray_Poly_Tests,
            Ray_Bicubic_Tests, Ray_Ht_Field_Tests, Ray_Ht_Field_Box_Tests,
            Bounding_Region_Tests, Clipping_Region_Tests, Calls_To_Noise,
            Calls_To_DNoise, Shadow_Ray_Tests, Reflected_Rays_Traced,
            Refracted_Rays_Traced;
extern char Input_File_Name[];
extern int Realtime_Step;
extern int Fast_Mode, Budget_Secs, Budget_Lite, Budget_Step, Budget_Done;
extern FRAME Frame;
#ifdef DSPVIS
extern void DspVis_Counts (unsigned long *p, unsigned long *s, unsigned long *n);
extern unsigned long DspVis_Skipped, DspVis_Tested;
#endif

static long log_cpu, log_fpu;
#if (defined(__mc68000__) || defined(__m68k__)) && !defined(ATARI_HOST_TEST)
static long log_cookies (void)
   {
   long *jar = *(long **) 0x5A0L;
   log_cpu = log_fpu = 0;
   if (jar) while (jar[0])
      {
      if (jar[0] == 0x5F435055L) log_cpu = jar[1];     /* _CPU */
      if (jar[0] == 0x5F465055L) log_fpu = jar[1];     /* _FPU */
      jar += 2;
      }
   return 0;
   }
#else
static long log_cookies (void) { log_cpu = 30; log_fpu = 0; return 0; }
#endif

void Atari_Log ()
   {
   FILE *f;
   { char *pe = getenv ("POVLOG"); if (pe && pe[0] == '0') return; }
   time_t now;
   long secs, tests, nodsp, obj;
   unsigned long p = 0, s = 0, n = 0;
   const char *hard;

   if (Number_Of_Pixels == 0) return;
   f = fopen ("POVRAY.LOG", "w");
   if (f == NULL) return;
   Supexec (log_cookies);
   time (&now);
   secs = (long) difftime (now, tstart);
   hard = (log_fpu >> 16) ? "68881/68882 present" : "no FPU";

   fprintf (f, "POV-Ray 2.2 Falcon - %s\n", Input_File_Name);
   fprintf (f, "------------------------------------------------------\n");
   fprintf (f, "Time %ldh %02ldm %02lds  (%ld pixels, %ld rays, %ld supersampled)\n\n",
            secs / 3600, (secs / 60) % 60, secs % 60,
            Number_Of_Pixels, Number_Of_Rays, Number_Of_Pixels_Supersampled);
   fprintf (f, "Image %dx%d (%ld pixels)\n", Frame.Screen_Width, Frame.Screen_Height,
            (long) Frame.Screen_Width * (long) Frame.Screen_Height);
   if (Realtime_Step > 0)
      fprintf (f, "INTERACTIVE PREVIEW mode (+N%d): coarse trace, shadows, keyboard camera. DSP not used.\n\n", Realtime_Step);
   else if (Budget_Secs > 0)
      fprintf (f, "TIME BUDGET MODE: %d s%s - %s (finest grid reached: step %d). Shadows kept. DSP not used.\n\n",
               Budget_Secs, Budget_Lite ? ", no reflection/transparency" : "",
               Budget_Done ? "image fully refined within the budget" : "stopped at the time limit, rest interpolated",
               Budget_Step);
   else if (Fast_Mode)
      fprintf (f, "DRAFT MODE: ACTIVE (+U%d) - lines/pixels interpolated, approximate image\n\n", Fast_Mode);
   else
      fprintf (f, "Draft mode: off (full calculation)\n\n");

   tests = Ray_Sphere_Tests + Ray_Plane_Tests + Ray_Triangle_Tests + Ray_Quadric_Tests
         + Ray_Blob_Tests + Ray_Box_Tests + Ray_Cone_Tests + Ray_Disc_Tests
         + Ray_Poly_Tests + Ray_Bicubic_Tests + Ray_Ht_Field_Tests + Ray_Ht_Field_Box_Tests;

   { extern int BoxFast_Groups (); int g = BoxFast_Groups ();
     if (g) fprintf (f, "Automatic groups: %d\n\n", g); }
   fprintf (f, "[68030]  CPU 680%02ld\n", log_cpu);
   fprintf (f, "   Always runs: scene parsing, shading, textures, antialiasing,\n");
   fprintf (f, "   program flow, file output, display.\n");
   fprintf (f, "   Shape tests done in software on the CPU/FPU: %ld\n", tests);
   fprintf (f, "   Bounding tests: %ld   Clip tests: %ld\n\n", Bounding_Region_Tests, Clipping_Region_Tests);

   fprintf (f, "[FPU]    %s\n", hard);
#if defined(__HAVE_68881__) || defined(__mc68881__)
   fprintf (f, "   This program: FPU build (double maths in 68882 hardware).\n");
#else
   fprintf (f, "   This program: soft-float build (maths emulated by the 68030).\n");
#endif
   fprintf (f, "   Double-precision work: %ld ray/shape intersection tests,\n", tests);
   fprintf (f, "   %ld shadow rays, %ld reflected, %ld refracted,\n",
            Shadow_Ray_Tests, Reflected_Rays_Traced, Refracted_Rays_Traced);
   fprintf (f, "   %ld Noise + %ld DNoise calls.\n\n", Calls_To_Noise, Calls_To_DNoise);

#ifdef DSPVIS
   DspVis_Counts (&p, &s, &n);
   fprintf (f, "[DSP 56001]  broad phase (which objects a ray can touch)\n");
   if (p + s == 0)
      fprintf (f, "   Not used (scene too small, no DSP, or POVDSP=0).\n");
   else
      {
      obj = (long) (DspVis_Skipped + DspVis_Tested);
      nodsp = obj;
      fprintf (f, "   Rays classified by the DSP: %lu primary + %lu secondary\n", p, s);
      fprintf (f, "   Rays without DSP mask (camera/ray outside the cube): %lu\n", n);
      fprintf (f, "   Object tests avoided: %lu of %ld (%ld%%)\n", DspVis_Skipped, nodsp,
               nodsp ? (long) (DspVis_Skipped * 100UL / (unsigned long) nodsp) : 0L);
      fprintf (f, "   Object tests still done by the 68030/FPU: %lu\n", DspVis_Tested);
      }
#else
   fprintf (f, "[DSP 56001]  not compiled in this version.\n");
#endif
   fclose (f);
   }
