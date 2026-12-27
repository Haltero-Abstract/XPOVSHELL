/* POVVIEW - Gouraud mesh viewer for POV-Ray scenes (Atari Falcon 030).
 * Reads POVPREV.MSH written by "POVMESH=1 povray ..." and shows it with
 * a free camera.  Keys: arrows turn/move, A/D strafe, R/F up/down,
 * W/S pitch, +/- speed, O reset, C save POVCAM.INC, Q/Esc quit.
 * Version 1: 68030 + FPU only (the DSP is not used yet).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "traps.h"

#define FAL_BPS16 0x0004
#define FAL_COL80 0x0008
#define FAL_VGA   0x0010
#define FAL_PAL   0x0020
#define FAL_VERTFLAG 0x0100

typedef struct { float x, y, z; } V3;
typedef struct { float x, y, i; } SV;
typedef struct { V3 p[3], n[3]; unsigned char r, g, b, fl; } Tri;
typedef struct { V3 p; float r, g, b; } Lgt;

extern int Vtx_Open (void);
extern void Vtx_Close (void);
extern void Vtx_Run (int n, const long *cam12, const long *in, long *out);

Tri *tri; int ntri, nlgt; static int nv, npl; Lgt lg[8];
V3 loc, dir, up, rgt, sky;
static V3 loc0, dir0, up0, rgt0;
int bgr, bgg, bgb;
static long *Ip, *In, *dsp_in, *dsp_out;
static float *vx, *vy, *vz, *sx, *sy;
static unsigned char *tagree;
static unsigned long *tc32;
static int dsp_on = 0, dsp_used = 0;
static V3 Cs; static float Sd;
static int *nxt, *head;

static unsigned char *buf; static long pos;
static long rl (void) { long v = ((long)buf[pos] << 24) | ((long)buf[pos+1] << 16) | ((long)buf[pos+2] << 8) | buf[pos+3]; pos += 4; return v; }
static int rs (void) { int v = (short)(((int)buf[pos] << 8) | buf[pos+1]); pos += 2; return v; }
static float rf (void) { return (float) rl () / 65536.0f; }
static V3 rv (void) { V3 v; v.x = rf (); v.y = rf (); v.z = rf (); return v; }

static float dot (V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float len (V3 a) { return sqrtf (dot (a, a)); }
static V3 unit (V3 a) { float l = len (a); V3 r; if (l < 1e-9f) l = 1; r.x = a.x / l; r.y = a.y / l; r.z = a.z / l; return r; }
static V3 sub (V3 a, V3 b) { V3 r; r.x = a.x - b.x; r.y = a.y - b.y; r.z = a.z - b.z; return r; }
static V3 cross (V3 a, V3 b) { V3 r; r.x = a.y * b.z - a.z * b.y; r.y = a.z * b.x - a.x * b.z; r.z = a.x * b.y - a.y * b.x; return r; }
static V3 rot (V3 v, V3 ax, float a)
  {
  float c = cosf (a), s = sinf (a), d = dot (ax, v);
  V3 k = cross (ax, v), r;
  r.x = v.x * c + k.x * s + ax.x * d * (1 - c);
  r.y = v.y * c + k.y * s + ax.y * d * (1 - c);
  r.z = v.z * c + k.z * s + ax.z * d * (1 - c);
  return r;
  }

static long q24 (float v)
  {
  long q;
  if (v > 0.9999998f) v = 0.9999998f;
  if (v < -0.9999998f) v = -0.9999998f;
  q = (long) floorf (v * 8388608.0f + 0.5f);
  return q;
  }

static long lighting (V3 p, V3 n)
  {
  float inten = 0.28f, nd; int m; V3 L;
  for (m = 0; m < nlgt; m++)
    {
    L = unit (sub (lg[m].p, p));
    nd = dot (n, L);
    if (nd > 0) inten += 0.72f * nd * (lg[m].r + lg[m].g + lg[m].b) * 0.3333f;
    }
  if (inten > 1.0f) inten = 1.0f;
  return (long) (inten * 65536.0f);
  }

static int prepare (void);
extern int Parse_Scene (const char *name);

static int load (const char *name)
  {
  FILE *f = fopen (name, "rb");
  long sz, i; int k;
  float ext = 1.0f, lo[3], hi[3];
  if (!f) return 0;
  fseek (f, 0, SEEK_END); sz = ftell (f); fseek (f, 0, SEEK_SET);
  buf = malloc (sz);
  if (!buf || fread (buf, 1, sz, f) != sz) return 0;
  fclose (f);
  if (memcmp (buf, "PMSH", 4)) return 0;
  pos = 4; ntri = rs (); nlgt = rs ();
  loc = rv (); dir = rv (); up = rv (); rgt = rv (); sky = rv ();
  bgr = buf[pos]; bgg = buf[pos+1]; bgb = buf[pos+2]; pos += 4;
  if (nlgt > 8) nlgt = 8;
  for (i = 0; i < nlgt; i++)
    { lg[i].p = rv (); lg[i].r = buf[pos] / 255.0f; lg[i].g = buf[pos+1] / 255.0f; lg[i].b = buf[pos+2] / 255.0f; pos += 4; }
  tri = malloc ((long) ntri * sizeof (Tri));
  if (!tri) return 0;
  for (i = 0; i < ntri; i++)
    {
    Tri *t = &tri[i];
    for (k = 0; k < 3; k++) t->p[k] = rv ();
    for (k = 0; k < 3; k++) { t->n[k].x = rs () / 16384.0f; t->n[k].y = rs () / 16384.0f; t->n[k].z = rs () / 16384.0f; }
    t->r = buf[pos]; t->g = buf[pos+1]; t->b = buf[pos+2]; t->fl = buf[pos+3]; pos += 4;
    }
  free (buf);
  return prepare ();
  }

static int prepare (void)
  {
  long i; int k; float ext = 1.0f, lo[3], hi[3];
  nv = ntri * 3; npl = 0;
  Ip = malloc (4L * nv); In = malloc (4L * nv); dsp_in = malloc (12L * nv); dsp_out = malloc (12L * nv);
  vx = malloc (4L * nv); vy = malloc (4L * nv); vz = malloc (4L * nv); sx = malloc (4L * nv); sy = malloc (4L * nv);
  tagree = malloc (ntri); tc32 = malloc (4L * ntri); nxt = malloc (4L * ntri); head = malloc (4L * 1025);
  if (!Ip || !In || !dsp_in || !dsp_out || !vx || !vy || !vz || !sx || !sy || !tagree || !tc32 || !nxt || !head) return 0;
  /* scene centre / scale for the DSP fractions */
  lo[0] = lo[1] = lo[2] = 1e30f; hi[0] = hi[1] = hi[2] = -1e30f;
  for (i = 0; i < ntri; i++)
    for (k = 0; k < 3; k++)
      {
      V3 *p = &tri[i].p[k];
      if (p->x < lo[0]) lo[0] = p->x; if (p->x > hi[0]) hi[0] = p->x;
      if (p->y < lo[1]) lo[1] = p->y; if (p->y > hi[1]) hi[1] = p->y;
      if (p->z < lo[2]) lo[2] = p->z; if (p->z > hi[2]) hi[2] = p->z;
      }
  Cs.x = (lo[0] + hi[0]) * 0.5f; Cs.y = (lo[1] + hi[1]) * 0.5f; Cs.z = (lo[2] + hi[2]) * 0.5f;
  ext = 1.0f;
  for (i = 0; i < ntri; i++)
    for (k = 0; k < 3; k++)
      {
      V3 d = sub (tri[i].p[k], Cs);
      if (fabsf (d.x) > ext) ext = fabsf (d.x); if (fabsf (d.y) > ext) ext = fabsf (d.y); if (fabsf (d.z) > ext) ext = fabsf (d.z);
      }
  {
  V3 d = sub (loc, Cs);
  if (fabsf (d.x) > ext) ext = fabsf (d.x); if (fabsf (d.y) > ext) ext = fabsf (d.y); if (fabsf (d.z) > ext) ext = fabsf (d.z);
  }
  Sd = ext * 2.2f;
  for (i = 0; i < ntri; i++)
    {
    Tri *t = &tri[i];
    V3 ng = cross (sub (t->p[1], t->p[0]), sub (t->p[2], t->p[0])), ns;
    unsigned long c;
    ns.x = t->n[0].x + t->n[1].x + t->n[2].x; ns.y = t->n[0].y + t->n[1].y + t->n[2].y; ns.z = t->n[0].z + t->n[1].z + t->n[2].z;
    tagree[i] = dot (ng, ns) >= 0 ? 1 : 0;
    if (t->fl & 1) npl = (int) i + 1;
    c = ((unsigned long) (t->r & 0xF8) << 8) | ((unsigned long) (t->g & 0xFC) << 3) | (t->b >> 3);
    tc32[i] = (c | (c << 16)) & 0x07E0F81FUL;
    for (k = 0; k < 3; k++)
      {
      V3 n = t->n[k], m, q = sub (t->p[k], Cs);
      m.x = -n.x; m.y = -n.y; m.z = -n.z;
      Ip[3*i+k] = lighting (t->p[k], n);
      In[3*i+k] = lighting (t->p[k], m);
      dsp_in[3*(3*i+k)] = q24 (q.x / Sd); dsp_in[3*(3*i+k)+1] = q24 (q.y / Sd); dsp_in[3*(3*i+k)+2] = q24 (q.z / Sd);
      }
    }
  return 1;
  }

/* ---- screen ---- */
static unsigned short *scr[2]; static long raw; static int SW, SH, RW, RH, SC = 2;
static unsigned short *img;
static long old_log, old_phys; static short old_mode;

#ifndef PV_LIB
static int video_open (void)
  {
  long mode, bytes;
  int vm = (int) VgetMonitor ();
  if (vm == 0) return 0;
  old_log = (long) Logbase (); old_phys = (long) Physbase (); old_mode = VsetMode (-1);
  if (vm == 2) mode = FAL_VGA | FAL_BPS16 | FAL_VERTFLAG;
  else mode = (old_mode & FAL_PAL) | FAL_BPS16;
  SW = 320; bytes = VgetSize ((short) mode); SH = (int) (bytes / (SW * 2L));
  raw = Mxalloc (2 * (bytes + 256L), 0);
  if (raw <= 0) return 0;
  scr[0] = (unsigned short *) ((raw + 255L) & ~255L);
  scr[1] = (unsigned short *) ((long) scr[0] + ((bytes + 255L) & ~255L));
  memset (scr[0], 0, bytes); memset (scr[1], 0, bytes);
  VsetScreen ((long) scr[0], (long) scr[0], 3, (short) mode);
  Vsync ();
  RW = SW / SC; RH = SH / SC;
  img = malloc ((long) RW * RH * 2);
  return img != NULL;
  }
static void video_close (void)
  {
  VsetScreen (old_log, old_phys, 3, old_mode); Vsync ();
  if (raw > 0) Mfree (raw);
  }

#endif

/* ---- rasteriser: Gouraud, fixed point, one multiplication per pixel ---- */
static long lx[256], li[256], rx[256], ri[256];
static unsigned long col32;

static void fill_poly (SV *v, int n)
  {
  int k, y, ys = 100000, ye = -100000;
  for (k = 0; k < n; k++)
    {
    int a = (int) ceilf (v[k].y), b = (int) ceilf (v[k].y) - 1;
    if (a < ys) ys = a; if (b > ye) ye = b;
    }
  ye += 1;
  if (ys < 0) ys = 0; if (ye > RH - 1) ye = RH - 1;
  if (ys > ye) return;
  for (y = ys; y <= ye; y++) { lx[y] = 0x7FFFFFFFL; rx[y] = -0x7FFFFFFFL; }
  for (k = 0; k < n; k++)
    {
    SV *a = &v[k], *b = &v[(k + 1) % n], *t;
    int y0, y1; float dy, sl, si, o;
    long X, I, SX, SI;
    if (a->y > b->y) { t = a; a = b; b = t; }
    y0 = (int) ceilf (a->y); y1 = (int) ceilf (b->y) - 1;
    if (y0 < ys) y0 = ys; if (y1 > ye) y1 = ye;
    if (y0 > y1) continue;
    dy = b->y - a->y; if (dy < 1e-6f) continue;
    sl = (b->x - a->x) / dy; si = (b->i - a->i) / dy;
    if (sl > 30000.0f) sl = 30000.0f; if (sl < -30000.0f) sl = -30000.0f;
    if (si > 30000.0f) si = 30000.0f; if (si < -30000.0f) si = -30000.0f;
    o = (float) y0 - a->y;
    X = (long) ((a->x + o * sl) * 65536.0f); I = (long) ((a->i + o * si) * 65536.0f);
    SX = (long) (sl * 65536.0f); SI = (long) (si * 65536.0f);
    for (y = y0; y <= y1; y++)
      {
      if (X < lx[y]) { lx[y] = X; li[y] = I; }
      if (X > rx[y]) { rx[y] = X; ri[y] = I; }
      X += SX; I += SI;
      }
    }
  for (y = ys; y <= ye; y++)
    {
    long i, di; int x0, x1, nn; unsigned short *p;
    if (lx[y] == 0x7FFFFFFFL) continue;
    x0 = (int) ((lx[y] + 65535L) >> 16); x1 = (int) ((rx[y] + 65535L) >> 16) - 1;
    if (x0 < 0) x0 = 0; if (x1 >= RW) x1 = RW - 1;
    if (x1 < x0) continue;
    nn = x1 - x0 + 1;
    i = li[y]; di = nn > 1 ? (ri[y] - li[y]) / (nn - 1) : 0;
    p = img + (long) y * RW + x0;
    for (; nn > 0; nn--, i += di)
      {
      long k2 = i >> 11; unsigned long r;
      if (k2 < 0) k2 = 0; if (k2 > 32) k2 = 32;
      r = ((col32 * (unsigned long) k2) >> 5) & 0x07E0F81FUL;
      *p++ = (unsigned short) (r | (r >> 16));
      }
    }
  }

static int clip_axis (SV *in, int n, SV *out, int axis, float bnd, int ge)
  {
  int k, m = 0;
  for (k = 0; k < n; k++)
    {
    SV *a = &in[k], *b = &in[(k + 1) % n];
    float va = axis ? a->y : a->x, vb = axis ? b->y : b->x;
    int ia = ge ? va >= bnd : va <= bnd, ib = ge ? vb >= bnd : vb <= bnd;
    if (ia) out[m++] = *a;
    if (ia != ib)
      {
      float t = (bnd - va) / (vb - va);
      out[m].x = a->x + t * (b->x - a->x); out[m].y = a->y + t * (b->y - a->y); out[m].i = a->i + t * (b->i - a->i);
      if (axis) out[m].y = bnd; else out[m].x = bnd;
      m++;
      }
    }
  return m;
  }

static void draw_poly (SV *v, int n)
  {
  int k, inside = 1;
  float W = (float) RW - 0.01f, H = (float) RH - 0.01f;
  SV t1[16], t2[16];
  for (k = 0; k < n; k++) if (v[k].x < 0 || v[k].x > W || v[k].y < 0 || v[k].y > H) inside = 0;
  if (!inside)
    {
    n = clip_axis (v, n, t1, 0, 0.0f, 1);   if (n < 3) return;
    n = clip_axis (t1, n, t2, 0, W, 0);     if (n < 3) return;
    n = clip_axis (t2, n, t1, 1, 0.0f, 1);  if (n < 3) return;
    n = clip_axis (t1, n, t2, 1, H, 0);     if (n < 3) return;
    v = t2;
    }
  fill_poly (v, n);
  }

static void transform (void)
  {
  V3 d = unit (dir), r = unit (rgt), u = unit (up), q;
  int i;
  float kS = Sd / 8388608.0f;
  dsp_used = 0;
  q = sub (loc, Cs);
  if (dsp_on && fabsf (q.x) < 0.45f * Sd && fabsf (q.y) < 0.45f * Sd && fabsf (q.z) < 0.45f * Sd)
    {
    long cam[12];
    cam[0] = q24 (q.x / Sd); cam[1] = q24 (q.y / Sd); cam[2] = q24 (q.z / Sd);
    cam[3] = q24 (r.x); cam[4] = q24 (r.y); cam[5] = q24 (r.z);
    cam[6] = q24 (u.x); cam[7] = q24 (u.y); cam[8] = q24 (u.z);
    cam[9] = q24 (d.x); cam[10] = q24 (d.y); cam[11] = q24 (d.z);
    Vtx_Run (nv, cam, dsp_in, dsp_out);
    for (i = 0; i < nv; i++)
      { vx[i] = dsp_out[3*i] * kS; vy[i] = dsp_out[3*i+1] * kS; vz[i] = dsp_out[3*i+2] * kS; }
    dsp_used = 1;
    }
  else
    for (i = 0; i < nv; i++)
      {
      V3 p = sub (tri[i / 3].p[i % 3], loc);
      vx[i] = dot (p, r); vy[i] = dot (p, u); vz[i] = dot (p, d);
      }
  }

static int tmode = 0;
static long rd_hz (void) { return *(volatile long *) 0x4BAL; }
static long ticks (void) { return (long) Supexec (rd_hz); }

static void draw_tri (int i, float fx, float fy, float near)
  {
  Tri *t = &tri[i];
  int b = 3 * i, k, n = 0, nf;
  float det;
  SV o[8];
  float ox[8], oy[8], oz[8], oi[8];
  float ax = vx[b], ay = vy[b], az = vz[b], bx = vx[b+1], by = vy[b+1], bz = vz[b+1], cx = vx[b+2], cy = vy[b+2], cz = vz[b+2];
  det = ax * (by * cz - bz * cy) + ay * (bz * cx - bx * cz) + az * (bx * cy - by * cx);
  nf = ((det < 0) == (tagree[i] != 0));
  if ((t->fl & 2) && !nf) return;                      /* back face of a closed solid */
  col32 = tc32[i];
  for (k = 0; k < 3; k++)
    {
    int kn = (k + 1) % 3;
    float ia = (float) (nf ? Ip[b+k] : In[b+k]), ib = (float) (nf ? Ip[b+kn] : In[b+kn]);
    int ina = vz[b+k] >= near, inb = vz[b+kn] >= near;
    if (ina) { ox[n] = vx[b+k]; oy[n] = vy[b+k]; oz[n] = vz[b+k]; oi[n] = ia / 65536.0f; n++; }
    if (ina != inb)
      {
      float s = (near - vz[b+k]) / (vz[b+kn] - vz[b+k]);
      ox[n] = vx[b+k] + s * (vx[b+kn] - vx[b+k]); oy[n] = vy[b+k] + s * (vy[b+kn] - vy[b+k]);
      oz[n] = near; oi[n] = (ia + s * (ib - ia)) / 65536.0f; n++;
      }
    }
  if (n < 3) return;
  for (k = 0; k < n; k++)
    { o[k].x = RW * 0.5f + ox[k] / oz[k] * fx; o[k].y = RH * 0.5f - oy[k] / oz[k] * fy; o[k].i = oi[k]; }
  draw_poly (o, n);
  }

static void render (void)
  {
  float fx = len (dir) / len (rgt) * RW, fy = len (dir) / len (up) * RH, near = 0.05f;
  int i, bk;
  unsigned short bgc = (unsigned short) (((bgr & 0xF8) << 8) | ((bgg & 0xFC) << 3) | (bgb >> 3));
  float zmin = 1e30f, zmax = -1e30f, sc;
  for (i = 0; i < RW * RH; i++) img[i] = bgc;
  transform ();
  if (tmode >= 3) return;
  for (i = 0; i < npl; i++) draw_tri (i, fx, fy, near);
  for (bk = 0; bk < 1025; bk++) head[bk] = -1;
  for (i = npl; i < ntri; i++)
    {
    float z = vz[3*i] + vz[3*i+1] + vz[3*i+2];
    if (vz[3*i] < near && vz[3*i+1] < near && vz[3*i+2] < near) { nxt[i] = -2; continue; }
    if (z < zmin) zmin = z; if (z > zmax) zmax = z;
    }
  sc = zmax > zmin ? 1023.0f / (zmax - zmin) : 0.0f;
  for (i = npl; i < ntri; i++)
    {
    float z;
    if (vz[3*i] < near && vz[3*i+1] < near && vz[3*i+2] < near) continue;
    z = vz[3*i] + vz[3*i+1] + vz[3*i+2];
    bk = (int) ((z - zmin) * sc);
    nxt[i] = head[bk]; head[bk] = i;
    }
  if (tmode >= 2) return;
  for (bk = 1023; bk >= 0; bk--)
    for (i = head[bk]; i >= 0; i = nxt[i])
      if (tmode < 1) draw_tri (i, fx, fy, near);
  }


/* ---- sliced rendering (used by POVSHELL, which links this file with -DPV_LIB) ---- */
static int e_ph, e_i, e_bk, e_cur, e_tv, e_dspdone;
static float e_fx, e_fy, e_near, e_zmin, e_zmax, e_sc;
static V3 e_r, e_u, e_d;

static void e_free (void)
  {
  free (tri); free (Ip); free (In); free (dsp_in); free (dsp_out); free (vx); free (vy); free (vz); free (sx); free (sy);
  free (tagree); free (tc32); free (nxt); free (head); free (img);
  tri = NULL; Ip = In = dsp_in = dsp_out = NULL; vx = vy = vz = sx = sy = NULL; tagree = NULL; tc32 = NULL; nxt = head = NULL; img = NULL;
  ntri = nlgt = 0;
  }
void Eng_Free (void) { e_free (); Vtx_Close (); dsp_on = 0; }
/* 1 = scene loaded, 0 = this scene needs POV-Ray */
int Eng_LoadScene (const char *pov) { e_free (); loc.x = loc.y = loc.z = 0; if (!Parse_Scene (pov)) { e_free (); return 0; } if (!prepare ()) { e_free (); return 0; } return 1; }
int Eng_LoadMesh (const char *msh) { e_free (); if (!load (msh)) { e_free (); return 0; } return 1; }
int Eng_Ready (void) { return ntri > 0; }
unsigned short *Eng_Image (int *w, int *h) { *w = RW; *h = RH; return img; }

int Eng_Begin (int w, int h, int use_dsp)
  {
  int i;
  float asp;
  if (ntri <= 0) return 0;
  if (len (sky) < 1e-6f) { sky.x = 0; sky.y = 1; sky.z = 0; }
  free (img); RW = w & ~1; RH = h & ~1;
  img = malloc ((long) RW * RH * 2);
  if (!img) return 0;
  asp = 1.0f; (void) asp;
  e_fx = len (dir) / len (rgt) * RW; e_fy = len (dir) / len (up) * RH; e_near = 0.05f;
  { unsigned short bgc = (unsigned short) (((bgr & 0xF8) << 8) | ((bgg & 0xFC) << 3) | (bgb >> 3));
    for (i = 0; i < RW * RH; i++) img[i] = bgc; }
  e_r = unit (rgt); e_u = unit (up); e_d = unit (dir);
  if (use_dsp && !dsp_on) dsp_on = Vtx_Open ();
  else if (!use_dsp && dsp_on) { Vtx_Close (); dsp_on = 0; }
  e_ph = 0; e_i = 0; e_tv = 0; e_dspdone = 0; e_zmin = 1e30f; e_zmax = -1e30f;
  return 1;
  }

int Eng_Dsp (void) { return dsp_used; }

/* work for about `maxticks` ticks of 200 Hz; 1 = image finished */
int Eng_Step (long maxticks)
  {
  long t0 = ticks ();
  int n, bk;
  do
    {
    switch (e_ph)
      {
      case 0:                                         /* transform */
        {
        V3 q = sub (loc, Cs);
        dsp_used = 0;
        if (dsp_on && fabsf (q.x) < 0.45f * Sd && fabsf (q.y) < 0.45f * Sd && fabsf (q.z) < 0.45f * Sd)
          {
          long cam[12]; int i; float kS = Sd / 8388608.0f;
          cam[0] = q24 (q.x / Sd); cam[1] = q24 (q.y / Sd); cam[2] = q24 (q.z / Sd);
          cam[3] = q24 (e_r.x); cam[4] = q24 (e_r.y); cam[5] = q24 (e_r.z);
          cam[6] = q24 (e_u.x); cam[7] = q24 (e_u.y); cam[8] = q24 (e_u.z);
          cam[9] = q24 (e_d.x); cam[10] = q24 (e_d.y); cam[11] = q24 (e_d.z);
          Vtx_Run (nv, cam, dsp_in, dsp_out);
          for (i = 0; i < nv; i++) { vx[i] = dsp_out[3*i] * kS; vy[i] = dsp_out[3*i+1] * kS; vz[i] = dsp_out[3*i+2] * kS; }
          dsp_used = 1; e_tv = nv;
          }
        else
          {
          int i, end = e_tv + 300; if (end > nv) end = nv;
          for (i = e_tv; i < end; i++)
            { V3 p = sub (tri[i / 3].p[i % 3], loc); vx[i] = dot (p, e_r); vy[i] = dot (p, e_u); vz[i] = dot (p, e_d); }
          e_tv = end;
          }
        if (e_tv >= nv) { e_ph = 1; e_i = 0; }
        break;
        }
      case 1:                                         /* ground planes first */
        for (n = 0; n < 6 && e_i < npl; n++, e_i++) draw_tri (e_i, e_fx, e_fy, e_near);
        if (e_i >= npl) { e_ph = 2; e_i = npl; }
        break;
      case 2:                                         /* depth range */
        for (n = 0; n < 200 && e_i < ntri; n++, e_i++)
          {
          int i = e_i; float z = vz[3*i] + vz[3*i+1] + vz[3*i+2];
          if (vz[3*i] < e_near && vz[3*i+1] < e_near && vz[3*i+2] < e_near) continue;
          if (z < e_zmin) e_zmin = z; if (z > e_zmax) e_zmax = z;
          }
        if (e_i >= ntri)
          {
          e_sc = e_zmax > e_zmin ? 1023.0f / (e_zmax - e_zmin) : 0.0f;
          for (bk = 0; bk < 1025; bk++) head[bk] = -1;
          e_ph = 3; e_i = npl;
          }
        break;
      case 3:                                         /* buckets */
        for (n = 0; n < 200 && e_i < ntri; n++, e_i++)
          {
          int i = e_i; float z;
          if (vz[3*i] < e_near && vz[3*i+1] < e_near && vz[3*i+2] < e_near) continue;
          z = vz[3*i] + vz[3*i+1] + vz[3*i+2];
          bk = (int) ((z - e_zmin) * e_sc);
          nxt[i] = head[bk]; head[bk] = i;
          }
        if (e_i >= ntri) { e_ph = 4; e_bk = 1023; e_cur = head[1023]; }
        break;
      case 4:                                         /* far to near */
        for (n = 0; n < 4; n++)
          {
          while (e_cur < 0 && e_bk > 0) { e_bk--; e_cur = head[e_bk]; }
          if (e_cur < 0) { e_ph = 5; break; }
          { int i = e_cur; e_cur = nxt[i]; draw_tri (i, e_fx, e_fy, e_near); }
          }
        break;
      default: return 1;
      }
    }
  while (e_ph < 5 && ticks () - t0 < maxticks);
  return e_ph >= 5;
  }

#ifndef PV_LIB
/* ---- live mode: draw into the inset of POVSHELL through the VDI ---- */
typedef struct { void *fd_addr; short fd_w, fd_h, fd_wdwidth, fd_stand, fd_nplanes, fd_r1, fd_r2, fd_r3; } MFDB;
static short v_ctrl[12], v_in[40], v_out[128], v_pin[16], v_pout[16];
static void *v_pb[5] = { v_ctrl, v_in, v_pin, v_out, v_pout };
static short vh = 0, vplanes = 8;
static int live = 0, lx0, ly0, lw0, lh0;
static unsigned char devb[208 * 160 * 2 + 64], stdb[208 * 160 * 2 + 64];
static short pal[256][3]; static int pal_ok = 0;

static void vdi (short op, short npts, short nin, short sub)
  {
  register long d0 __asm__ ("d0") = 115;
  register void *d1 __asm__ ("d1") = v_pb;
  v_ctrl[0] = op; v_ctrl[1] = npts; v_ctrl[2] = 0; v_ctrl[3] = nin; v_ctrl[4] = 0; v_ctrl[5] = sub; v_ctrl[6] = vh;
  __asm__ volatile ("trap #2" : "+d" (d0) : "d" (d1) : "d2", "a0", "a1", "a2", "memory", "cc");
  }

static void live_blit (void)
  {
  int w = RW, h = RH, wdw = (w + 15) / 16, x, y, k, c, planes = vplanes;
  static short err[2][210][3];
  MFDB src, scr;
  short dx = (short) (lx0 + (lw0 - w) / 2), dy = (short) (ly0 + (lh0 - h) / 2);
  memset (&src, 0, sizeof src); memset (&scr, 0, sizeof scr);
  src.fd_addr = devb; src.fd_w = (short) (wdw * 16); src.fd_h = (short) h; src.fd_wdwidth = (short) wdw; src.fd_stand = 0; src.fd_nplanes = (short) planes;
  if (planes >= 15)
    {
    unsigned short *d = (unsigned short *) devb;
    for (y = 0; y < h; y++) for (x = 0; x < w; x++) d[y * wdw * 16 + x] = img[y * w + x];
    }
  else
    {
    int npal = 1 << planes, cur = 0, nx = 1; MFDB s2;
    if (!pal_ok)
      {
      for (k = 0; k < npal; k++)
        { v_in[0] = k; v_in[1] = 1; vdi (26, 0, 2, 0); pal[k][0] = (short) ((long) v_out[1] * 255 / 1000); pal[k][1] = (short) ((long) v_out[2] * 255 / 1000); pal[k][2] = (short) ((long) v_out[3] * 255 / 1000); }
      pal_ok = 1;
      }
    memset (err, 0, sizeof err); memset (stdb, 0, (size_t) planes * h * wdw * 2);
    for (y = 0; y < h; y++)
      {
      memset (err[nx], 0, sizeof err[nx]);
      for (x = 0; x < w; x++)
        {
        unsigned short px = img[y * w + x]; int vv[3], best = 0; long bd = 0x7FFFFFFFL;
        vv[0] = ((px >> 11) << 3) + err[cur][x + 1][0] / 16; vv[1] = (((px >> 5) & 63) << 2) + err[cur][x + 1][1] / 16; vv[2] = ((px & 31) << 3) + err[cur][x + 1][2] / 16;
        for (c = 0; c < 3; c++) { if (vv[c] < 0) vv[c] = 0; if (vv[c] > 255) vv[c] = 255; }
        for (k = 0; k < npal; k++)
          {
          long dr = vv[0] - pal[k][0], dg = vv[1] - pal[k][1], db = vv[2] - pal[k][2], d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
          if (d < bd) { bd = d; best = k; if (d == 0) break; }
          }
        for (c = 0; c < 3; c++)
          {
          int e = vv[c] - pal[best][c];
          err[cur][x + 2][c] += (short) (e * 7); err[nx][x][c] += (short) (e * 3); err[nx][x + 1][c] += (short) (e * 5); err[nx][x + 2][c] += (short) e;
          }
        for (c = 0; c < planes; c++)
          if (best & (1 << c)) ((unsigned short *) stdb)[((long) c * h + y) * wdw + (x >> 4)] |= (unsigned short) (0x8000 >> (x & 15));
        }
      cur ^= 1; nx ^= 1;
      }
    s2 = src; s2.fd_addr = stdb; s2.fd_stand = 1;
    v_ctrl[7] = (short) ((unsigned long) &s2 >> 16); v_ctrl[8] = (short) ((unsigned long) &s2 & 0xFFFF);
    v_ctrl[9] = (short) ((unsigned long) &src >> 16); v_ctrl[10] = (short) ((unsigned long) &src & 0xFFFF);
    vdi (110, 0, 0, 0);
    }
  v_in[0] = 3;
  v_pin[0] = 0; v_pin[1] = 0; v_pin[2] = (short) (w - 1); v_pin[3] = (short) (h - 1);
  v_pin[4] = dx; v_pin[5] = dy; v_pin[6] = (short) (dx + w - 1); v_pin[7] = (short) (dy + h - 1);
  v_ctrl[7] = (short) ((unsigned long) &src >> 16); v_ctrl[8] = (short) ((unsigned long) &src & 0xFFFF);
  v_ctrl[9] = (short) ((unsigned long) &scr >> 16); v_ctrl[10] = (short) ((unsigned long) &scr & 0xFFFF);
  vdi (109, 4, 1, 0);
  }

static void write_dmp (const char *name)
  {
  FILE *f = fopen (name, "wb"); int x, y;
  if (!f) return;
  fputc (RW & 255, f); fputc (RW >> 8, f); fputc (RH & 255, f); fputc (RH >> 8, f);
  for (y = 0; y < RH; y++)
    {
    fputc (y & 255, f); fputc (y >> 8, f);
    for (x = 0; x < RW; x++) fputc ((img[y * RW + x] >> 11) << 3, f);
    for (x = 0; x < RW; x++) fputc (((img[y * RW + x] >> 5) & 63) << 2, f);
    for (x = 0; x < RW; x++) fputc ((img[y * RW + x] & 31) << 3, f);
    }
  fclose (f);
  }

static void show (int bk)
  {
  int x, y; unsigned short *d = scr[bk];
  if (live) { live_blit (); return; }
  if (SC == 1) memcpy (d, img, (long) RW * RH * 2);
  else
    for (y = 0; y < RH; y++)
      {
      unsigned short *s = img + (long) y * RW; unsigned long *d0 = (unsigned long *) (d + (long) y * 2 * SW), *d1 = d0 + SW / 2;
      for (x = 0; x < RW; x++) { unsigned long v = ((unsigned long) s[x] << 16) | s[x]; *d0++ = v; *d1++ = v; }
      }
  VsetScreen (-1L, (long) d, -1, -1);
  Vsync ();
  }

static void save_cam (void)
  {
  FILE *f = fopen ("POVCAM.INC", "w");
  if (!f) return;
  fprintf (f, "camera {\n  location <%.5f, %.5f, %.5f>\n  direction <%.5f, %.5f, %.5f>\n", loc.x, loc.y, loc.z, dir.x, dir.y, dir.z);
  fprintf (f, "  up <%.5f, %.5f, %.5f>\n  right <%.5f, %.5f, %.5f>\n}\n", up.x, up.y, up.z, rgt.x, rgt.y, rgt.z);
  fclose (f);
  }

static int handle_key (long key, float *speed, int *quit)
  {
  int ch = (int) (key & 0xFF), sc = (int) ((key >> 16) & 0xFF), dirty = 0;
  float yaw = 0, pit = 0, mv = 0, st = 0, ri = 0, ang = 0.087266f, sp = *speed; V3 ru, du;
  if (ch >= 'A' && ch <= 'Z') ch += 32;
  if (sc == 0x48) mv = sp; else if (sc == 0x50) mv = -sp;
  else if (sc == 0x4B) yaw = -ang; else if (sc == 0x4D) yaw = ang;
  else if (ch == 'w') pit = -ang; else if (ch == 's') pit = ang;
  else if (ch == 'a') st = -sp; else if (ch == 'd') st = sp;
  else if (ch == 'r') ri = sp; else if (ch == 'f') ri = -sp;
  else if (ch == '+' || ch == '=') *speed *= 2; else if (ch == '-') *speed *= 0.5f;
  else if (ch == 'o') { loc = loc0; dir = dir0; up = up0; rgt = rgt0; dirty = 1; }
  else if (ch == 'c') save_cam ();
  else if (ch == 27 || ch == 'q') *quit = 1;
  if (yaw != 0) { dir = rot (dir, sky, yaw); rgt = rot (rgt, sky, yaw); up = rot (up, sky, yaw); dirty = 1; }
  if (pit != 0) { ru = unit (rgt); dir = rot (dir, ru, pit); up = rot (up, ru, pit); dirty = 1; }
  if (mv != 0) { du = unit (dir); loc.x += du.x * mv; loc.y += du.y * mv; loc.z += du.z * mv; dirty = 1; }
  if (st != 0) { ru = unit (rgt); loc.x += ru.x * st; loc.y += ru.y * st; loc.z += ru.z * st; dirty = 1; }
  if (ri != 0) { loc.x += sky.x * ri; loc.y += sky.y * ri; loc.z += sky.z * ri; dirty = 1; }
  return dirty;
  }

int main (int argc, char **argv)
  {
  int nodsp = 0; const char *pov = NULL; const char *name = "POVPREV.MSH", *snap = NULL; int snw = 160, snh = 96, i, bk = 0, quit = 0, dirty = 1;
  float speed, ang = 0.087266f; long key;
  for (i = 1; i < argc; i++)
    {
    if (argv[i][0] == '-' && argv[i][1] == 'o') snap = argv[i] + 2;
    else if (argv[i][0] == '-' && argv[i][1] == 'w') snw = atoi (argv[i] + 2);
    else if (argv[i][0] == '-' && argv[i][1] == 'h') snh = atoi (argv[i] + 2);
    else if (argv[i][0] == '-' && argv[i][1] == 'L') { int hh, pp; if (sscanf (argv[i] + 2, "%d,%d,%d,%d,%d,%d", &lx0, &ly0, &lw0, &lh0, &hh, &pp) == 6) { live = 1; vh = (short) hh; vplanes = (short) pp; } }
    else if (argv[i][0] == '-' && argv[i][1] == 'f') pov = argv[i] + 2;
    else if (argv[i][0] == '-' && argv[i][1] == 'n') nodsp = 1;
    else if (argv[i][0] == '-' && argv[i][1] == 's') SC = atoi (argv[i] + 2) == 1 ? 1 : 2;
    else name = argv[i];
    }
  if (pov)
    {
    if (!Parse_Scene (pov) || !prepare ()) return 2;          /* needs POV-Ray : caller falls back */
    }
  else if (!load (name)) { printf ("POVVIEW: cannot read %s\n", name); Cnecin (); return 1; }
  { char *e = getenv ("POVDSP"); dsp_on = !nodsp && (e == NULL || e[0] != '0') && Vtx_Open (); }
  if (snap)
    {
    FILE *f; int x, y;
    if (snw < 8 || snw > 320) snw = 160; if (snh < 8 || snh > 240) snh = 96;
    RW = snw; RH = snh; img = malloc ((long) RW * RH * 2);
    if (!img || !(f = fopen (snap, "wb"))) return 1;
      if (getenv ("POVTIME"))
      {
      long t0, t1, t2; FILE *lf = fopen ("POVVIEW.LOG", "w");
      tmode = 3; t0 = ticks (); render (); t1 = ticks ();
      tmode = 0; render (); t2 = ticks ();
      if (lf) { {
        int q, bad = -1; float me = 0; V3 r = unit (rgt), u = unit (up), d = unit (dir);
        for (q = 0; q < nv; q++)
          {
          V3 p = sub (tri[q / 3].p[q % 3], loc);
          float e = fabsf (vx[q] - dot (p, r)) + fabsf (vy[q] - dot (p, u)) + fabsf (vz[q] - dot (p, d));
          if (e > me) { me = e; bad = q; }
          }
        fprintf (lf, "dsp=%d tris=%d verts=%d size=%dx%d Sd=%g maxerr=%g at %d\n", dsp_used, ntri, nv, RW, RH, Sd, me, bad);
        for (q = 0; q < 4; q++) fprintf (lf, "v%d: %g %g %g\n", q, vx[q], vy[q], vz[q]);
        fprintf (lf, "(200Hz ticks) transform only: %ld  full image: %ld\n", t1 - t0, t2 - t1);
        }
      fclose (lf); }
      }
    render ();
    fputc (RW & 255, f); fputc (RW >> 8, f); fputc (RH & 255, f); fputc (RH >> 8, f);
    for (y = 0; y < RH; y++)
      {
      fputc (y & 255, f); fputc (y >> 8, f);
      for (x = 0; x < RW; x++) fputc ((img[y * RW + x] >> 11) << 3, f);
      for (x = 0; x < RW; x++) fputc (((img[y * RW + x] >> 5) & 63) << 2, f);
      for (x = 0; x < RW; x++) fputc ((img[y * RW + x] & 31) << 3, f);
      }
    fclose (f);
    Vtx_Close ();
    return 0;
    }
  if (live)
    {
    float asp = len (rgt) / len (up);
    RW = lw0 > 208 ? 208 : lw0; RH = (int) (RW / asp);
    if (RH > lh0) { RH = lh0; RW = (int) (RH * asp); }
    if (RH > 160) RH = 160; if (RW > 208) RW = 208;
    RW &= ~1; RH &= ~1; if (RW < 16) RW = 16; if (RH < 8) RH = 8;
    img = malloc ((long) RW * RH * 2);
    if (!img) return 1;
    }
  else if (!video_open ()) { printf ("POVVIEW: no video\n"); return 1; }
  loc0 = loc; dir0 = dir; up0 = up; rgt0 = rgt;
  if (len (sky) < 1e-6f) { sky.x = 0; sky.y = 1; sky.z = 0; }
  sky = unit (sky);
  speed = len (loc) * 0.06f; if (speed < 0.1f) speed = 0.1f;
  if (live)
    {
    /* real time: poll the keyboard, draw a half resolution frame while the camera moves,
       the full resolution one as soon as it stops */
    int fine = 1, fw = RW, fh = RH, x, y, n;
    unsigned short *full = img, *half = malloc ((long) (fw / 2) * (fh / 2) * 2);
    if (!half) half = NULL;
    while (!quit)
      {
      n = 0;
      while (Cconis () != 0L && n++ < 8) { key = Cnecin (); if (handle_key (key, &speed, &quit)) dirty = 1; }
      if (quit) break;
      if (dirty && half)
        {
        RW = fw / 2; RH = fh / 2; img = half; render ();
        for (y = 0; y < RH; y++)
          for (x = 0; x < RW; x++)
            { unsigned short p = half[y * RW + x]; unsigned short *d = full + (long) (2 * y) * fw + 2 * x; d[0] = d[1] = d[fw] = d[fw + 1] = p; }
        RW = fw; RH = fh; img = full; live_blit ();
        dirty = 0; fine = 1;
        }
      else if (dirty || fine) { RW = fw; RH = fh; img = full; render (); live_blit (); dirty = 0; fine = 0; }
      else Vsync ();
      }
    RW = fw; RH = fh; img = full; render ();
    }
  else
  while (!quit)
    {
    if (dirty) { render (); show (bk); bk ^= 1; dirty = 0; }
    key = Cnecin ();
    if (handle_key (key, &speed, &quit)) dirty = 1;
    }
  if (live) write_dmp ("POVPREV.DMP"); else video_close ();
  Vtx_Close ();
  return 0;
  }
#endif
