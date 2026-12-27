/****************************************************************************
*                dspvis.c
*
*  POV-Ray 2.2 / Atari Falcon 030 : ray broad phase on the DSP 56001.
*
*  The DSP (PVIS.S56) tells, for ANY ray (primary, antialiasing, shadow,
*  reflected, refracted), which spheres and planes it may hit.  Trace() and
*  the shadow loop then skip the exact (double, FPU) intersection test of
*  every other object.  Shading, CSG, the other shapes are untouched, and the
*  picture is identical to the one without the DSP.
*
*  Safety rule: an object is skipped only if the DSP says "no hit" and the
*  test is conservative.  Anything the DSP cannot handle (other shapes,
*  transformed spheres, more than 16 spheres / 8 planes, bounding slabs
*  active, a ray starting outside the normalised cube) is simply tested.
*
*  Coordinates sent to the DSP are normalised: p' = (p - Centre) / S, with S
*  chosen so that the camera and every sphere lie in |p'| <= 0.15.
*
*  Build with -DDSPVIS.  PC test builds: -DDSPVIS_SIM (C model of the DSP
*  arithmetic) or -DDSPVIS_HATARI (the real DSP code, run by the DSP core of
*  the Hatari emulator).   POVDSP=0 disables the DSP at run time,
*  POVDSP=1 keeps it for primary rays only.
*
*  Error budget (24 bit fractions, 1 LSB = 2^-23 = 1.2e-7): every dot product
*  is wrong by < 7e-7, so the sphere pad 4e-6 and the plane tolerances
*  (8e-6 on 2s, 4e-6 on n.d) are safe.
*****************************************************************************/

#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "frame.h"
#include "povproto.h"
#include "vector.h"
#include "dspvis.h"

#if !defined(DSPVIS_SIM) && !defined(DSPVIS_HATARI)
#include <mint/osbind.h>
#include <mint/falcon.h>   /* Dsp_Lock, Dsp_ExecProg, Dsp_Unlock */
#endif
#include "pvis.h"

extern FRAME Frame;
extern METHODS Sphere_Methods, Plane_Methods;
extern int Use_Slabs;
extern RAY *CM_Ray;
extern int First_Column, Last_Column;

#define MAX_SPH      16
#define MAX_PLN       8
#define MIN_OBJECTS   7             /* below this the FPU alone is as fast  */
#define MIN_SECOND    7             /* objects needed for secondary rays    */
#define SPH_PAD       4.0e-6        /* added to k (see error budget)        */
#define HALF_CUBE     0.15          /* |p'| <= this for every point we use  */
#define ORG_LIMIT     0.26          /* ray origins beyond this: no mask     */
#define PLN_BASE      64            /* plane entries in the X/Y tables      */
#define ALL_BITS      0xFFFFFFUL

int           DspVis_Active = 0;
int           DspVis_Valid  = 0;
int           DspVis_Secondary = 0;
unsigned long DspVis_Cur    = 0;
unsigned long *DspVis_Masks = NULL;
unsigned long *DspVis_Bit   = NULL;
unsigned long DspVis_Skipped = 0, DspVis_Tested = 0;

static long  *Words = NULL;         /* 6 words per ray of the current line  */
static int    Dsp_Locked = 0;
static unsigned long Rays_Done = 0, Rays_Second = 0, Rays_NoMask = 0;
static DBL    Cc[3], Scale = 1.0;   /* normalisation: p' = (p - Cc) / Scale */

/* DSP tables, 24 bit two's complement values stored in a long ------------ */
static long X_Mem[88], Y_Mem[88];

/* ----------------------------------------------------------------------- */

static long Q24 (v)
   DBL v;
   {
   DBL t = floor (v * 8388608.0 + 0.5);
   if (t >  8388607.0) t =  8388607.0;
   if (t < -8388608.0) t = -8388608.0;
   return (long) t;
   }

static long Sext24 (w)
   long w;
   {
   w &= 0xFFFFFFL;
   if (w & 0x800000L) w -= 0x1000000L;
   return w;
   }

/* ======================================================================= */
/*  DSP access : hardware or simulation                                    */
/* ======================================================================= */

#ifdef DSPVIS_SIM

/* Same arithmetic as PVIS.S56, step by step. */
static long Rnd24 (acc)              /* macr : round to 24 bit, convergent */
   long long acc;
   {
   long q = (long) ((acc + (1LL << 23)) >> 24);
   if ((acc & 0xFFFFFFLL) == 0x800000LL) q &= ~1L;
   return q;
   }

static long Sat24 (q)
   long q;
   {
   if (q >  8388607L) return  8388607L;
   if (q < -8388608L) return -8388608L;
   return q;
   }

static unsigned long Sim_Ray (w)
   const long *w;                    /* ox oy oz dx dy dz */
   {
   long O[3], d[3], TO[3], o2, od, b, nd, i;
   long long acc, K, s2;
   unsigned long mask = 0;

   for (i = 0; i < 3; i++) { O[i] = Sext24 (w[i]); d[i] = Sext24 (w[3+i]); }
   acc = 2LL * ((long long) O[0]*O[0] + (long long) O[1]*O[1] + (long long) O[2]*O[2]);
   o2 = Sext24 (Rnd24 (acc));
   for (i = 0; i < 3; i++) TO[i] = Sext24 (2 * O[i]);
   acc = 2LL * ((long long) O[0]*d[0] + (long long) O[1]*d[1] + (long long) O[2]*d[2]);
   od = Sext24 (Rnd24 (acc));
   for (i = 0; i < MAX_SPH; i++)
      {
      const long *C = &X_Mem[4*i];
      acc = 2LL * ((long long) C[0]*d[0] + (long long) C[1]*d[1] + (long long) C[2]*d[2])
            - (1LL << 24) * od;
      b = Sext24 (Rnd24 (acc));
      K = ((long long) Sext24 (X_Mem[4*i+3]) << 24) | (long long) (Y_Mem[4*i+3] & 0xFFFFFFL);
      acc = K + 2LL * ((long long) C[0]*TO[0] + (long long) C[1]*TO[1] + (long long) C[2]*TO[2])
            - (1LL << 24) * o2;
      if (acc >= 0) { mask |= (unsigned long) Y_Mem[4*i] & ALL_BITS; continue; }
      if (b < 0) continue;
      acc += 2LL * b * b;
      if (acc >= 0) mask |= (unsigned long) Y_Mem[4*i] & ALL_BITS;
      }
   for (i = 0; i < MAX_PLN; i++)
      {
      const long *n = &X_Mem[PLN_BASE+3*i];
      acc = 2LL * ((long long) n[0]*d[0] + (long long) n[1]*d[1] + (long long) n[2]*d[2]);
      nd = Sat24 (Rnd24 (acc));
      s2 = 2LL * ((long long) n[0]*TO[0] + (long long) n[1]*TO[1] + (long long) n[2]*TO[2])
           - (1LL << 24) * Sext24 (Y_Mem[PLN_BASE+8+i]);
      if (s2 > (67LL << 24))
         { if (nd > 34) continue; }
      else if (s2 < -(67LL << 24))
         { if (nd < -34) continue; }
      mask |= (unsigned long) Y_Mem[PLN_BASE+i] & ALL_BITS;
      }
   return mask & ALL_BITS;
   }

static int Dsp_Start () { return 1; }
static void Dsp_Stop () { }
static void Dsp_Upload () { }       /* the tables are read directly */

static void Dsp_Masks (n, w, masks)
   int n;
   const long *w;
   unsigned long *masks;
   {
   int i;
   for (i = 0; i < n; i++)
      masks[i] = Sim_Ray (w + 6*i);
   }

#else   /* ------------------------- real hardware -------------------------- */

#ifdef DSPVIS_HATARI
/* PC test: the real DSP code runs in the DSP core of the Hatari emulator,
   driven through the same host port protocol (see hatari_dsp.c). */
extern int Hat_Boot (const uint32_t *code, long n);
extern void Hat_Put (long w);
extern unsigned long Hat_Get (void);
#define Put Hat_Put
#define Get Hat_Get

static int Dsp_Start ()
   {
   return Hat_Boot (pvis_code, (long) pvis_code_words);
   }

static void Dsp_Stop ()
   {
   }

#else   /* the Falcon itself */

#define DSP_SUPER 1   /* host port is supervisor-only: use Supexec */
#define HOST_ISR   (*(volatile unsigned char *) 0xFFFFA202UL)
#define HOST_DATA  (*(volatile unsigned long *) 0xFFFFA204UL)
#define ISR_RXDF   0x01             /* the DSP has written a word          */
#define ISR_TXDE   0x02             /* the DSP has taken the previous word */

static void Put (w)
   long w;
   {
   while (!(HOST_ISR & ISR_TXDE))
      ;
   HOST_DATA = (unsigned long) w & 0xFFFFFFUL;
   }

static unsigned long Get ()
   {
   while (!(HOST_ISR & ISR_RXDF))
      ;
   return HOST_DATA & 0xFFFFFFUL;
   }

static int Dsp_Start ()
   {
   if (Dsp_Lock () != 0)
      return 0;                     /* DSP already used by someone else    */
   /* Dsp_ExecBoot loads up to 512 DSP words (3 bytes each, high byte first)
      into P:0 and runs them: exactly what the DSP boot ROM does.          */
   {
   static unsigned char Packed[512 * 3];
   long i, n = (long) pvis_code_words;
   for (i = 0; i < n; i++)
      {
      Packed[3*i]   = (unsigned char) (pvis_code[i] >> 16);
      Packed[3*i+1] = (unsigned char) (pvis_code[i] >> 8);
      Packed[3*i+2] = (unsigned char)  pvis_code[i];
      }
   Dsp_ExecBoot ((char *) Packed, n, 0);
   }
   return 1;
   }

static void Dsp_Stop ()
   {
   Dsp_Unlock ();
   }

#endif

static void Upload_Body ()
   {
   int i;
   Put (0xFFFFFFL);
   for (i = 0; i < 88; i++) Put (X_Mem[i]);
   for (i = 0; i < 88; i++) Put (Y_Mem[i]);
   }

static void Masks_Body (n, w, masks)
   int n;
   const long *w;
   unsigned long *masks;
   {
   int i, j;
   Put ((long) n);
   for (i = 0; i < n; i++)
      {
      for (j = 0; j < 6; j++)
         Put (w[6*i+j]);
      masks[i] = Get ();
      }
   }

#ifdef DSP_SUPER
static int Sup_N;
static const long *Sup_W;
static unsigned long *Sup_Masks;
static long Sup_Upload (void) { Upload_Body (); return 0; }
static long Sup_Run (void) { Masks_Body (Sup_N, Sup_W, Sup_Masks); return 0; }
static void Dsp_Upload () { Supexec (Sup_Upload); }
static void Dsp_Masks (n, w, masks)
   int n; const long *w; unsigned long *masks;
   { Sup_N = n; Sup_W = w; Sup_Masks = masks; Supexec (Sup_Run); }
#else
static void Dsp_Upload () { Upload_Body (); }
static void Dsp_Masks (n, w, masks)
   int n; const long *w; unsigned long *masks;
   { Masks_Body (n, w, masks); }
#endif

#endif

/* ======================================================================= */
/*  Scene -> DSP tables                                                    */
/* ======================================================================= */

void DspVis_Init ()
   {
   OBJECT *Object;
   VECTOR cam, c;
   DBL lo[3], hi[3], ext, k, cq[3], dd, len, D;
   int n_obj = 0, n_sph = 0, n_pln = 0, i;
   long long K;
   char *env;
   SPHERE *Sph;
   PLANE *Pln;
   unsigned long bit;

   DspVis_Active = 0;
   DspVis_Secondary = 0;

   if ((env = getenv ("POVDSP")) != NULL && env[0] == '0')
      return;
   if (Use_Slabs || Frame.Camera == NULL)
      return;

   /* pass 1: count what the DSP can handle, bounding box of camera + spheres */
   cam = Frame.Camera->Location;
   lo[0] = hi[0] = cam.x;  lo[1] = hi[1] = cam.y;  lo[2] = hi[2] = cam.z;
   for (Object = Frame.Objects; Object != NULL; Object = Object->Sibling)
      {
      n_obj++;
      if (Object->Methods == &Sphere_Methods)
         {
         n_sph++;
         Sph = (SPHERE *) Object;
         c = Sph->Center;
         dd = Sph->Radius;
         if (c.x - dd < lo[0]) lo[0] = c.x - dd;
         if (c.x + dd > hi[0]) hi[0] = c.x + dd;
         if (c.y - dd < lo[1]) lo[1] = c.y - dd;
         if (c.y + dd > hi[1]) hi[1] = c.y + dd;
         if (c.z - dd < lo[2]) lo[2] = c.z - dd;
         if (c.z + dd > hi[2]) hi[2] = c.z + dd;
         }
      else if (Object->Methods == &Plane_Methods)
         n_pln++;
      }
   if (n_sph > MAX_SPH || n_pln > MAX_PLN || n_sph + n_pln < MIN_OBJECTS)
      return;
   ext = 0.0;
   for (i = 0; i < 3; i++)
      {
      Cc[i] = 0.5 * (lo[i] + hi[i]);
      if (0.5 * (hi[i] - lo[i]) > ext) ext = 0.5 * (hi[i] - lo[i]);
      }
   Scale = (ext < 1.0e-6) ? 1.0 : ext / HALF_CUBE * 1.001;

   DspVis_Bit = (unsigned long *) malloc (sizeof (unsigned long) * (n_obj + 1));
   DspVis_Masks = (unsigned long *) malloc (sizeof (unsigned long) * (Frame.Screen_Width + 2));
   Words = (long *) malloc (sizeof (long) * 6 * (Frame.Screen_Width + 2));
   if (DspVis_Bit == NULL || DspVis_Masks == NULL || Words == NULL)
      return;

   for (i = 0; i < 88; i++) X_Mem[i] = Y_Mem[i] = 0;

   /* pass 2: fill the tables */
   n_sph = n_pln = n_obj = 0;
   for (Object = Frame.Objects; Object != NULL; Object = Object->Sibling)
      {
      DspVis_Bit[n_obj] = 0;                     /* default: always test */
      if (Object->Methods == &Sphere_Methods)
         {
         Sph = (SPHERE *) Object;
         bit = 1UL << n_sph;
         X_Mem[4*n_sph]   = Q24 ((Sph->Center.x - Cc[0]) / Scale);
         X_Mem[4*n_sph+1] = Q24 ((Sph->Center.y - Cc[1]) / Scale);
         X_Mem[4*n_sph+2] = Q24 ((Sph->Center.z - Cc[2]) / Scale);
         for (i = 0; i < 3; i++) cq[i] = X_Mem[4*n_sph+i] / 8388608.0;
         k = Sph->Radius / Scale;
         k = k * k - (cq[0]*cq[0] + cq[1]*cq[1] + cq[2]*cq[2]) + SPH_PAD;
         K = (long long) floor (k * 140737488355328.0 + 0.5);   /* 2^47 */
         X_Mem[4*n_sph+3] = (long) (K >> 24);
         Y_Mem[4*n_sph+3] = (long) (K & 0xFFFFFFLL);
         Y_Mem[4*n_sph] = (long) bit;
         DspVis_Bit[n_obj] = bit;
         n_sph++;
         }
      else if (Object->Methods == &Plane_Methods)
         {
         Pln = (PLANE *) Object;
         bit = 1UL << (16 + n_pln);
         len = sqrt (Pln->Normal_Vector.x * Pln->Normal_Vector.x
                   + Pln->Normal_Vector.y * Pln->Normal_Vector.y
                   + Pln->Normal_Vector.z * Pln->Normal_Vector.z);
         if (len < 1.0e-12) len = 1.0;
         X_Mem[PLN_BASE + 3*n_pln]   = Q24 (Pln->Normal_Vector.x / len);
         X_Mem[PLN_BASE + 3*n_pln+1] = Q24 (Pln->Normal_Vector.y / len);
         X_Mem[PLN_BASE + 3*n_pln+2] = Q24 (Pln->Normal_Vector.z / len);
         /* n.p + Distance = 0  ->  n.p' + D' = 0,  D' = (n.Cc + Distance) / S */
         D = (Pln->Normal_Vector.x * Cc[0] + Pln->Normal_Vector.y * Cc[1]
            + Pln->Normal_Vector.z * Cc[2] + Pln->Distance) / (len * Scale);
         if (D >  0.49) D =  0.49;                /* the sign is what matters */
         if (D < -0.49) D = -0.49;
         Y_Mem[PLN_BASE + n_pln]     = (long) bit;
         Y_Mem[PLN_BASE + 8 + n_pln] = Q24 (-2.0 * D);
         DspVis_Bit[n_obj] = bit;
         n_pln++;
         }
      n_obj++;
      }

   if (!Dsp_Start ())
      {
      fprintf (stderr, "DSP not available: broad phase disabled.\n");
      return;
      }
   Dsp_Locked = 1;
   Dsp_Upload ();
   DspVis_Active = 1;
   DspVis_Secondary = (n_sph + n_pln >= MIN_SECOND);
#ifdef DSP_PRIMARY_ONLY
   DspVis_Secondary = 0;
#endif
   if ((env = getenv ("POVDSP")) != NULL && env[0] == '1')
      DspVis_Secondary = 0;                     /* primary rays only */
   fprintf (stderr, "DSP broad phase: %d spheres, %d planes%s.\n", n_sph, n_pln,
            DspVis_Secondary ? ", all rays" : ", primary rays");
   }

/* ======================================================================= */
/*  Rays -> DSP words                                                      */
/* ======================================================================= */

/* 6 words (origin, direction) of a ray, 0 if the origin is outside the cube */
static int Ray_Words (org, dir, w)
   const VECTOR *org, *dir;
   long *w;
   {
   DBL ox, oy, oz, len2, f;

   ox = (org->x - Cc[0]) / Scale;
   oy = (org->y - Cc[1]) / Scale;
   oz = (org->z - Cc[2]) / Scale;
   if (ox > ORG_LIMIT || ox < -ORG_LIMIT || oy > ORG_LIMIT || oy < -ORG_LIMIT
       || oz > ORG_LIMIT || oz < -ORG_LIMIT)
      return 0;
   len2 = dir->x * dir->x + dir->y * dir->y + dir->z * dir->z;
   if (len2 < 1.0e-20)
      return 0;
   f = 1.0;
   if (len2 > 1.0000002 || len2 < 0.9999998)
      f = 1.0 / sqrt (len2);
   w[0] = Q24 (ox);  w[1] = Q24 (oy);  w[2] = Q24 (oz);
   w[3] = Q24 (dir->x * f);  w[4] = Q24 (dir->y * f);  w[5] = Q24 (dir->z * f);
   return 1;
   }

/* One line of primary rays (all start at the camera) */
void DspVis_Line (y)
   int y;
   {
   int x, n, ok;
   long *p;
   unsigned long *m;

   if (!DspVis_Active)
      return;
   n = Last_Column - First_Column;
   if (n <= 0)
      return;
   ok = 1;
   p = Words;
   for (x = First_Column; x < Last_Column; x++)
      {
      Create_Ray (CM_Ray, Frame.Screen_Width, Frame.Screen_Height, (DBL) x, (DBL) y);
      if (!Ray_Words (&Frame.Camera->Location, &CM_Ray->Direction, p))
         { ok = 0; break; }
      p += 6;
      }
   m = DspVis_Masks + First_Column;
   if (!ok)                                      /* camera outside the cube */
      {
      for (x = 0; x < n; x++) m[x] = ALL_BITS;
      return;
      }
   Dsp_Masks (n, Words, m);
   Rays_Done += (unsigned long) n;
   }

/* Mask of any ray (antialiasing, shadow, reflected, refracted).  Returns 0
   when no mask is available: the caller then tests every object. */
int DspVis_RayMask (Ray, mask)
   RAY *Ray;
   unsigned long *mask;
   {
   long w[6];

   if (!DspVis_Active || !DspVis_Secondary)
      return 0;
   if (!Ray_Words (&Ray->Initial, &Ray->Direction, w))
      {
      Rays_NoMask++;
      return 0;
      }
   Dsp_Masks (1, w, mask);
   Rays_Second++;
   return 1;
   }

void DspVis_Counts (p, s, n)
   unsigned long *p, *s, *n;
   {
   *p = Rays_Done; *s = Rays_Second; *n = Rays_NoMask;
   }

void DspVis_Close ()
   {
   if (Dsp_Locked)
      {
      Dsp_Stop ();
      Dsp_Locked = 0;
      if (Rays_Done)
         fprintf (stderr, "DSP broad phase: %lu primary + %lu other rays (%lu without mask), %lu object tests skipped, %lu done.\n",
                  Rays_Done, Rays_Second, Rays_NoMask, DspVis_Skipped, DspVis_Tested);
      }
   DspVis_Active = 0;
   DspVis_Valid = 0;
   }
