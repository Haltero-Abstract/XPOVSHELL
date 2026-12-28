/* meshexp.c - mesh exporter for POVVIEW (option +Z).
 * Tessellates the parsed scene into flat triangles with per-vertex
 * normals and writes POVPREV.MSH (big-endian, 16.16 fixed point).
 * Handles: sphere, ellipsoid, box, cone, cylinder, disc, plane,
 * triangle, smooth triangle, union/merge.  Others are skipped.
 */
#include <stdio.h>
#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "frame.h"
#include "vector.h"
#include "povproto.h"

extern FRAME Frame;
extern METHODS Sphere_Methods, Ellipsoid_Methods, Box_Methods, Cone_Methods,
  Disc_Methods, Plane_Methods, Triangle_Methods, Smooth_Triangle_Methods,
  CSG_Union_Methods, CSG_Merge_Methods;

#define MAXTRI 7000
typedef struct { long p[3][3]; short n[3][3]; unsigned char r, g, b, fl; } MT;
static MT *tri;
static int ntri, skipped, seg;
static FILE *mf;
static DBL planebig = 2000.0;
static int solid_fl = 0;
static PLANE *pl_o[16]; static unsigned char pl_c[16][3]; static int npl;

static long fx (v) DBL v; { if (v > 32000.0) v = 32000.0; if (v < -32000.0) v = -32000.0; return (long) floor (v * 65536.0 + 0.5); }
static short fn (v) DBL v; { return (short) floor (v * 16384.0 + 0.5); }
static void wl (v) long v; { fputc ((int)(v >> 24) & 255, mf); fputc ((int)(v >> 16) & 255, mf); fputc ((int)(v >> 8) & 255, mf); fputc ((int) v & 255, mf); }
static void ws (v) int v; { fputc ((v >> 8) & 255, mf); fputc (v & 255, mf); }

static void colour_of (t, c)
TEXTURE *t; unsigned char *c;
  {
  COLOUR q;
  int k = 0;
  c[0] = c[1] = c[2] = 170;
  while (t != NULL && k++ < 4)
    {
    if (t->Type == PNF_TEXTURE)
      {
      if (t->Pigment != NULL)
        {
        q = t->Pigment->Quick_Colour;
        c[0] = (unsigned char)(q.Red < 0 ? 0 : q.Red > 1 ? 255 : q.Red * 255);
        c[1] = (unsigned char)(q.Green < 0 ? 0 : q.Green > 1 ? 255 : q.Green * 255);
        c[2] = (unsigned char)(q.Blue < 0 ? 0 : q.Blue > 1 ? 255 : q.Blue * 255);
        }
      return;
      }
    else if (t->Type == TILE_TEXTURE) t = ((TILES *) t)->Tile1;
    else return;
    }
  }

static void nrm (v) VECTOR *v;
  {
  DBL l = sqrt (v->x * v->x + v->y * v->y + v->z * v->z);
  if (l > 1e-12) { v->x /= l; v->y /= l; v->z /= l; }
  }

/* emit a triangle; vertices/normals already in world space */
static void emit (a, b, c, na, nb, nc, col, fl)
VECTOR *a, *b, *c, *na, *nb, *nc; unsigned char *col; int fl;
  {
  MT *t;
  VECTOR *P[3], *N[3];
  int i;
  if (ntri >= MAXTRI) { skipped++; return; }
  t = &tri[ntri++];
  P[0] = a; P[1] = b; P[2] = c; N[0] = na; N[1] = nb; N[2] = nc;
  for (i = 0; i < 3; i++)
    {
    t->p[i][0] = fx (P[i]->x); t->p[i][1] = fx (P[i]->y); t->p[i][2] = fx (P[i]->z);
    t->n[i][0] = fn (N[i]->x); t->n[i][1] = fn (N[i]->y); t->n[i][2] = fn (N[i]->z);
    }
  t->r = col[0]; t->g = col[1]; t->b = col[2]; t->fl = fl | solid_fl;
  }

/* local-space triangle with local normals, transformed by tr (may be NULL) */
static void emit_l (tr, a, b, c, na, nb, nc, col, fl)
TRANSFORM *tr; VECTOR *a, *b, *c, *na, *nb, *nc; unsigned char *col; int fl;
  {
  VECTOR p[3], n[3];
  p[0] = *a; p[1] = *b; p[2] = *c; n[0] = *na; n[1] = *nb; n[2] = *nc;
  if (tr != NULL)
    {
    int i;
    for (i = 0; i < 3; i++)
      { MTransPoint (&p[i], &p[i], tr); MTransNormal (&n[i], &n[i], tr); nrm (&n[i]); }
    }
  emit (&p[0], &p[1], &p[2], &n[0], &n[1], &n[2], col, fl);
  }

static void sphere_mesh (tr, cx, cy, cz, rad, col)
TRANSFORM *tr; DBL cx, cy, cz, rad; unsigned char *col;
  {
  int i, j, nu = seg, nv = seg / 2;
  for (j = 0; j < nv; j++)
    for (i = 0; i < nu; i++)
      {
      DBL a0 = 6.2831853 * i / nu, a1 = 6.2831853 * (i + 1) / nu;
      DBL b0 = 3.1415927 * j / nv - 1.5707963, b1 = 3.1415927 * (j + 1) / nv - 1.5707963;
      VECTOR n[4], p[4];
      int k;
      n[0].x = cos (b0) * cos (a0); n[0].y = cos (b0) * sin (a0); n[0].z = sin (b0);
      n[1].x = cos (b0) * cos (a1); n[1].y = cos (b0) * sin (a1); n[1].z = sin (b0);
      n[2].x = cos (b1) * cos (a1); n[2].y = cos (b1) * sin (a1); n[2].z = sin (b1);
      n[3].x = cos (b1) * cos (a0); n[3].y = cos (b1) * sin (a0); n[3].z = sin (b1);
      for (k = 0; k < 4; k++)
        { p[k].x = cx + rad * n[k].x; p[k].y = cy + rad * n[k].y; p[k].z = cz + rad * n[k].z; }
      if (j > 0) emit_l (tr, &p[0], &p[1], &p[2], &n[0], &n[1], &n[2], col, 0);
      if (j < nv - 1) emit_l (tr, &p[0], &p[2], &p[3], &n[0], &n[2], &n[3], col, 0);
      }
  }

static void quad (tr, a, b, c, d, n, col)
TRANSFORM *tr; VECTOR *a, *b, *c, *d, *n; unsigned char *col;
  {
  emit_l (tr, a, b, c, n, n, n, col, 0);
  emit_l (tr, a, c, d, n, n, n, col, 0);
  }

static void box_mesh (b, col)
BOX *b; unsigned char *col;
  {
  VECTOR *lo = &b->bounds[0], *hi = &b->bounds[1], p[8], n;
  int i;
  static int f[6][4] = { {0,1,3,2}, {4,6,7,5}, {0,4,5,1}, {2,3,7,6}, {0,2,6,4}, {1,5,7,3} };
  static DBL nn[6][3] = { {0,0,-1}, {0,0,1}, {0,-1,0}, {0,1,0}, {-1,0,0}, {1,0,0} };
  for (i = 0; i < 8; i++)
    { p[i].x = (i & 1) ? hi->x : lo->x; p[i].y = (i & 2) ? hi->y : lo->y; p[i].z = (i & 4) ? hi->z : lo->z; }
  for (i = 0; i < 6; i++)
    {
    n.x = nn[i][0]; n.y = nn[i][1]; n.z = nn[i][2];
    quad (b->Trans, &p[f[i][0]], &p[f[i][1]], &p[f[i][2]], &p[f[i][3]], &n, col);
    }
  }

static void cone_mesh (c, col)
CONE *c; unsigned char *col;
  {
  /* canonical space: z from z0 to 1, radius = z (cone) or 1 (cylinder) */
  int i;
  DBL z0 = c->cyl_flag ? 0.0 : c->dist, r0 = c->cyl_flag ? 1.0 : c->dist, r1 = 1.0;
  for (i = 0; i < seg; i++)
    {
    DBL a0 = 6.2831853 * i / seg, a1 = 6.2831853 * (i + 1) / seg;
    VECTOR p0, p1, p2, p3, n0, n1, ce, nz;
    p0.x = r0 * cos (a0); p0.y = r0 * sin (a0); p0.z = z0;
    p1.x = r0 * cos (a1); p1.y = r0 * sin (a1); p1.z = z0;
    p2.x = r1 * cos (a1); p2.y = r1 * sin (a1); p2.z = 1.0;
    p3.x = r1 * cos (a0); p3.y = r1 * sin (a0); p3.z = 1.0;
    n0.x = cos (a0); n0.y = sin (a0); n0.z = c->cyl_flag ? 0.0 : -1.0; nrm (&n0);
    n1.x = cos (a1); n1.y = sin (a1); n1.z = n0.z; nrm (&n1);
    if (r0 > 1e-6)
      emit_l (c->Trans, &p0, &p1, &p2, &n0, &n1, &n1, col, 0);
    emit_l (c->Trans, &p0, &p2, &p3, &n0, &n1, &n0, col, 0);
    if (c->closed)
      {
      ce.x = ce.y = 0; ce.z = 1.0; nz.x = nz.y = 0; nz.z = 1.0;
      emit_l (c->Trans, &ce, &p2, &p3, &nz, &nz, &nz, col, 0);
      if (r0 > 1e-6)
        {
        ce.z = z0; nz.z = -1.0;
        emit_l (c->Trans, &ce, &p1, &p0, &nz, &nz, &nz, col, 0);
        }
      }
    }
  }

static void disc_mesh (d, col)
DISC *d; unsigned char *col;
  {
  /* disc in world space: center, normal, radii */
  VECTOR u, v, n = d->normal, ce = d->center, p0, p1, ro;
  DBL ro2 = sqrt (d->oradius2);
  int i;
  nrm (&n);
  if (fabs (n.x) < 0.9) { u.x = 1; u.y = 0; u.z = 0; } else { u.x = 0; u.y = 1; u.z = 0; }
  v.x = n.y * u.z - n.z * u.y; v.y = n.z * u.x - n.x * u.z; v.z = n.x * u.y - n.y * u.x; nrm (&v);
  u.x = v.y * n.z - v.z * n.y; u.y = v.z * n.x - v.x * n.z; u.z = v.x * n.y - v.y * n.x;
  for (i = 0; i < seg; i++)
    {
    DBL a0 = 6.2831853 * i / seg, a1 = 6.2831853 * (i + 1) / seg;
    p0.x = ce.x + ro2 * (cos (a0) * u.x + sin (a0) * v.x);
    p0.y = ce.y + ro2 * (cos (a0) * u.y + sin (a0) * v.y);
    p0.z = ce.z + ro2 * (cos (a0) * u.z + sin (a0) * v.z);
    p1.x = ce.x + ro2 * (cos (a1) * u.x + sin (a1) * v.x);
    p1.y = ce.y + ro2 * (cos (a1) * u.y + sin (a1) * v.y);
    p1.z = ce.z + ro2 * (cos (a1) * u.z + sin (a1) * v.z);
    emit (&ce, &p0, &p1, &n, &n, &n, col, 0);
    }
  (void) ro;
  }

static void plane_mesh (p, col)
PLANE *p; unsigned char *col;
  {
  VECTOR n = p->Normal_Vector, u, v, ce, a, b, c, d;
  DBL big = planebig;
  nrm (&n);
  if (fabs (n.y) < 0.9) { u.x = 0; u.y = 1; u.z = 0; } else { u.x = 1; u.y = 0; u.z = 0; }
  v.x = n.y * u.z - n.z * u.y; v.y = n.z * u.x - n.x * u.z; v.z = n.x * u.y - n.y * u.x; nrm (&v);
  u.x = v.y * n.z - v.z * n.y; u.y = v.z * n.x - v.x * n.z; u.z = v.x * n.y - v.y * n.x;
  ce.x = n.x * p->Distance; ce.y = n.y * p->Distance; ce.z = n.z * p->Distance;
  a.x = ce.x - big * u.x - big * v.x; a.y = ce.y - big * u.y - big * v.y; a.z = ce.z - big * u.z - big * v.z;
  b.x = ce.x + big * u.x - big * v.x; b.y = ce.y + big * u.y - big * v.y; b.z = ce.z + big * u.z - big * v.z;
  c.x = ce.x + big * u.x + big * v.x; c.y = ce.y + big * u.y + big * v.y; c.z = ce.z + big * u.z + big * v.z;
  d.x = ce.x - big * u.x + big * v.x; d.y = ce.y - big * u.y + big * v.y; d.z = ce.z - big * u.z + big * v.z;
  emit (&a, &b, &c, &n, &n, &n, col, 1);
  emit (&a, &c, &d, &n, &n, &n, col, 1);
  }

static int count_obj (o) OBJECT *o;
  {
  int n = 0;
  for (; o != NULL; o = o->Sibling)
    {
    n++;
    if (o->Methods == &CSG_Union_Methods || o->Methods == &CSG_Merge_Methods)
      n += count_obj (((CSG *) o)->Children);
    }
  return n;
  }

static void walk (o, inh)
OBJECT *o; TEXTURE *inh;
  {
  unsigned char col[3];
  for (; o != NULL; o = o->Sibling)
    {
    METHODS *m = o->Methods;
    colour_of (o->Texture != NULL ? o->Texture : inh, col);
    solid_fl = 2;
    if (m == &Sphere_Methods)
      sphere_mesh (NULL, ((SPHERE *) o)->Center.x, ((SPHERE *) o)->Center.y, ((SPHERE *) o)->Center.z, ((SPHERE *) o)->Radius, col);
    else if (m == &Ellipsoid_Methods)
      sphere_mesh (((SPHERE *) o)->Trans, ((SPHERE *) o)->Center.x, ((SPHERE *) o)->Center.y, ((SPHERE *) o)->Center.z, ((SPHERE *) o)->Radius, col);
    else if (m == &Box_Methods) box_mesh ((BOX *) o, col);
    else if (m == &Cone_Methods) { solid_fl = ((CONE *) o)->closed ? 2 : 0; cone_mesh ((CONE *) o, col); }
    else if (m == &Disc_Methods) { solid_fl = 0; disc_mesh ((DISC *) o, col); }
    else if (0) disc_mesh ((DISC *) o, col);
    else if (m == &Plane_Methods) { if (npl < 16) { pl_o[npl] = (PLANE *) o; memcpy (pl_c[npl], col, 3); npl++; } }
    else if (m == &Triangle_Methods)
      {
      TRIANGLE *t = (TRIANGLE *) o; solid_fl = 0;
      VECTOR n = t->Normal_Vector; nrm (&n);
      emit (&t->P1, &t->P2, &t->P3, &n, &n, &n, col, 0);
      }
    else if (m == &Smooth_Triangle_Methods)
      {
      SMOOTH_TRIANGLE *t = (SMOOTH_TRIANGLE *) o; solid_fl = 0;
      emit (&t->P1, &t->P2, &t->P3, &t->N1, &t->N2, &t->N3, col, 0);
      }
    else if (m == &CSG_Union_Methods || m == &CSG_Merge_Methods)
      walk (((CSG *) o)->Children, o->Texture != NULL ? o->Texture : inh);
    else skipped++;
    }
  }

int Export_Mesh (name)
char *name;
  {
  CAMERA *c = Frame.Camera;
  LIGHT_SOURCE *l;
  int nl = 0, i, no, pass;
  OBJECT *o;
  MT *t;
  VECTOR *cv[5];

  tri = (MT *) malloc ((long) MAXTRI * sizeof (MT));
  if (tri == NULL) return 0;
  no = count_obj (Frame.Objects);
  seg = no > 150 ? 6 : no > 40 ? 10 : no > 12 ? 14 : 18;
  if (seg & 1) seg++;
  ntri = 0; skipped = 0;
  npl = 0;
  walk (Frame.Objects, NULL);
  {   /* planes are cut to a square proportional to the scene */
  DBL e = 1.0, v;
  int k, j;
  for (k = 0; k < ntri; k++)
    for (j = 0; j < 3; j++)
      {
      v = fabs ((DBL) tri[k].p[j][0] / 65536.0); if (v > e) e = v;
      v = fabs ((DBL) tri[k].p[j][1] / 65536.0); if (v > e) e = v;
      v = fabs ((DBL) tri[k].p[j][2] / 65536.0); if (v > e) e = v;
      }
  v = fabs (c->Location.x); if (v > e) e = v;
  v = fabs (c->Location.y); if (v > e) e = v;
  v = fabs (c->Location.z); if (v > e) e = v;
  planebig = 30.0 * e + 50.0;
  solid_fl = 0;
  for (k = 0; k < npl; k++) plane_mesh (pl_o[k], pl_c[k]);
  }

  mf = fopen (name, "wb");
  if (mf == NULL) return 0;
  for (l = Frame.Light_Sources; l != NULL; l = l->Next_Light_Source) nl++;
  fputs ("PMSH", mf);
  ws (ntri); ws (nl);
  cv[0] = &c->Location; cv[1] = &c->Direction; cv[2] = &c->Up; cv[3] = &c->Right; cv[4] = &c->Sky;
  for (i = 0; i < 5; i++) { wl (fx (cv[i]->x)); wl (fx (cv[i]->y)); wl (fx (cv[i]->z)); }
  fputc ((int)(Frame.Background_Colour.Red * 255) & 255, mf);
  fputc ((int)(Frame.Background_Colour.Green * 255) & 255, mf);
  fputc ((int)(Frame.Background_Colour.Blue * 255) & 255, mf);
  fputc (0, mf);
  for (l = Frame.Light_Sources; l != NULL; l = l->Next_Light_Source)
    {
    wl (fx (l->Center.x)); wl (fx (l->Center.y)); wl (fx (l->Center.z));
    fputc ((int)(l->Colour.Red > 1 ? 255 : l->Colour.Red * 255), mf);
    fputc ((int)(l->Colour.Green > 1 ? 255 : l->Colour.Green * 255), mf);
    fputc ((int)(l->Colour.Blue > 1 ? 255 : l->Colour.Blue * 255), mf);
    fputc (0, mf);
    }
  for (pass = 1; pass >= 0; pass--)       /* planes (fl bit 0) first */
    for (i = 0; i < ntri; i++)
      {
      int k;
      t = &tri[i];
      if ((t->fl & 1) != pass) continue;
      for (k = 0; k < 3; k++) { wl (t->p[k][0]); wl (t->p[k][1]); wl (t->p[k][2]); }
      for (k = 0; k < 3; k++) { ws (t->n[k][0]); ws (t->n[k][1]); ws (t->n[k][2]); }
      fputc (t->r, mf); fputc (t->g, mf); fputc (t->b, mf); fputc (t->fl, mf);
      }
  fclose (mf);
  fprintf (stderr, "Mesh: %d triangles, %d lights, %d objects skipped\n", ntri, nl, skipped);
  free (tri);
  (void) o;
  return 1;
  }
