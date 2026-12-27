/* povparse.c - reads simple POV-Ray 2.2 scenes directly for POVVIEW.
 * Supported: camera, light_source, background, sphere, box, plane, cylinder,
 * cone, disc, triangle, smooth_triangle, union/merge, translate/scale/rotate,
 * color (red/green/blue or rgb<>), texture/pigment (first colour found).
 * Anything needing real POV-Ray (#declare, #include, #if, expressions...)
 * makes Parse_Scene() return 0 and the caller falls back to POV-Ray.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <ctype.h>

typedef struct { float x, y, z; } V3;
typedef struct { V3 p[3], n[3]; unsigned char r, g, b, fl; } Tri;
typedef struct { V3 p; float r, g, b; } Lgt;

extern Tri *tri; extern int ntri, nlgt; extern Lgt lg[8];
extern V3 loc, dir, up, rgt, sky; extern int bgr, bgg, bgb;

#define MAXTRI 7000
#define MAXPRIM 400
#define MAXKID 40

typedef struct { double m[3][3], t[3]; } Mx;
typedef struct
  {
  int type, nk, hascol, closed;
  double v[6][3], r[2];
  Mx M;
  unsigned char col[3];
  int kid[MAXKID];
  } Prim;
enum { P_SPH = 1, P_BOX, P_PLANE, P_CYL, P_CONE, P_DISC, P_TRI, P_STRI, P_UNION };

static char *src; static long sp, slen;
static int tt; static double tv; static char tid[48];     /* current token */
enum { T_END, T_NUM, T_ID, T_P };
static int bad = 0;
static Prim *pr; static int npr;
static int roots[MAXPRIM], nroots;
static int nplanes_skipped;

static void fail (void) { bad = 1; }

static void adv (void)
  {
  for (;;)
    {
    while (sp < slen && isspace ((unsigned char) src[sp])) sp++;
    if (sp + 1 < slen && src[sp] == '/' && src[sp+1] == '/') { while (sp < slen && src[sp] != '\n') sp++; continue; }
    if (sp + 1 < slen && src[sp] == '/' && src[sp+1] == '*') { sp += 2; while (sp + 1 < slen && !(src[sp] == '*' && src[sp+1] == '/')) sp++; sp += 2; continue; }
    break;
    }
  if (sp >= slen) { tt = T_END; return; }
  {
  char c = src[sp];
  if (isdigit ((unsigned char) c) || (c == '.' && sp + 1 < slen && isdigit ((unsigned char) src[sp+1])))
    {
    char *e; tv = strtod (src + sp, &e); sp = e - src; tt = T_NUM;
    if (sp < slen && (src[sp] == 'e' || src[sp] == 'E')) { }   /* strtod took it */
    return;
    }
  if (isalpha ((unsigned char) c) || c == '_')
    {
    int n = 0;
    while (sp < slen && (isalnum ((unsigned char) src[sp]) || src[sp] == '_')) { if (n < 47) tid[n++] = (char) tolower ((unsigned char) src[sp]); sp++; }
    tid[n] = 0; tt = T_ID; return;
    }
  if (c == '#') { fail (); sp++; tt = T_P; tv = '#'; return; }
  if (c == '"') { sp++; while (sp < slen && src[sp] != '"') sp++; sp++; tt = T_P; tv = '"'; return; }
  sp++; tt = T_P; tv = c;
  }
  }

static int isp (char c) { return tt == T_P && (int) tv == c; }
static int isid (const char *s) { return tt == T_ID && !strcmp (tid, s); }
static void expect (char c) { if (isp (c)) adv (); else fail (); }

static double num (void)
  {
  double s = 1, v;
  if (isp ('-')) { s = -1; adv (); } else if (isp ('+')) adv ();
  if (tt != T_NUM) { fail (); return 0; }
  v = tv; adv ();
  if (isp ('*') || isp ('/') || isp ('^')) fail ();       /* expression: needs POV-Ray */
  return s * v;
  }

static void vec (double *v)
  {
  if (isp ('<'))
    {
    adv (); v[0] = num (); if (isp (',')) adv ();
    v[1] = num (); if (isp (',')) adv ();
    v[2] = num (); if (isp (',')) adv ();
    expect ('>');
    if (isp ('*') || isp ('/')) fail ();
    }
  else { v[0] = v[1] = v[2] = num (); }
  }

/* named colours */
static int named (const char *n, double *c)
  {
  static const struct { const char *n; double r, g, b; } t[] = {
    {"red",1,0,0},{"green",0,1,0},{"blue",0,0,1},{"white",1,1,1},{"black",0,0,0},{"yellow",1,1,0},
    {"cyan",0,1,1},{"magenta",1,0,1},{"gray",.5,.5,.5},{"grey",.5,.5,.5},{"orange",1,.5,0},
    {"brown",.55,.27,.07},{"pink",1,.75,.8},{"gold",.8,.5,.2},{"silver",.75,.75,.75},{"navyblue",0,0,.5},
    {"skyblue",.5,.8,.9},{"forestgreen",.13,.55,.13},{"scarlet",.55,.09,.09},{"orchid",.85,.44,.84},
    {"violet",.5,0,.5},{"purple",.5,0,.5},{"lightgray",.75,.75,.75},{"lightgrey",.75,.75,.75},{"dimgray",.41,.41,.41},{"dimgrey",.41,.41,.41} };
  int i;
  for (i = 0; i < (int) (sizeof t / sizeof t[0]); i++)
    if (!strcmp (n, t[i].n)) { c[0] = t[i].r; c[1] = t[i].g; c[2] = t[i].b; return 1; }
  return 0;
  }

/* after the word color/colour */
static void colour (double *c)
  {
  c[0] = c[1] = c[2] = 0;
  if (isid ("rgb") || isid ("rgbf") || isid ("rgbt") || isid ("rgbft"))
    {
    int n = tid[3] == 'f' && tid[4] == 't' ? 5 : (tid[3] ? 4 : 3);
    double v[5]; int i;
    adv ();
    if (isp ('<')) { adv (); for (i = 0; i < n; i++) { v[i] = num (); if (isp (',')) adv (); } expect ('>'); }
    else fail ();
    c[0] = v[0]; c[1] = v[1]; c[2] = v[2];
    return;
    }
  if (isp ('<'))
    {
    double v[3]; vec (v); c[0] = v[0]; c[1] = v[1]; c[2] = v[2]; return;
    }
  while (isid ("red") || isid ("green") || isid ("blue") || isid ("filter") || isid ("transmit") || isid ("alpha"))
    {
    int w = isid ("red") ? 0 : isid ("green") ? 1 : isid ("blue") ? 2 : 3;
    adv (); { double v = num (); if (w < 3) c[w] = v; }
    }
  if (tt == T_ID && named (tid, c)) { adv (); return; }
  }

/* skip a { } block (current token is '{') */
static void skip_block (void)
  {
  int d = 0;
  do { if (isp ('{')) d++; else if (isp ('}')) d--; else if (tt == T_END) { fail (); return; } adv (); } while (d > 0);
  }

/* scan a block for the first colour (texture / pigment) */
static void scan_colour_block (unsigned char *col, int *has)
  {
  int d = 0;
  do
    {
    if (isp ('{')) { d++; adv (); }
    else if (isp ('}')) { d--; adv (); }
    else if (tt == T_END) { fail (); return; }
    else if (isid ("color") || isid ("colour") || isid ("rgb") || isid ("rgbf") || isid ("rgbt"))
      {
      double c[3];
      if (tid[0] == 'c') adv ();
      colour (c);
      if (!*has)
        { int i; for (i = 0; i < 3; i++) { double v = c[i] < 0 ? 0 : c[i] > 1 ? 1 : c[i]; col[i] = (unsigned char) (v * 255); } *has = 1; }
      }
    else if (isid ("finish") || isid ("normal") || isid ("halo")) { adv (); if (isp ('{')) skip_block (); }
    else adv ();
    } while (d > 0 && !bad);
  }

static void m_id (Mx *a) { memset (a, 0, sizeof *a); a->m[0][0] = a->m[1][1] = a->m[2][2] = 1; }
/* a then b */
static Mx m_then (Mx a, Mx b)
  {
  Mx r; int i, j, k;
  for (i = 0; i < 3; i++)
    {
    for (j = 0; j < 3; j++) { r.m[i][j] = 0; for (k = 0; k < 3; k++) r.m[i][j] += b.m[i][k] * a.m[k][j]; }
    r.t[i] = b.t[i]; for (k = 0; k < 3; k++) r.t[i] += b.m[i][k] * a.t[k];
    }
  return r;
  }
static Mx m_translate (double *d) { Mx r; m_id (&r); r.t[0] = d[0]; r.t[1] = d[1]; r.t[2] = d[2]; return r; }
static Mx m_scale (double *s) { Mx r; m_id (&r); r.m[0][0] = s[0]; r.m[1][1] = s[1]; r.m[2][2] = s[2]; return r; }
static Mx m_rotate (double *a)
  {
  Mx r, t; double c, s;
  m_id (&r);
  c = cos (a[0] * 0.017453292519943); s = sin (a[0] * 0.017453292519943);
  m_id (&t); t.m[1][1] = c; t.m[1][2] = -s; t.m[2][1] = s; t.m[2][2] = c; r = m_then (r, t);
  c = cos (a[1] * 0.017453292519943); s = sin (a[1] * 0.017453292519943);
  m_id (&t); t.m[0][0] = c; t.m[0][2] = s; t.m[2][0] = -s; t.m[2][2] = c; r = m_then (r, t);
  c = cos (a[2] * 0.017453292519943); s = sin (a[2] * 0.017453292519943);
  m_id (&t); t.m[0][0] = c; t.m[0][1] = -s; t.m[1][0] = s; t.m[1][1] = c; r = m_then (r, t);
  return r;
  }

static int parse_object (int type);

/* modifiers and children until the closing brace */
static void modifiers (int idx)
  {
  Prim *p = &pr[idx];
  while (!isp ('}') && tt != T_END && !bad)
    {
    double d[3];
    if (isid ("translate")) { adv (); vec (d); p->M = m_then (p->M, m_translate (d)); }
    else if (isid ("scale")) { adv (); vec (d); p->M = m_then (p->M, m_scale (d)); }
    else if (isid ("rotate")) { adv (); vec (d); p->M = m_then (p->M, m_rotate (d)); }
    else if (isid ("texture") || isid ("pigment"))
      { adv (); if (isp ('{')) scan_colour_block (p->col, &p->hascol); else fail (); }
    else if (isid ("color") || isid ("colour"))
      { double c[3]; int i; adv (); colour (c); for (i = 0; i < 3; i++) { double v = c[i] < 0 ? 0 : c[i] > 1 ? 1 : c[i]; p->col[i] = (unsigned char) (v * 255); } p->hascol = 1; }
    else if (isid ("finish") || isid ("normal") || isid ("bounded_by") || isid ("clipped_by") || isid ("halo") || isid ("interior") || isid ("material"))
      { adv (); if (isp ('{')) skip_block (); }
    else if (isid ("union") || isid ("merge") || isid ("sphere") || isid ("box") || isid ("plane") || isid ("cylinder") ||
             isid ("cone") || isid ("disc") || isid ("triangle") || isid ("smooth_triangle") || isid ("intersection") ||
             isid ("difference") || isid ("blob") || isid ("quadric") || isid ("poly") || isid ("cubic") || isid ("quartic") ||
             isid ("height_field") || isid ("bicubic_patch") || isid ("object") || isid ("light_source"))
      {
      if (p->type == P_UNION)
        {
        int k = parse_object (-1);
        if (k >= 0 && p->nk < MAXKID) p->kid[p->nk++] = k;
        }
      else fail ();
      }
    else if (tt == T_ID) adv ();                      /* no_shadow, hollow, inverse ... */
    else adv ();
    }
  }

static int new_prim (int type)
  {
  Prim *p;
  if (npr >= MAXPRIM) { fail (); return -1; }
  p = &pr[npr]; memset (p, 0, sizeof *p); p->type = type; m_id (&p->M); p->closed = 1;
  return npr++;
  }

/* current token is the object keyword ; returns the primitive index or -1 if skipped */
static int parse_object (int unused)
  {
  int type = 0, idx;
  Prim *p;
  (void) unused;
  if (isid ("sphere")) type = P_SPH; else if (isid ("box")) type = P_BOX; else if (isid ("plane")) type = P_PLANE;
  else if (isid ("cylinder")) type = P_CYL; else if (isid ("cone")) type = P_CONE; else if (isid ("disc")) type = P_DISC;
  else if (isid ("triangle")) type = P_TRI; else if (isid ("smooth_triangle")) type = P_STRI;
  else if (isid ("union") || isid ("merge")) type = P_UNION;
  adv ();
  if (!isp ('{')) { fail (); return -1; }
  if (!type) { skip_block (); nplanes_skipped++; return -1; }     /* csg / blob / ... : not drawn */
  idx = new_prim (type); if (idx < 0) return -1;
  p = &pr[idx];
  adv ();                                    /* past '{' */
  switch (type)
    {
    case P_SPH: vec (p->v[0]); if (isp (',')) adv (); p->r[0] = num (); break;
    case P_BOX: vec (p->v[0]); if (isp (',')) adv (); vec (p->v[1]); break;
    case P_PLANE: vec (p->v[0]); if (isp (',')) adv (); p->r[0] = num (); break;
    case P_CYL: vec (p->v[0]); if (isp (',')) adv (); vec (p->v[1]); if (isp (',')) adv (); p->r[0] = num (); p->r[1] = p->r[0];
      if (isid ("open")) { p->closed = 0; adv (); } break;
    case P_CONE: vec (p->v[0]); if (isp (',')) adv (); p->r[0] = num (); if (isp (',')) adv (); vec (p->v[1]); if (isp (',')) adv (); p->r[1] = num ();
      if (isid ("open")) { p->closed = 0; adv (); } break;
    case P_DISC: vec (p->v[0]); if (isp (',')) adv (); vec (p->v[1]); if (isp (',')) adv (); p->r[0] = num (); if (isp (',')) { adv (); p->r[1] = num (); } break;
    case P_TRI: vec (p->v[0]); if (isp (',')) adv (); vec (p->v[1]); if (isp (',')) adv (); vec (p->v[2]); break;
    case P_STRI: { int i; for (i = 0; i < 6; i++) { vec (p->v[i]); if (isp (',')) adv (); } } break;
    default: break;
    }
  if (bad) return -1;
  modifiers (idx);
  if (isp ('}')) adv (); else fail ();
  return idx;
  }

/* ------------------------------------------------------------------ */
static int ntr_;
static int seg;
static Tri *out;

static void tp (const Mx *M, const double *in, V3 *o)
  {
  o->x = (float) (M->m[0][0] * in[0] + M->m[0][1] * in[1] + M->m[0][2] * in[2] + M->t[0]);
  o->y = (float) (M->m[1][0] * in[0] + M->m[1][1] * in[1] + M->m[1][2] * in[2] + M->t[1]);
  o->z = (float) (M->m[2][0] * in[0] + M->m[2][1] * in[1] + M->m[2][2] * in[2] + M->t[2]);
  }

/* normals : inverse transpose of the 3x3 part (cofactor matrix) */
static void tn (const Mx *M, const double *n, V3 *o)
  {
  const double (*a)[3] = M->m;
  double c[3][3], x, y, z, l;
  c[0][0] = a[1][1] * a[2][2] - a[1][2] * a[2][1]; c[0][1] = a[1][2] * a[2][0] - a[1][0] * a[2][2]; c[0][2] = a[1][0] * a[2][1] - a[1][1] * a[2][0];
  c[1][0] = a[0][2] * a[2][1] - a[0][1] * a[2][2]; c[1][1] = a[0][0] * a[2][2] - a[0][2] * a[2][0]; c[1][2] = a[0][1] * a[2][0] - a[0][0] * a[2][1];
  c[2][0] = a[0][1] * a[1][2] - a[0][2] * a[1][1]; c[2][1] = a[0][2] * a[1][0] - a[0][0] * a[1][2]; c[2][2] = a[0][0] * a[1][1] - a[0][1] * a[1][0];
  x = c[0][0] * n[0] + c[0][1] * n[1] + c[0][2] * n[2];
  y = c[1][0] * n[0] + c[1][1] * n[1] + c[1][2] * n[2];
  z = c[2][0] * n[0] + c[2][1] * n[1] + c[2][2] * n[2];
  l = sqrt (x * x + y * y + z * z); if (l < 1e-12) l = 1;
  o->x = (float) (x / l); o->y = (float) (y / l); o->z = (float) (z / l);
  }

static void emit (const Mx *M, double *a, double *b, double *c, double *na, double *nb, double *nc, const unsigned char *col, int fl)
  {
  Tri *t;
  if (ntr_ >= MAXTRI) return;
  t = &out[ntr_++];
  tp (M, a, &t->p[0]); tp (M, b, &t->p[1]); tp (M, c, &t->p[2]);
  tn (M, na, &t->n[0]); tn (M, nb, &t->n[1]); tn (M, nc, &t->n[2]);
  t->r = col[0]; t->g = col[1]; t->b = col[2]; t->fl = (unsigned char) fl;
  }

static void unitv (double *v) { double l = sqrt (v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (l < 1e-12) l = 1; v[0] /= l; v[1] /= l; v[2] /= l; }
static void cross3 (const double *a, const double *b, double *r) { r[0] = a[1] * b[2] - a[2] * b[1]; r[1] = a[2] * b[0] - a[0] * b[2]; r[2] = a[0] * b[1] - a[1] * b[0]; }

static void sphere_t (const Mx *M, const double *c, double rad, const unsigned char *col)
  {
  int i, j, nu = seg, nv = seg / 2;
  for (j = 0; j < nv; j++)
    for (i = 0; i < nu; i++)
      {
      double a0 = 6.2831853 * i / nu, a1 = 6.2831853 * (i + 1) / nu, b0 = 3.1415927 * j / nv - 1.5707963, b1 = 3.1415927 * (j + 1) / nv - 1.5707963;
      double n[4][3], p[4][3]; int k;
      n[0][0] = cos (b0) * cos (a0); n[0][1] = cos (b0) * sin (a0); n[0][2] = sin (b0);
      n[1][0] = cos (b0) * cos (a1); n[1][1] = cos (b0) * sin (a1); n[1][2] = sin (b0);
      n[2][0] = cos (b1) * cos (a1); n[2][1] = cos (b1) * sin (a1); n[2][2] = sin (b1);
      n[3][0] = cos (b1) * cos (a0); n[3][1] = cos (b1) * sin (a0); n[3][2] = sin (b1);
      for (k = 0; k < 4; k++) { p[k][0] = c[0] + rad * n[k][0]; p[k][1] = c[1] + rad * n[k][1]; p[k][2] = c[2] + rad * n[k][2]; }
      if (j > 0) emit (M, p[0], p[1], p[2], n[0], n[1], n[2], col, 2);
      if (j < nv - 1) emit (M, p[0], p[2], p[3], n[0], n[2], n[3], col, 2);
      }
  }

static void box_t (const Mx *M, const double *lo, const double *hi, const unsigned char *col)
  {
  double p[8][3], n[3]; int i;
  static const int f[6][4] = { {0,1,3,2}, {4,6,7,5}, {0,4,5,1}, {2,3,7,6}, {0,2,6,4}, {1,5,7,3} };
  static const double nn[6][3] = { {0,0,-1}, {0,0,1}, {0,-1,0}, {0,1,0}, {-1,0,0}, {1,0,0} };
  for (i = 0; i < 8; i++) { p[i][0] = (i & 1) ? hi[0] : lo[0]; p[i][1] = (i & 2) ? hi[1] : lo[1]; p[i][2] = (i & 4) ? hi[2] : lo[2]; }
  for (i = 0; i < 6; i++)
    {
    n[0] = nn[i][0]; n[1] = nn[i][1]; n[2] = nn[i][2];
    emit (M, p[f[i][0]], p[f[i][1]], p[f[i][2]], n, n, n, col, 2);
    emit (M, p[f[i][0]], p[f[i][2]], p[f[i][3]], n, n, n, col, 2);
    }
  }

/* cylinder / cone between base b (radius rb) and apex a (radius ra) */
static void cone_t (const Mx *M, const double *b, double rb, const double *a, double ra, int closed, const unsigned char *col)
  {
  double ax[3], u[3], v[3], tmp[3], h; int i, fl = closed ? 2 : 0;
  ax[0] = a[0] - b[0]; ax[1] = a[1] - b[1]; ax[2] = a[2] - b[2];
  h = sqrt (ax[0] * ax[0] + ax[1] * ax[1] + ax[2] * ax[2]); if (h < 1e-9) return;
  unitv (ax);
  tmp[0] = fabs (ax[0]) < 0.9 ? 1 : 0; tmp[1] = fabs (ax[0]) < 0.9 ? 0 : 1; tmp[2] = 0;
  cross3 (ax, tmp, v); unitv (v); cross3 (v, ax, u); unitv (u);
  for (i = 0; i < seg; i++)
    {
    double a0 = 6.2831853 * i / seg, a1 = 6.2831853 * (i + 1) / seg;
    double r0[3], r1[3], p0[3], p1[3], p2[3], p3[3], n0[3], n1[3], ce[3], nz[3]; int k;
    double slope = (rb - ra) / h;
    for (k = 0; k < 3; k++)
      {
      r0[k] = cos (a0) * u[k] + sin (a0) * v[k]; r1[k] = cos (a1) * u[k] + sin (a1) * v[k];
      p0[k] = b[k] + rb * r0[k]; p1[k] = b[k] + rb * r1[k]; p2[k] = a[k] + ra * r1[k]; p3[k] = a[k] + ra * r0[k];
      n0[k] = r0[k] + ax[k] * slope; n1[k] = r1[k] + ax[k] * slope;
      }
    unitv (n0); unitv (n1);
    if (rb > 1e-6) emit (M, p0, p1, p2, n0, n1, n1, col, fl);
    if (ra > 1e-6 || rb <= 1e-6) emit (M, p0, p2, p3, n0, n1, n0, col, fl);
    if (closed)
      {
      for (k = 0; k < 3; k++) { ce[k] = a[k]; nz[k] = ax[k]; }
      if (ra > 1e-6) emit (M, ce, p2, p3, nz, nz, nz, col, fl);
      for (k = 0; k < 3; k++) { ce[k] = b[k]; nz[k] = -ax[k]; }
      if (rb > 1e-6) emit (M, ce, p1, p0, nz, nz, nz, col, fl);
      }
    }
  }

static void disc_t (const Mx *M, const double *c, const double *nrm, double rad, const unsigned char *col)
  {
  double n[3], u[3], v[3], tmp[3]; int i;
  n[0] = nrm[0]; n[1] = nrm[1]; n[2] = nrm[2]; unitv (n);
  tmp[0] = fabs (n[0]) < 0.9 ? 1 : 0; tmp[1] = fabs (n[0]) < 0.9 ? 0 : 1; tmp[2] = 0;
  cross3 (n, tmp, v); unitv (v); cross3 (v, n, u); unitv (u);
  for (i = 0; i < seg; i++)
    {
    double a0 = 6.2831853 * i / seg, a1 = 6.2831853 * (i + 1) / seg, p0[3], p1[3]; int k;
    for (k = 0; k < 3; k++) { p0[k] = c[k] + rad * (cos (a0) * u[k] + sin (a0) * v[k]); p1[k] = c[k] + rad * (cos (a1) * u[k] + sin (a1) * v[k]); }
    emit (M, (double *) c, p0, p1, n, n, n, col, 0);
    }
  }

static int has_planes = 0;
static struct { double p[3], n[3]; unsigned char c[3]; } pln[16]; static int npln;

static void tess (int idx, Mx parent, const unsigned char *inh)
  {
  Prim *p = &pr[idx];
  Mx M = m_then (p->M, parent);
  const unsigned char *col = p->hascol ? p->col : inh;
  double n[3];
  switch (p->type)
    {
    case P_SPH: sphere_t (&M, p->v[0], p->r[0], col); break;
    case P_BOX: { double lo[3], hi[3]; int i; for (i = 0; i < 3; i++) { lo[i] = p->v[0][i] < p->v[1][i] ? p->v[0][i] : p->v[1][i]; hi[i] = p->v[0][i] < p->v[1][i] ? p->v[1][i] : p->v[0][i]; } box_t (&M, lo, hi, col); } break;
    case P_CYL: cone_t (&M, p->v[0], p->r[0], p->v[1], p->r[0], p->closed, col); break;
    case P_CONE: cone_t (&M, p->v[0], p->r[0], p->v[1], p->r[1], p->closed, col); break;
    case P_DISC: disc_t (&M, p->v[0], p->v[1], p->r[0], col); break;
    case P_TRI:
      { double e1[3], e2[3]; int i; for (i = 0; i < 3; i++) { e1[i] = p->v[1][i] - p->v[0][i]; e2[i] = p->v[2][i] - p->v[0][i]; }
      cross3 (e1, e2, n); unitv (n); emit (&M, p->v[0], p->v[1], p->v[2], n, n, n, col, 0); } break;
    case P_STRI: emit (&M, p->v[0], p->v[2], p->v[4], p->v[1], p->v[3], p->v[5], col, 0); break;
    case P_PLANE:
      if (npln < 16)
        {
        double q[3], l2 = p->v[0][0] * p->v[0][0] + p->v[0][1] * p->v[0][1] + p->v[0][2] * p->v[0][2]; V3 a, b;
        if (l2 < 1e-12) break;
        q[0] = p->v[0][0] * p->r[0] / l2; q[1] = p->v[0][1] * p->r[0] / l2; q[2] = p->v[0][2] * p->r[0] / l2;
        tp (&M, q, &a); tn (&M, p->v[0], &b);
        pln[npln].p[0] = a.x; pln[npln].p[1] = a.y; pln[npln].p[2] = a.z;
        pln[npln].n[0] = b.x; pln[npln].n[1] = b.y; pln[npln].n[2] = b.z;
        memcpy (pln[npln].c, col, 3); npln++;
        }
      break;
    case P_UNION: { int k; for (k = 0; k < p->nk; k++) tess (p->kid[k], M, col); } break;
    }
  }

static int count_prims (int idx) { int k, n = 1; for (k = 0; k < pr[idx].nk; k++) n += count_prims (pr[idx].kid[k]); return n; }

/* ------------------------------------------------------------------ */
static double clen (V3 a) { return sqrt ((double) a.x * a.x + (double) a.y * a.y + (double) a.z * a.z); }
static V3 mk (double x, double y, double z) { V3 v; v.x = (float) x; v.y = (float) y; v.z = (float) z; return v; }

static void camera_block (void)
  {
  double L[3] = {0,0,0}, D[3] = {0,0,1}, U[3] = {0,1,0}, R[3] = {1.33333,0,0}, S[3] = {0,1,0}, la[3] = {0,0,0}, ang = 0, d[3];
  int has_la = 0, i;
  double lr, lu, ld;
  adv (); if (!isp ('{')) { fail (); return; } adv ();
  while (!isp ('}') && tt != T_END && !bad)
    {
    if (isid ("location")) { adv (); vec (L); }
    else if (isid ("direction")) { adv (); vec (D); }
    else if (isid ("up")) { adv (); vec (U); }
    else if (isid ("right")) { adv (); vec (R); }
    else if (isid ("sky")) { adv (); vec (S); }
    else if (isid ("angle")) { adv (); ang = num (); }
    else if (isid ("look_at"))
      {
      adv (); vec (la); has_la = 1;
      lr = sqrt (R[0]*R[0] + R[1]*R[1] + R[2]*R[2]); lu = sqrt (U[0]*U[0] + U[1]*U[1] + U[2]*U[2]); ld = sqrt (D[0]*D[0] + D[1]*D[1] + D[2]*D[2]);
      for (i = 0; i < 3; i++) d[i] = la[i] - L[i];
      unitv (d); { double rr[3], uu[3], ss[3]; for (i = 0; i < 3; i++) ss[i] = S[i]; cross3 (ss, d, rr); unitv (rr); cross3 (d, rr, uu); unitv (uu);
        for (i = 0; i < 3; i++) { D[i] = d[i] * ld; R[i] = rr[i] * lr; U[i] = uu[i] * lu; } }
      }
    else if (isid ("translate")) { double t[3]; adv (); vec (t); for (i = 0; i < 3; i++) L[i] += t[i]; }
    else if (isid ("rotate"))
      { double a[3]; Mx m; adv (); vec (a); m = m_rotate (a);
        { double *vs[4]; int k; vs[0] = L; vs[1] = D; vs[2] = U; vs[3] = R;
          for (k = 0; k < 4; k++) { double o[3]; int q; for (q = 0; q < 3; q++) o[q] = m.m[q][0] * vs[k][0] + m.m[q][1] * vs[k][1] + m.m[q][2] * vs[k][2]; vs[k][0] = o[0]; vs[k][1] = o[1]; vs[k][2] = o[2]; } } }
    else adv ();
    }
  if (isp ('}')) adv ();
  if (ang > 0.0 && ang < 179.0)
    {
    double lrr = sqrt (R[0]*R[0] + R[1]*R[1] + R[2]*R[2]), ldd = sqrt (D[0]*D[0] + D[1]*D[1] + D[2]*D[2]);
    for (i = 0; i < 3; i++) D[i] = D[i] / ldd * (0.5 * lrr / tan (ang * 0.0087266463));
    }
  loc = mk (L[0], L[1], L[2]); dir = mk (D[0], D[1], D[2]); up = mk (U[0], U[1], U[2]); rgt = mk (R[0], R[1], R[2]); sky = mk (S[0], S[1], S[2]);
  (void) has_la; (void) clen;
  }

/* returns 1 when the scene could be read completely */
int Parse_Scene (const char *name)
  {
  FILE *f = fopen (name, "rb");
  int i, nprim_total = 0;
  unsigned char white[3] = { 200, 200, 200 };
  double bgc[3] = {0,0,0};
  Tri *A; Mx I;
  if (!f) return 0;
  fseek (f, 0, SEEK_END); slen = ftell (f); fseek (f, 0, SEEK_SET);
  src = malloc (slen + 2);
  if (!src || fread (src, 1, slen, f) != slen) { fclose (f); return 0; }
  fclose (f);
  pr = malloc ((long) MAXPRIM * sizeof (Prim));
  if (!pr) return 0;
  sp = 0; npr = 0; nroots = 0; bad = 0; nlgt = 0; nplanes_skipped = 0;
  loc = mk (0, 0, 0); dir = mk (0, 0, 1); up = mk (0, 1, 0); rgt = mk (1.33333, 0, 0); sky = mk (0, 1, 0);
  adv ();
  while (tt != T_END && !bad)
    {
    if (isid ("camera")) camera_block ();
    else if (isid ("light_source"))
      {
      double c[3] = {1,1,1}, pos[3]; unsigned char cc[3]; int has = 0;
      adv (); if (!isp ('{')) { fail (); break; } adv ();
      vec (pos);
      { int d = 1; while (d > 0 && !bad)
        {
        if (isp ('{')) { d++; adv (); } else if (isp ('}')) { d--; adv (); } else if (tt == T_END) fail ();
        else if (isid ("color") || isid ("colour")) { adv (); colour (c); has = 1; } else adv ();
        } }
      (void) cc; (void) has;
      if (nlgt < 8) { lg[nlgt].p = mk (pos[0], pos[1], pos[2]); lg[nlgt].r = (float) c[0]; lg[nlgt].g = (float) c[1]; lg[nlgt].b = (float) c[2]; nlgt++; }
      }
    else if (isid ("background"))
      { unsigned char t[3]; int has = 0; adv (); if (isp ('{')) { scan_colour_block (t, &has); if (has) { bgc[0] = t[0] / 255.0; bgc[1] = t[1] / 255.0; bgc[2] = t[2] / 255.0; } } else fail (); }
    else if (isid ("global_settings") || isid ("fog") || isid ("atmosphere") || isid ("rainbow") || isid ("sky_sphere"))
      { adv (); if (isp ('{')) skip_block (); else fail (); }
    else if (isid ("sphere") || isid ("box") || isid ("plane") || isid ("cylinder") || isid ("cone") || isid ("disc") ||
             isid ("triangle") || isid ("smooth_triangle") || isid ("union") || isid ("merge") || isid ("intersection") ||
             isid ("difference") || isid ("blob") || isid ("quadric") || isid ("poly") || isid ("cubic") || isid ("quartic") ||
             isid ("height_field") || isid ("bicubic_patch"))
      { int k = parse_object (-1); if (k >= 0 && nroots < MAXPRIM) roots[nroots++] = k; }
    else if (isid ("declare") || isid ("include") || isid ("local") || isid ("macro") || isid ("object") || isid ("if") || isid ("while")) fail ();
    else adv ();
    }
  free (src);
  if (bad) { free (pr); return 0; }
  for (i = 0; i < nroots; i++) nprim_total += count_prims (roots[i]);
  seg = nprim_total > 150 ? 6 : nprim_total > 40 ? 10 : nprim_total > 12 ? 14 : 18;
  A = malloc ((long) MAXTRI * sizeof (Tri));
  if (!A) { free (pr); return 0; }
  out = A; ntr_ = 0; npln = 0; m_id (&I);
  for (i = 0; i < nroots; i++) tess (roots[i], I, white);
  /* planes first, as a square proportional to the scene */
  {
  double e = 1.0, v; int k, j, np0 = ntr_;
  double cen[3] = { loc.x, loc.y, loc.z };
  for (k = 0; k < ntr_; k++)
    for (j = 0; j < 3; j++)
      {
      v = fabs (A[k].p[j].x); if (v > e) e = v; v = fabs (A[k].p[j].y); if (v > e) e = v; v = fabs (A[k].p[j].z); if (v > e) e = v;
      }
  v = fabs (loc.x); if (v > e) e = v; v = fabs (loc.y); if (v > e) e = v; v = fabs (loc.z); if (v > e) e = v;
  tri = malloc ((long) (ntr_ + 2 * npln + 1) * sizeof (Tri));
  if (!tri) { free (A); free (pr); return 0; }
  ntri = 0;
  for (k = 0; k < npln; k++)
    {
    double n[3], u[3], w[3], tmp[3], big = 30.0 * e + 50.0, c[3], dd; Tri *t;
    n[0] = pln[k].n[0]; n[1] = pln[k].n[1]; n[2] = pln[k].n[2]; unitv (n);
    dd = (cen[0] - pln[k].p[0]) * n[0] + (cen[1] - pln[k].p[1]) * n[1] + (cen[2] - pln[k].p[2]) * n[2];
    for (j = 0; j < 3; j++) c[j] = cen[j] - dd * n[j];
    tmp[0] = fabs (n[1]) < 0.9 ? 0 : 1; tmp[1] = fabs (n[1]) < 0.9 ? 1 : 0; tmp[2] = 0;
    cross3 (n, tmp, w); unitv (w); cross3 (w, n, u); unitv (u);
    for (j = 0; j < 2; j++)
      {
      static const int q[2][3] = { {0,1,2}, {0,2,3} };
      static const double sx[4] = {-1, 1, 1, -1}, sy[4] = {-1, -1, 1, 1};
      int m, c3;
      t = &tri[ntri++];
      for (m = 0; m < 3; m++)
        {
        c3 = q[j][m];
        t->p[m] = mk (c[0] + big * (sx[c3] * u[0] + sy[c3] * w[0]), c[1] + big * (sx[c3] * u[1] + sy[c3] * w[1]), c[2] + big * (sx[c3] * u[2] + sy[c3] * w[2]));
        t->n[m] = mk (n[0], n[1], n[2]);
        }
      t->r = pln[k].c[0]; t->g = pln[k].c[1]; t->b = pln[k].c[2]; t->fl = 1;
      }
    }
  memcpy (tri + ntri, A, (long) np0 * sizeof (Tri)); ntri += np0;
  }
  free (A); free (pr);
  bgr = (int) (bgc[0] * 255); bgg = (int) (bgc[1] * 255); bgb = (int) (bgc[2] * 255);
  return ntri > 0;
  }
