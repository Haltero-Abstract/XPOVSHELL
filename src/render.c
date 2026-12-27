/* MODIFIED AND UNOFFICIAL VERSION of this POV-Ray 2.2 file, for the Atari
   Falcon 030, by Haltero / Abstract, 2026.  Not supported by the POV-Ray
   Team.  See ATARI.DOC for the changes and POVLEGAL.DOC for the rules. */

/****************************************************************************
*                   render.c
*
*  This module implements the main raytracing loop.
*
* 08/07/92 lsk    Changed the normal antialiasing function to use a loop 
*                 where the number of rays per pixel when antialiasing can 
*                 be sepcified.
*
*  from Persistence of Vision Raytracer
*  Copyright 1993 Persistence of Vision Team
*---------------------------------------------------------------------------
*  NOTICE: This source code file is provided so that users may experiment
*  with enhancements to POV-Ray and to port the software to platforms other
*  than those supported by the POV-Ray Team.  There are strict rules under
*  which you are permitted to use this file.  The rules are in the file
*  named POVLEGAL.DOC which should be distributed with this file. If
*  POVLEGAL.DOC is not available or for more info please contact the POV-Ray
*  Team Coordinator by leaving a message in CompuServe's Graphics Developer's
*  Forum.  The latest version of POV-Ray may be found there as well.
*
* This program is based on the popular DKB raytracer version 2.12.
* DKBTrace was originally written by David K. Buck.
* DKBTrace Ver 2.0-2.12 were written by David K. Buck & Aaron A. Collins.
*
******************************************************************************/

#include <time.h>
#include <string.h>
#include "frame.h"
#include "vector.h"
#ifdef DSPVIS
#include "dspvis.h"
#endif
#include "povproto.h"
#ifdef BOXFAST
#include "boxfast.h"
#endif

extern FILE_HANDLE *Output_File_Handle;
extern char Output_File_Name[FILE_NAME_LENGTH];
extern char Input_File_Name[FILE_NAME_LENGTH];
extern char Stat_File_Name[FILE_NAME_LENGTH];
extern char OutputFormat, Color_Bits, PaletteOption;
extern char VerboseFormat;
extern unsigned int Options;
extern int File_Buffer_Size;
extern int Use_Slabs;
volatile int Stop_Flag;
extern int First_Line, Last_Line;
extern int First_Column, Last_Column;
extern long Number_Of_Pixels, Number_Of_Rays, Number_Of_Pixels_Supersampled;
extern short *hashTable;
extern unsigned short crctab[256];
extern OBJECT *Root_Object;
extern long AntialiasDepth;
extern int Fast_Mode;
#define FAST_THR 0.08
static COLOUR *Fast_Hold = NULL, *Fast_Prev2 = NULL;
static void fast_trace_pixel PARAMS((int x, int y));
extern DBL JitterScale;

#define rand3d(a,b) crctab[(int)(hashTable[(int)(hashTable[(int)((a)&0xfff)]^(b))&0xfff])&0xff]

FRAME Frame;
RAY *CM_Ray;
int Trace_Level, SuperSampleCount;

DBL Max_Trace_Level = 5;
DBL maxclr;

static void check_stats PARAMS((int y));
static void do_anti_aliasing PARAMS((int x, int y, COLOUR *Colour));
static void output_line PARAMS((int y));

COLOUR *Previous_Line, *Current_Line;

char *Previous_Line_Antialiased_Flags, *Current_Line_Antialiased_Flags;
RAY Ray;

void Create_Ray (ray, width, height, x, y)
RAY *ray;
int width, height;
DBL x, y;
  {
  register DBL X_Scalar, Y_Scalar;
  VECTOR Temp_Vect_1, Temp_Vect_2;

#ifdef BOXFAST
  BoxFast_Pixel (ray, width, height, x, y);
#endif

  /* Convert the X Coordinate to be a DBL from 0.0 to 1.0 */
  X_Scalar = (x - (DBL) width / 2.0) / (DBL) width;

  /* Convert the Y Coordinate to be a DBL from 0.0 to 1.0 */
  Y_Scalar = (( (DBL)(Frame.Screen_Height - 1) - y) -
    (DBL) height / 2.0) / (DBL) height;

  VScale (Temp_Vect_1, Frame.Camera->Up, Y_Scalar);
  VScale (Temp_Vect_2, Frame.Camera->Right, X_Scalar);
  VAdd (ray->Direction, Temp_Vect_1, Temp_Vect_2);
  VAdd (ray->Direction, ray->Direction, Frame.Camera->Direction);
  VNormalize (ray->Direction, ray->Direction);
  Initialize_Ray_Containers (ray);
  ray->Quadric_Constants_Cached = FALSE;
  }

void Read_Rendered_Part()
  {
  int rc, x, line_number;
  unsigned char Red, Green, Blue;
  DBL grey;

  maxclr = (DBL)(1 << Color_Bits) - 1.0;
  while ((rc = Read_Line(Output_File_Handle, Previous_Line, &line_number)) == 1) 
    {
    if (Options & DISPLAY)
      for (x = 0 ; x < Frame.Screen_Width ; x++) 
      {
      if (PaletteOption == GREY) 
        {
        grey = Previous_Line[x].Red * 0.287 +
        Previous_Line[x].Green * 0.589 +
        Previous_Line[x].Blue * 0.114;
        Red = Green = Blue = (unsigned char)(grey * maxclr);
        }
      else 
        {
        Red = (unsigned char) (Previous_Line[x].Red * maxclr);
        Green = (unsigned char) (Previous_Line[x].Green * maxclr);
        Blue = (unsigned char) (Previous_Line[x].Blue * maxclr);
        }
      display_plot (x, line_number, Red, Green, Blue);
      COOPERATE     /* Moved inside loop JLN 12/91 */
        }
      }

    First_Line = line_number+1;

  if (rc == 0) 
    {
    Close_File(Output_File_Handle);
    if (Open_File (Output_File_Handle, Output_File_Name,
      &Frame.Screen_Width, &Frame.Screen_Height, File_Buffer_Size,
      APPEND_MODE) != 1) 
      {
      fprintf (stderr, "Error opening output file\n");
      fflush(stdout);
      close_all();
      exit(1);
      }
    return;
    }

  fprintf (stderr, "Error reading aborted data file\n");
  }

void Start_Tracing ()
  {
  COLOUR Colour;
  register int x, y;
  unsigned char Red, Green, Blue;
  DBL grey;

#ifdef DSPVIS
  DspVis_Init();
#endif

  for (y = (Options & ANTIALIAS)?First_Line-1:First_Line; y<Last_Line; y++) 
    {

    check_stats(y);

#ifdef DSPVIS
    DspVis_Line(y);
#endif

    if (Fast_Mode && !(Options & ANTIALIAS))
      {
      int odd = ((y - First_Line) & 1) && Fast_Mode == 2 && y > First_Line;
      int w = Frame.Screen_Width;

      if (Fast_Hold == NULL)
        {
        Fast_Hold = (COLOUR *) malloc (sizeof (COLOUR) * (w + 1));
        Fast_Prev2 = (COLOUR *) malloc (sizeof (COLOUR) * (w + 1));
        for (x = 0; x <= w; x++)
          Fast_Hold[x] = Fast_Prev2[x] = Previous_Line[x];
        }
      memcpy (Fast_Prev2, Fast_Hold, sizeof (COLOUR) * (w + 1));
      memcpy (Fast_Hold, Previous_Line, sizeof (COLOUR) * (w + 1));

      if (odd)
        {
        /* copy the line above unless an edge is nearby */
        for (x = First_Column; x < Last_Column; x++)
          {
          COLOUR *P1 = Previous_Line, *P2 = Fast_Prev2;
          if (Colour_Distance (&P1[x], &P2[x]) > FAST_THR ||
              (x > First_Column && Colour_Distance (&P1[x], &P1[x-1]) > FAST_THR) ||
              (x + 1 < Last_Column && Colour_Distance (&P1[x], &P1[x+1]) > FAST_THR))
            fast_trace_pixel (x, y);
          else
            Current_Line[x] = P1[x];
          }
        }
      else
        {
        for (x = First_Column; x < Last_Column; x += 2)
          fast_trace_pixel (x, y);
        for (x = First_Column + 1; x < Last_Column; x += 2)
          {
          if (x + 1 < Last_Column &&
              Colour_Distance (&Current_Line[x-1], &Current_Line[x+1]) <= FAST_THR)
            {
            Current_Line[x].Red = 0.5 * (Current_Line[x-1].Red + Current_Line[x+1].Red);
            Current_Line[x].Green = 0.5 * (Current_Line[x-1].Green + Current_Line[x+1].Green);
            Current_Line[x].Blue = 0.5 * (Current_Line[x-1].Blue + Current_Line[x+1].Blue);
            Current_Line[x].Filter = 0.5 * (Current_Line[x-1].Filter + Current_Line[x+1].Filter);
            }
          else
            fast_trace_pixel (x, y);
          }
        }

      for (x = First_Column; x < Last_Column; x++)
        {
        Colour = Current_Line[x];
        if (y != First_Line-1)
          {
          if (PaletteOption == GREY)
            {
            grey = Colour.Red * 0.287 + Colour.Green * 0.589 + Colour.Blue * 0.114;
            Red = Green = Blue = (unsigned char)(grey * maxclr);
            }
          else
            {
            Red = (unsigned char) (Colour.Red * maxclr);
            Green = (unsigned char) (Colour.Green * maxclr);
            Blue = (unsigned char) (Colour.Blue * maxclr);
            }
          if (Options & DISPLAY)
            display_plot (x, y, Red, Green, Blue);
          }
        }
      output_line(y);
      continue;
      }

    for (x = First_Column ; x < Last_Column ; x++) 
      {

      Check_User_Abort(1);
      
      Number_Of_Pixels++;

      Create_Ray (CM_Ray, Frame.Screen_Width, Frame.Screen_Height, (DBL) x, (DBL) y);
      Trace_Level = 0;
#ifdef DSPVIS
      if (DspVis_Active)
        {
        DspVis_Cur = DspVis_Masks[x];
        DspVis_Valid = TRUE;
        }
#endif
      Trace (&Ray, &Colour);
#ifdef DSPVIS
      DspVis_Valid = FALSE;
#endif
      Clip_Colour (&Colour, &Colour);

      Current_Line[x] = Colour;

      if (Options & ANTIALIAS)      
        do_anti_aliasing(x, y, &Colour); 

      if (y != First_Line-1) 
        {

        if (PaletteOption == GREY) 
          {
          grey = Colour.Red * 0.287 +
          Colour.Green * 0.589 +
          Colour.Blue * 0.114;
          Red = Green = Blue = (unsigned char)(grey * maxclr);
          }
        else 
          {
          Red = (unsigned char) (Colour.Red * maxclr);
          Green = (unsigned char) (Colour.Green * maxclr);
          Blue = (unsigned char) (Colour.Blue * maxclr);
          }
        if (Options & DISPLAY)
          display_plot (x, y, Red, Green, Blue);
        }
      }
    output_line(y);
    }

  if (Options & DISKWRITE) 
    {
    if (Last_Line != First_Line)
    Write_Line (Output_File_Handle, Previous_Line, Last_Line - 1);
    }
  }


/* ------------------------------------------------------------------ */
/*  Budget mode (+G<seconds>[L]): progressive rendering in a limited    */
/*  time.  Samples are traced on grids of step 8, 4, 2, 1 (shadows kept,*/
/*  full lighting); when the time is up the image is completed from the*/
/*  samples already traced.  'L' also drops reflection/transparency.    */
/* ------------------------------------------------------------------ */
int Budget_Secs = 0, Budget_Lite = 0, Budget_Step = 0, Budget_Done = 0;
extern DBL Max_Trace_Level;

extern long Atari_Ticks PARAMS((void));
static int budget_up (t0)
long t0;
  {
  return (Atari_Ticks () - t0) >= (long) Budget_Secs * 200L;
  }

void Budget_Tracing ()
  {
  int w = Frame.Screen_Width, h = Frame.Screen_Height;
  int x, y, s, k, out_of_time = 0;
  float *img;
  unsigned char *stp;
  long n = (long) w * (long) h;
  long t0;
  unsigned char Red, Green, Blue;
  COLOUR Colour;
  static const int steps[4] = { 8, 4, 2, 1 };

  img = (float *) malloc (sizeof (float) * 3L * n);
  stp = (unsigned char *) malloc (n);
  if (img == NULL || stp == NULL)
    {
    fprintf (stderr, "Not enough memory for the budget mode.\n");
    return;
    }
  memset (stp, 255, n);
  memset (img, 0, sizeof (float) * 3L * n);
  if (Budget_Lite) Max_Trace_Level = 0;
  t0 = Atari_Ticks ();

  for (k = 0; k < 4 && !out_of_time; k++)
    {
    s = steps[k];
    for (y = 0; y < h && !out_of_time; y += s)
      {
      for (x = 0; x < w; x += s)
        {
        long p = (long) y * w + x;
        if (k > 0 && (x % (s * 2)) == 0 && (y % (s * 2)) == 0)
          continue;                         /* already traced in the previous pass */
        Check_User_Abort (1);
        if (Stop_Flag) { out_of_time = 1; break; }
        if (k > 0 && (x & 7) == 0 && budget_up (t0)) { out_of_time = 1; break; }
        Number_Of_Pixels++;
        Create_Ray (CM_Ray, w, h, (DBL) x, (DBL) y);
        Trace_Level = 0;
        Trace (&Ray, &Colour);
        Clip_Colour (&Colour, &Colour);
        img[3L * p] = (float) Colour.Red;
        img[3L * p + 1] = (float) Colour.Green;
        img[3L * p + 2] = (float) Colour.Blue;
        stp[p] = (unsigned char) s;
        if (Options & DISPLAY)             /* show the block right away */
          {
          int bx, by;
          Red = (unsigned char) (Colour.Red * maxclr);
          Green = (unsigned char) (Colour.Green * maxclr);
          Blue = (unsigned char) (Colour.Blue * maxclr);
          for (by = 0; by < s && y + by < h; by++)
            for (bx = 0; bx < s && x + bx < w; bx++)
              display_plot (x + bx, y + by, Red, Green, Blue);
          }
        }
      }
    if (!out_of_time) Budget_Done = 1;
    Budget_Step = s;
    if (out_of_time) break;
    }
  Budget_Done = !out_of_time;

  /* build the lines (nearest traced sample) and write the file */
  for (y = 0; y < h; y++)
    {
    for (x = 0; x < w; x++)
      {
      long p = 0;
      int j;
      for (j = 3; j >= 0; j--)
        {
        int t = steps[j];
        long q = (long) (y - y % t) * w + (x - x % t);
        if (stp[q] != 255) { p = q; break; }
        }
      Current_Line[x].Red = img[3L * p];
      Current_Line[x].Green = img[3L * p + 1];
      Current_Line[x].Blue = img[3L * p + 2];
      Current_Line[x].Filter = 0.0;
      if ((Options & DISPLAY) && stp[p] != 1)   /* complete the on-screen image */
        display_plot (x, y, (unsigned char) (Current_Line[x].Red * maxclr),
                      (unsigned char) (Current_Line[x].Green * maxclr),
                      (unsigned char) (Current_Line[x].Blue * maxclr));
      }
    if (Options & DISKWRITE)
      Write_Line (Output_File_Handle, Current_Line, y);
    }
  free (img);
  free (stp);
  }


/* ------------------------------------------------------------------ */
/*  Interactive preview (+N<step>): coarse ray tracing with shadows,    */
/*  camera moved with the keyboard, refined when nothing is pressed.    */
/* ------------------------------------------------------------------ */
int Realtime_Step = 0, RT_NoShadows = 0;
extern long Atari_KeyPoll PARAMS((void));
extern long Atari_KeyWait PARAMS((void));

static void rt_unit (v, o)
VECTOR *v, *o;
  {
  DBL l = sqrt (v->x * v->x + v->y * v->y + v->z * v->z);
  if (l < 1e-12) { o->x = 0.0; o->y = 1.0; o->z = 0.0; return; }
  o->x = v->x / l; o->y = v->y / l; o->z = v->z / l;
  }

static void rt_rot (v, k, a)
VECTOR *v, *k;
DBL a;
  {
  DBL c = cos (a), s = sin (a), d;
  VECTOR cr, o;
  cr.x = k->y * v->z - k->z * v->y;
  cr.y = k->z * v->x - k->x * v->z;
  cr.z = k->x * v->y - k->y * v->x;
  d = k->x * v->x + k->y * v->y + k->z * v->z;
  o.x = v->x * c + cr.x * s + k->x * d * (1.0 - c);
  o.y = v->y * c + cr.y * s + k->y * d * (1.0 - c);
  o.z = v->z * c + cr.z * s + k->z * d * (1.0 - c);
  *v = o;
  }

static void rt_save_camera ()
  {
  CAMERA *c = Frame.Camera;
  FILE *f = fopen ("POVCAM.INC", "w");
  if (f == NULL) return;
  fprintf (f, "camera {\n  location <%.5f, %.5f, %.5f>\n  direction <%.5f, %.5f, %.5f>\n",
           c->Location.x, c->Location.y, c->Location.z, c->Direction.x, c->Direction.y, c->Direction.z);
  fprintf (f, "  up <%.5f, %.5f, %.5f>\n  right <%.5f, %.5f, %.5f>\n}\n",
           c->Up.x, c->Up.y, c->Up.z, c->Right.x, c->Right.y, c->Right.z);
  fclose (f);
  }

void Realtime_Loop ()
  {
  int w = Frame.Screen_Width, h = Frame.Screen_Height;
  int x, y, s, level = 0, nlev, maxlev, base, dirty = 1, quit = 0, i;
  long n = (long) w * (long) h, key = 0;
  float *img;
  unsigned char *stp;
  CAMERA *cam = Frame.Camera, orig;
  VECTOR sky, up_u, right_u, dir_u;
  DBL speed, saved_trace = Max_Trace_Level, ang = 0.087266, len_d, len_u, len_r;
  COLOUR Colour;
  unsigned char Red, Green, Blue;

  img = (float *) malloc (sizeof (float) * 3L * n);
  stp = (unsigned char *) malloc (n);
  if (img == NULL || stp == NULL) { fprintf (stderr, "Not enough memory.\n"); return; }
  memset (img, 0, sizeof (float) * 3L * n);
  orig = *cam;
  len_d = sqrt (cam->Direction.x * cam->Direction.x + cam->Direction.y * cam->Direction.y + cam->Direction.z * cam->Direction.z);
  len_u = sqrt (cam->Up.x * cam->Up.x + cam->Up.y * cam->Up.y + cam->Up.z * cam->Up.z);
  len_r = sqrt (cam->Right.x * cam->Right.x + cam->Right.y * cam->Right.y + cam->Right.z * cam->Right.z);
  speed = sqrt (cam->Location.x * cam->Location.x + cam->Location.y * cam->Location.y + cam->Location.z * cam->Location.z) * 0.06;
  if (speed < 0.1) speed = 0.1;
  base = Realtime_Step;
  if (base < 2) base = 2;
  if (base > 16) base = 16;
  Max_Trace_Level = 0;                         /* no reflection / transparency by default */
  RT_NoShadows = 0;
  for (nlev = 0, s = base; s >= 1; s /= 2) nlev++;
  maxlev = nlev;
  nlev = nlev > 3 ? 3 : nlev;

  while (!quit)
    {
    int steps_l, redo;
    if (dirty)
      {
      memset (stp, 255, n);
      level = 0; dirty = 0;
      Ray.Initial = cam->Location;
      }
    if (level < nlev)
      {
      s = base >> level;
      for (y = 0; y < h && key == 0; y += s)
        {
        for (x = 0; x < w; x += s)
          {
          long p = (long) y * w + x;
          int bx, by;
          if (stp[p] != 255) continue;
          Number_Of_Pixels++;
          Create_Ray (CM_Ray, w, h, (DBL) x, (DBL) y);
          Trace_Level = 0;
          Trace (&Ray, &Colour);
          Clip_Colour (&Colour, &Colour);
          img[3L * p] = (float) Colour.Red;
          img[3L * p + 1] = (float) Colour.Green;
          img[3L * p + 2] = (float) Colour.Blue;
          stp[p] = (unsigned char) s;
          Red = (unsigned char) (Colour.Red * maxclr);
          Green = (unsigned char) (Colour.Green * maxclr);
          Blue = (unsigned char) (Colour.Blue * maxclr);
          for (by = 0; by < s && y + by < h; by++)
            for (bx = 0; bx < s && x + bx < w; bx++)
              display_plot (x + bx, y + by, Red, Green, Blue);
          }
        key = Atari_KeyPoll ();            /* a key interrupts the refinement */
        }
      if (key == 0) level++;
      }
    else
      key = Atari_KeyWait ();

    if (key != 0)
      {
      int ch = (int) (key & 0xFFL), sc = (int) ((key >> 16) & 0xFFL);
      DBL mv = 0.0, st = 0.0, ri = 0.0, yaw = 0.0, pit = 0.0;
      key = 0;
      if (ch >= 'A' && ch <= 'Z') ch += 32;
      rt_unit (&cam->Sky, &sky);
      if (cam->Sky.x == 0.0 && cam->Sky.y == 0.0 && cam->Sky.z == 0.0) { sky.x = 0.0; sky.y = 1.0; sky.z = 0.0; }
      if (sc == 0x48) mv = speed;
      else if (sc == 0x50) mv = -speed;
      else if (sc == 0x4B) yaw = -ang;
      else if (sc == 0x4D) yaw = ang;
      else if (ch == 'w') pit = -ang;
      else if (ch == 's') pit = ang;
      else if (ch == 'a') st = -speed;
      else if (ch == 'd') st = speed;
      else if (ch == 'r') ri = speed;
      else if (ch == 'f') ri = -speed;
      else if (ch == '+' || ch == '=') speed *= 2.0;
      else if (ch == '-') speed *= 0.5;
      else if (ch == 'o') { *cam = orig; dirty = 1; }
      else if (ch == 't') { RT_NoShadows = !RT_NoShadows; dirty = 1; }
      else if (ch == 'y') { Max_Trace_Level = (Max_Trace_Level == 0.0) ? saved_trace : 0.0; if (Max_Trace_Level == 0.0 && saved_trace == 0.0) Max_Trace_Level = 5; dirty = 1; }
      else if (ch == 'c') rt_save_camera ();
      else if (ch == ' ') nlev = maxlev;
      else if (ch >= '1' && ch <= '4') { base = 16 >> (ch - '1'); for (nlev = 0, s = base; s >= 1; s /= 2) nlev++; maxlev = nlev; nlev = nlev > 3 ? 3 : nlev; dirty = 1; }
      else if (ch == 27 || ch == 'q') quit = 1;

      if (yaw != 0.0)
        {
        rt_rot (&cam->Direction, &sky, yaw); rt_rot (&cam->Right, &sky, yaw); rt_rot (&cam->Up, &sky, yaw);
        dirty = 1;
        }
      if (pit != 0.0)
        {
        rt_unit (&cam->Right, &right_u);
        rt_rot (&cam->Direction, &right_u, pit); rt_rot (&cam->Up, &right_u, pit);
        dirty = 1;
        }
      if (mv != 0.0) { rt_unit (&cam->Direction, &dir_u); cam->Location.x += dir_u.x * mv; cam->Location.y += dir_u.y * mv; cam->Location.z += dir_u.z * mv; dirty = 1; }
      if (st != 0.0) { rt_unit (&cam->Right, &right_u); cam->Location.x += right_u.x * st; cam->Location.y += right_u.y * st; cam->Location.z += right_u.z * st; dirty = 1; }
      if (ri != 0.0) { cam->Location.x += sky.x * ri; cam->Location.y += sky.y * ri; cam->Location.z += sky.z * ri; dirty = 1; }
      if (dirty)
        {
        nlev = nlev > 3 ? 3 : nlev;
        rt_unit (&cam->Direction, &dir_u); cam->Direction.x = dir_u.x * len_d; cam->Direction.y = dir_u.y * len_d; cam->Direction.z = dir_u.z * len_d;
        rt_unit (&cam->Up, &up_u); cam->Up.x = up_u.x * len_u; cam->Up.y = up_u.y * len_u; cam->Up.z = up_u.z * len_u;
        rt_unit (&cam->Right, &right_u); cam->Right.x = right_u.x * len_r; cam->Right.y = right_u.y * len_r; cam->Right.z = right_u.z * len_r;
        }
      }
    }
  Max_Trace_Level = saved_trace;
  free (img);
  free (stp);
  }

static void fast_trace_pixel (x, y)
int x, y;
  {
  COLOUR Colour;

  Check_User_Abort(1);
  Number_Of_Pixels++;
  Create_Ray (CM_Ray, Frame.Screen_Width, Frame.Screen_Height, (DBL) x, (DBL) y);
  Trace_Level = 0;
#ifdef DSPVIS
  if (DspVis_Active)
    {
    DspVis_Cur = DspVis_Masks[x];
    DspVis_Valid = TRUE;
    }
#endif
  Trace (&Ray, &Colour);
#ifdef DSPVIS
  DspVis_Valid = FALSE;
#endif
  Clip_Colour (&Colour, &Colour);
  Current_Line[x] = Colour;
  }

static void check_stats(y)
register int y;
  {
  FILE *stat_file;

  /* New verbose options CdW */
  if (Options & VERBOSE && VerboseFormat=='0')
    {
    printf ("POV-Ray rendering %s to %s",Input_File_Name,Output_File_Name);
    if((First_Line != 0) || (Last_Line != Frame.Screen_Height))
      printf(" from %4d to %4d:\n",First_Line+1, Last_Line);
    else
      printf (":\n");
    printf ("Res %4d X %4d. Calc line %4d of %4d",Frame.Screen_Width, Frame.Screen_Height, (y-First_Line)+1, Last_Line-First_Line);
    if (!(Options & ANTIALIAS))
      printf(".");
    }
  if (Options & VERBOSE_FILE)
    {
    stat_file = fopen(Stat_File_Name,"w+t");
    fprintf (stat_file,"Line %4d.\n", y);
    fclose(stat_file);
    }

  /* Use -vO for Old style verbose */
  if (Options & VERBOSE && (VerboseFormat=='O')) 
    {
    printf ("Line %4d", y);
    }
  if (Options & VERBOSE && VerboseFormat=='1')
    {
    fprintf (stderr,"Res %4d X %4d. Calc line %4d of %4d",Frame.Screen_Width, Frame.Screen_Height, (y-First_Line)+1, Last_Line-First_Line);
    if (!(Options & ANTIALIAS))
      fprintf(stderr,".");
    }

  if (Options & ANTIALIAS)
    SuperSampleCount = 0;
  }

static void do_anti_aliasing(x, y, Colour)
register int x, y;
COLOUR *Colour;
  {
  char Antialias_Center_Flag = 0;

  Current_Line_Antialiased_Flags[x] = 0;

  if (x != 0) 
    {
    if (Colour_Distance (&Current_Line[x-1], &Current_Line[x])
      >= Frame.Antialias_Threshold) 
      {
      Antialias_Center_Flag = 1;
      if (!(Current_Line_Antialiased_Flags[x-1])) 
        {
        Supersample (&Current_Line[x-1],
          x-1, y, Frame.Screen_Width, Frame.Screen_Height);
        Current_Line_Antialiased_Flags[x-1] = 1;
        SuperSampleCount++;
        }
      }
    }

  if (y != First_Line-1) 
    {
    if (Colour_Distance (&Previous_Line[x], &Current_Line[x])
      >= Frame.Antialias_Threshold) 
      {
      Antialias_Center_Flag = 1;
      if (!(Previous_Line_Antialiased_Flags[x])) 
        {
        Supersample (&Previous_Line[x],
          x, y-1, Frame.Screen_Width, Frame.Screen_Height);
        Previous_Line_Antialiased_Flags[x] = 1;
        SuperSampleCount++;
        }
      }
    }

  if (Antialias_Center_Flag) 
    {
    Supersample (&Current_Line[x],
      x, y, Frame.Screen_Width, Frame.Screen_Height);
    Current_Line_Antialiased_Flags[x] = 1;
    *Colour = Current_Line[x];
    SuperSampleCount++;
    }

  return;
  }


void Initialize_Renderer PARAMS((void))
  {
  register int i;

  CM_Ray = &Ray;

  maxclr = (DBL)(1 << Color_Bits) - 1.0;

  /* These malloc's are never freed! Why ? Need a Deinit_Renderer() ?*/
  Previous_Line = (COLOUR *) malloc (sizeof (COLOUR)*(Frame.Screen_Width + 1));
  Current_Line = (COLOUR *) malloc (sizeof (COLOUR)*(Frame.Screen_Width + 1));

  for (i = 0 ; i <= Frame.Screen_Width ; i++) 
    {
    Previous_Line[i].Red = 0.0;
    Previous_Line[i].Green = 0.0;
    Previous_Line[i].Blue = 0.0;
    Current_Line[i].Red = 0.0;
    Current_Line[i].Green = 0.0;
    Current_Line[i].Blue = 0.0;
    }

  if (Options & ANTIALIAS) 
    {
    Previous_Line_Antialiased_Flags =
    (char *) malloc (sizeof (char)*(Frame.Screen_Width + 1));
    Current_Line_Antialiased_Flags =
    (char *)  malloc (sizeof (char)*(Frame.Screen_Width + 1));

    for (i = 0 ; i <= Frame.Screen_Width ; i++) 
      {
      (Previous_Line_Antialiased_Flags)[i] = 0;
      (Current_Line_Antialiased_Flags)[i] = 0;
      }
    }

  Ray.Initial = Frame.Camera->Location;
  return;
  }

static void output_line (y)
register int y;
  {
  COLOUR *Temp_Colour_Ptr;
  char *Temp_Char_Ptr;

  if (Options & DISKWRITE)
    if (y > First_Line) 
    {
    Write_Line (Output_File_Handle, Previous_Line, y-1);
    }

  if (Options & VERBOSE)
    {
    if (Options & ANTIALIAS && VerboseFormat != '1')
      printf (" supersampled %d times.", SuperSampleCount);

    if (Options & ANTIALIAS && VerboseFormat == '1')
      {
      fprintf (stderr," supersampled %d times.", SuperSampleCount);

      }
    if (VerboseFormat == '1')
      fprintf (stderr,"\r");
    else
      fprintf (stderr,"\n");
    }
  Temp_Colour_Ptr = Previous_Line;
  Previous_Line = Current_Line;
  Current_Line = Temp_Colour_Ptr;

  Temp_Char_Ptr = Previous_Line_Antialiased_Flags;
  Previous_Line_Antialiased_Flags = Current_Line_Antialiased_Flags;
  Current_Line_Antialiased_Flags = Temp_Char_Ptr;

  return;
  }

void Trace (Ray, Colour)
RAY *Ray;
COLOUR *Colour;
  {
  OBJECT *Object;
  INTERSECTION Best_Intersection, New_Intersection;
  register int Intersection_Found;

  COOPERATE
  Number_Of_Rays++;
  Make_Colour (Colour, 0.0, 0.0, 0.0);

  if (Trace_Level > (int) Max_Trace_Level) 
    return;

  Intersection_Found = FALSE;
  Best_Intersection.Depth = BOUND_HUGE;

    /* What objects does this ray intersect? */
#ifdef BOXFAST
  if (BoxFast_Auto)
    {                               /* automatic groups, see autogrp.c */
    Intersection_Found = BoxFast_Trace (Ray, &Best_Intersection);
    if (Intersection_Found >= 0)
      goto traced;
    Intersection_Found = FALSE;
    Best_Intersection.Depth = BOUND_HUGE;
    }
#endif
  if (!Use_Slabs)
    {
#ifdef DSPVIS
    int dsp_i = 0;
    int dsp_on = 0;
    unsigned long dsp_mask = 0;
    if (DspVis_Active)
      {
      if (DspVis_Valid && (Trace_Level == 0))
        {
        dsp_mask = DspVis_Cur;
        dsp_on = 1;
        }
      else
        dsp_on = DspVis_RayMask (Ray, &dsp_mask);
      }
#endif
    for (Object = Frame.Objects ; 
         Object != NULL ;
         Object = Object -> Sibling) 
    {
#ifdef DSPVIS
    if (dsp_on)
      {
      unsigned long dsp_bit = DspVis_Bit[dsp_i++];
      if (dsp_bit != 0 && (dsp_mask & dsp_bit) == 0)
        {
        DspVis_Skipped++;
        continue;
        }
      DspVis_Tested++;
      }
#endif
    if (Intersection (&New_Intersection, Object, Ray))
      if (New_Intersection.Depth < Best_Intersection.Depth) 
        {
        Best_Intersection = New_Intersection;
        Intersection_Found = TRUE;
        }
    }
    }
  else
    Intersection_Found = Bounds_Intersect(Root_Object, Ray,
      &Best_Intersection,&Object);

#ifdef BOXFAST
traced:
#endif
  if (Intersection_Found)
    Determine_Apparent_Colour (&Best_Intersection, Colour, Ray);
  else
    if (Frame.Fog_Distance > 0.0)
      *Colour = Frame.Fog_Colour;
    else
      *Colour = Frame.Background_Colour;
  }

/* exit with error if image not completed/user abort*/
void Check_User_Abort (Do_Stats)
int Do_Stats;
  {
  TEST_ABORT
  if (Stop_Flag) 
    {
    close_all();
    if (Do_Stats)
      {
      PRINT_STATS
      }
    exit(2);
    }
  }

/*---------------  Standard sampling in loop  -----------------------*/

unsigned short JRanges[] = {1,1,1,1,3,2,5,3,7,4}; /* LSK */

void Supersample (result, x, y, Width, Height)
COLOUR *result;
int x, y, Width, Height;
  {
  COLOUR colour;
  register DBL dx, dy, Jitter_X, Jitter_Y;
  register int Jitt_Offset;
  unsigned char Red, Green, Blue;
  int JRange;                               /* LSK */
  int JSteps;                               /* LSK */
  DBL JScale;                               /* LSK */
  DBL JSize,JOffset;                        /* LSK */
  int i,j;                                  /* LSK */

  dx = (DBL) x;                             /* LSK */
  dy = (DBL) y;                             /* LSK */
  Jitt_Offset = 10;

  Number_Of_Pixels_Supersampled++;

  Make_Colour (result, 0.0, 0.0, 0.0);

  if (AntialiasDepth>1)                                           /* LSK */
    {                                                             /* LSK */
    /* JSize is the size of the jitter scattering area */
    JSize = 1.0/AntialiasDepth;                                   /* LSK */

    /* JOffset is the 'radius' of the jitter scatter area */
    JOffset = JSize/2.0;                                        /* LSK */

    /* JSteps is either 1 or 2 depending on whether the number of samples
        is odd or even. This is because the loop need to either run through
        or over 0
     */
    JSteps = 2-(AntialiasDepth % 2);                              /* LSK */

    /* JRange is the range that the loop will run through. I couldn't
        come up with a function describing the values, so I used an array
        for 2x2 up to 9x9.
     */
    JRange = JRanges[AntialiasDepth];                             /* LSK */

    /* JScale is the scaling value for the color resulting from the
        ray before adding to the resultant color
     */
    JScale = 1.0/(DBL)(AntialiasDepth*AntialiasDepth);              /* LSK */

    for (i= -JRange;i<=JRange;i+=JSteps)
      for (j= -JRange;j<=JRange;j+=JSteps)
      {
      if (Options & JITTER)
        {
        Jitter_X = (rand3d(x+Jitt_Offset, y) & 0x7FFF) / 32768.0 * JSize - JOffset;
        Jitt_Offset++;
        Jitter_Y = (rand3d(x+Jitt_Offset, y) & 0x7FFF) / 32768.0 * JSize - JOffset;
        Jitt_Offset++;
        }
      else
        {
        Jitter_X=Jitter_Y=0.0;
        }
      Jitter_X*=JitterScale;
      Jitter_Y*=JitterScale;

      Create_Ray (CM_Ray, Frame.Screen_Width, Frame.Screen_Height,
        dx + Jitter_X + i * JSize/JSteps,
        dy + Jitter_Y + j * JSize/JSteps );

      Trace_Level = 0;
      Trace (CM_Ray, &colour);
      Clip_Colour (&colour, &colour);
      Scale_Colour (&colour, &colour, JScale );
      Add_Colour (result, result, &colour);

      }
    }                                       /* LSK */
  else   /* 1x1 specified! */
    {
    Create_Ray (CM_Ray, Frame.Screen_Width, Frame.Screen_Height,dx,dy );

    Trace_Level = 0;
    Trace (CM_Ray, &colour);
    Clip_Colour (&colour, &colour);
    Add_Colour (result, result, &colour);
    Jitt_Offset += 10;
    }

  if ((y != First_Line - 1) && (Options & DISPLAY)) 
    {
    Red = (unsigned char)(result->Red * maxclr);
    Green = (unsigned char)(result->Green * maxclr);
    Blue = (unsigned char)(result->Blue * maxclr);
    display_plot (x, y, Red, Green, Blue);
    }

  }

