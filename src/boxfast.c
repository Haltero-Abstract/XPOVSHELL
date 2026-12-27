/****************************************************************************
*                boxfast.c
*
*  POV-Ray 2.2 / Atari Falcon 030 : fast boxes.   IMAGE BIT FOR BIT IDENTICAL.
*
*  The original code transforms the ray (18 FPU multiplications, 15 additions)
*  again for EVERY box, even when all the boxes of a union share the same
*  rotate/scale/translate.  Here:
*
*   1. Identical TRANSFORMs are shared after parsing, and the transformed ray
*      is cached: one transformation per ray instead of one per box.
*   2. A union of boxes gets a table of 16 bit integers.  A conservative
*      integer test (muls.w, no FPU) discards the boxes the line of the ray
*      cannot touch; only the others get the exact test in doubles.
*   3. A bounding box is first tested as a sphere, in world space.
*   4. No intersection stack for bounding boxes, no useless calls.
*
*  Filters 2 and 3 only ever discard certain misses; every value written in a
*  picture still comes from the original formulas, in the original order.
*
*  Replaces Intersect_Boxx and All_Box_Intersections (boxes.c), Ray_In_Bounds
*  and Intersection (objects.c), Determine_Apparent_Colour (lighting.c, whose
*  original is kept as Old_Shade), all under #ifdef BOXFAST.
*  BoxFast_Init must be called once the scene is parsed and the camera known.
*
*  Modified and unofficial version of POV-Ray 2.2, see POVLEGAL.DOC.
*****************************************************************************/
#include <math.h>
#include "frame.h"
#include "vector.h"
#include "povproto.h"
#include "boxfast.h"

extern FRAME Frame;
extern METHODS Box_Methods, Sphere_Methods, Plane_Methods, Light_Source_Methods;
extern METHODS CSG_Union_Methods, CSG_Merge_Methods, CSG_Intersection_Methods;
extern long Ray_Box_Tests, Ray_Box_Tests_Succeeded, Ray_Sphere_Tests;
extern long Bounding_Region_Tests, Bounding_Region_Tests_Succeeded;
extern int  Trace_Level;
#define MALLOC malloc

#define fabs __builtin_fabs
#define sqrt_ __builtin_sqrt
#define EPS            1.0e-5       /* EPSILON of the original           */
#define BOX_TOLERANCE  1.0e-3
#define MAX_DIST       1.0e7
#define MIN_GROUP      3            /* boxes needed to build a table     */
#define MAX_GROUP      200          /* children of one union, at most    */
#define Q_COORD        8000.0       /* box coordinates : +-8000          */
#define Q_DIR          16383.0      /* ray direction   : +-16383         */
#define Q_ERR          20000L       /* rounding budget of the products   */
#define Q_FAR          6.0e8        /* beyond: no box of the table can be hit */

/* One child of a union ---------------------------------------------------- */
typedef struct
  {
  OBJECT *Obj;
  short  Simple;                    /* box, no bound, no clip, group Trans */
  } ENTRY;

/* The box corners to test, for one octant of ray directions.  With d the
   direction and m the moment of the line, "x dz - z dx - my" keeps the same
   sign on the 4 corners seen from above when the line passes beside; the sign
   of dx, dy, dz tells which corner gives the minimum and the maximum. */
typedef struct { short yn[2], yx[2], zn[2], zx[2], xn[2], xx[2]; } QBOX;

/* Pixels an object can cover; Obj = 0: unknown ---------------------------- */
typedef struct { OBJECT *Obj; short x0, y0, x1, y1; } RECT;

typedef struct
  {
  int    n, Simple, All_Simple;
  TRANSFORM *Trans;
  DBL    Gx, Gy, Gz, Scale;
  VECTOR Hull[2];                   /* box around all the simple ones    */
  ENTRY  *e;
  QBOX   *q[8];                     /* one table per octant */
  RECT   *r;
  } GROUP;

/* METHODS + private data: Object->Methods points to one of these ---------- */
typedef struct
  {
  METHODS M;
  GROUP   *Group;                   /* union of boxes                    */
  VECTOR  Centre;                   /* bounding box: sphere around it    */
  DBL     Radius2;
  long    Key[6];                   /* last ray origin, and for it :     */
  DBL     ox, oy, oz, c;            /* Centre - origin, |.|^2 - Radius2  */
  RECT    Rect;
  } XMETHODS;

#define N_RECT 64
#define RECT_OF(o) (&Rect_Table[((unsigned long) (o) >> 4) & (N_RECT - 1)])
static RECT Rect_Table[N_RECT];     /* spheres and boxes of the main list */
static RAY  *Pix_Ray = 0;           /* last camera ray, and its pixel    */
static long Pix_X, Pix_Y;
static int  Rects = 0;
static RAY  *Empty_Ray = 0;         /* this ray can only hit planes      */
#define OUTSIDE(r) ((short) px < (r)->x0 || (short) px > (r)->x1 \
                    || (short) py < (r)->y0 || (short) py > (r)->y1)

/* The last transformed ray ------------------------------------------------- */
static struct
  {
  TRANSFORM *Trans;                 /* NULL: nothing cached              */
  long   Key[12];                   /* Initial + Direction, raw bits     */
  VECTOR P, D;
  GROUP  *Group;                    /* group the integers belong to      */
  int    State;                     /* 0 all miss, 1 filter, 2 no filter */
  short  dx, dy, dz;
  long   mx, my, mz;
  } C;

int Ray_In_Bounds (RAY *, OBJECT *);
static int Bound_All (OBJECT *, RAY *, ISTACK *);
static int Group_All (OBJECT *, RAY *, ISTACK *);

/* ------------------------------------------------------------------------ */

static __attribute__ ((noinline)) void Set_Ray (RAY *Ray, TRANSFORM *Trans)
  {
  const long *r = (const long *) Ray;
  long *k = C.Key;
  DBL x, y, z;

  if (C.Trans == Trans && r[1] == k[1] && r[7] == k[7] && r[3] == k[3]
      && r[9] == k[9] && r[5] == k[5] && r[11] == k[11] && r[0] == k[0]
      && r[2] == k[2] && r[4] == k[4] && r[6] == k[6] && r[8] == k[8]
      && r[10] == k[10])
    return;

  C.Group = 0;
  k[6] = r[6]; k[7] = r[7]; k[8] = r[8]; k[9] = r[9]; k[10] = r[10]; k[11] = r[11];

#define M Trans->inverse
  /* camera rays, or the shadow and reflected rays of one point, share
     their origin: transform it once */
  if (C.Trans != Trans || r[1] != k[1] || r[3] != k[3] || r[5] != k[5]
      || r[0] != k[0] || r[2] != k[2] || r[4] != k[4])
  {
  C.Trans = Trans;
  k[0] = r[0]; k[1] = r[1]; k[2] = r[2]; k[3] = r[3]; k[4] = r[4]; k[5] = r[5];
  x = Ray->Initial.x; y = Ray->Initial.y; z = Ray->Initial.z;
  C.P.x = x * M[0][0] + y * M[1][0] + z * M[2][0] + M[3][0];
  C.P.y = x * M[0][1] + y * M[1][1] + z * M[2][1] + M[3][1];
  C.P.z = x * M[0][2] + y * M[1][2] + z * M[2][2] + M[3][2];
  }
  x = Ray->Direction.x; y = Ray->Direction.y; z = Ray->Direction.z;
  C.D.x = x * M[0][0] + y * M[1][0] + z * M[2][0];
  C.D.y = x * M[0][1] + y * M[1][1] + z * M[2][1];
  C.D.z = x * M[0][2] + y * M[1][2] + z * M[2][2];
#undef M
  }

/* The exact test of Intersect_Boxx (boxes.c), on the transformed ray ------- */
static int Exact (const VECTOR *P, const VECTOR *D, BOX *box, DBL *Depth1, DBL *Depth2)
  {
  DBL t, tmin, tmax, p, d;

  tmin = 0.0;
  tmax = HUGE_VAL;

#define AXIS(a)                                                   \
  p = P->a; d = D->a;                                             \
  if (d < -EPS)                                                   \
    {                                                             \
    t = (box->bounds[0].a - p) / d;                               \
    if (t < tmin) return 0;                                       \
    if (t <= tmax) tmax = t;                                      \
    t = (box->bounds[1].a - p) / d;                               \
    if (t > tmin) { if (t > tmax) return 0; tmin = t; }           \
    }                                                             \
  else if (d > EPS)                                               \
    {                                                             \
    t = (box->bounds[1].a - p) / d;                               \
    if (t < tmin) return 0;                                       \
    if (t <= tmax) tmax = t;                                      \
    t = (box->bounds[0].a - p) / d;                               \
    if (t > tmin) { if (t > tmax) return 0; tmin = t; }           \
    }                                                             \
  else if (p < box->bounds[0].a || p > box->bounds[1].a)          \
    return 0;

  AXIS (x)
  AXIS (y)
  AXIS (z)

  *Depth1 = tmin;
  *Depth2 = tmax;
  if (tmin < BOX_TOLERANCE || tmin > MAX_DIST)
    {
    if (tmax < BOX_TOLERANCE || tmax > MAX_DIST)
      return 0;
    *Depth1 = tmax;
    }
  else if (tmax < BOX_TOLERANCE || tmax > MAX_DIST)
    *Depth2 = tmin;

  Ray_Box_Tests_Succeeded++;
  return 1;
  }

int Intersect_Boxx (RAY *Ray, BOX *box, DBL *Depth1, DBL *Depth2)
  {
  Ray_Box_Tests++;
  if (box->Trans == 0)
    return Exact (&Ray->Initial, &Ray->Direction, box, Depth1, Depth2);
  Set_Ray (Ray, box->Trans);
  return Exact (&C.P, &C.D, box, Depth1, Depth2);
  }

static __inline__ int Push (OBJECT *Object, RAY *Ray, DBL d, ISTACK *Stack)
  {
  VECTOR I;
  INTERSECTION *e;

  I.x = d * Ray->Direction.x + Ray->Initial.x;
  I.y = d * Ray->Direction.y + Ray->Initial.y;
  I.z = d * Ray->Direction.z + Ray->Initial.z;
  if (Object->Clip != 0 && !Point_In_Clip (&I, Object->Clip))
    return 0;
  e = &Stack->istack[Stack->top_entry];
  e->Depth = d;
  e->IPoint = I;
  e->NFlag = 0;
  e->Object = Object;
  incstack (Stack);
  return 1;
  }

static int Push_Both (OBJECT *Object, RAY *Ray, volatile DBL *pd1, volatile DBL *pd2, ISTACK *Stack)
  {
  DBL d1 = *pd1, d2 = *pd2;         /* rounded to double, as the original */
  int found = Push (Object, Ray, d1, Stack);
  if (d1 != d2)
    found |= Push (Object, Ray, d2, Stack);
  return found;
  }

int All_Box_Intersections (OBJECT *Object, RAY *Ray, ISTACK *Stack)
  {
  DBL d1, d2;

  if (!Intersect_Boxx (Ray, (BOX *) Object, &d1, &d2))
    return 0;
  return Push_Both (Object, Ray, &d1, &d2, Stack);
  }

static __inline__ int Inside_Bounds (const VECTOR *P, BOX *box)
  {
  if (P->x < box->bounds[0].x || P->x > box->bounds[1].x) return box->Inverted;
  if (P->y < box->bounds[0].y || P->y > box->bounds[1].y) return box->Inverted;
  if (P->z < box->bounds[0].z || P->z > box->bounds[1].z) return box->Inverted;
  return 1 - box->Inverted;
  }

/* ------------------------------------------------------------------------ */
/*  Union of boxes                                                          */
/* ------------------------------------------------------------------------ */

/* Line of the transformed ray -> integers (direction d, moment m). */
static void Set_Group (GROUP *g)
  {
  DBL ax = fabs (C.D.x), ay = fabs (C.D.y), az = fabs (C.D.z), k, m;
  DBL wx, wy, wz, dx, dy, dz;

  C.Group = g;
  C.State = 2;
  if (ax < EPS || ay < EPS || az < EPS)
    return;                         /* "parallel" cases: exact test only */
  m = ax;
  if (ay > m) m = ay;
  if (az > m) m = az;
  k = Q_DIR / m;
  dx = C.D.x * k; dy = C.D.y * k; dz = C.D.z * k;
  wx = (C.P.x - g->Gx) * g->Scale;
  wy = (C.P.y - g->Gy) * g->Scale;
  wz = (C.P.z - g->Gz) * g->Scale;

  C.State = 0;
  m = wx * dz - wz * dx; if (fabs (m) > Q_FAR) return; C.my = (long) m;
  m = wx * dy - wy * dx; if (fabs (m) > Q_FAR) return; C.mz = (long) m;
  m = wy * dz - wz * dy; if (fabs (m) > Q_FAR) return; C.mx = (long) m;
  C.dx = (short) (long) dx; C.dy = (short) (long) dy; C.dz = (short) (long) dz;
  C.State = 1;
  }

/* With a stack: every intersection, like All_CSG_Union_Intersections.
   Without: only the nearest one, in Best_Depth and Best_Object. */
static DBL    Best_Depth, Best_Second;
static OBJECT *Best_Object;

static __inline__ __attribute__ ((always_inline)) int Group_Any (GROUP *g, RAY *Ray,
  ISTACK *Stack, const int second)
  {
  int found = 0, i, n = g->n;
  short List[MAX_GROUP], *l = List, *le;

  Ray_Box_Tests += g->Simple;
  if (Ray == Pix_Ray && Trace_Level == 0 && Rects)
    {                               /* camera ray: which boxes on the screen ? */
    register const RECT *r = g->r;
    register long px = Pix_X, py = Pix_Y;
    for (i = 0; i < n; i++, r++)
      if (!OUTSIDE (r))
        *l++ = i;
    if (l == List)
      return 0;
    if (l - List <= 3)              /* the integers are not worth it */
      {
      Set_Ray (Ray, g->Trans);
      goto exact;
      }
    l = List;
    }

  Set_Ray (Ray, g->Trans);
  if (C.Group != g)
    Set_Group (g);

  if (C.State == 1)
    {
    register const QBOX *q;
    register short dx = C.dx, dy = C.dy, dz = C.dz;
    register long lo = C.my - Q_ERR, hi = C.my + Q_ERR;
    int mixed = !g->All_Simple;

    q = g->q[(dx < 0 ? 1 : 0) + (dy < 0 ? 2 : 0) + (dz < 0 ? 4 : 0)];
    for (i = 0; i < n; i++, q++)
      {
      /* from above (rejects the most), then front, then side */
      if (   (long) q->yn[0] * dz - (long) q->yn[1] * dx > hi
          || (long) q->yx[0] * dz - (long) q->yx[1] * dx < lo
          || (long) q->zn[0] * dy - (long) q->zn[1] * dx > C.mz + Q_ERR
          || (long) q->zx[0] * dy - (long) q->zx[1] * dx < C.mz - Q_ERR
          || (long) q->xn[0] * dz - (long) q->xn[1] * dy > C.mx + Q_ERR
          || (long) q->xx[0] * dz - (long) q->xx[1] * dy < C.mx - Q_ERR)
        if (!mixed || g->e[i].Simple)
          continue;
      *l++ = i;
      }
    }
  else if (C.State == 0 && g->All_Simple)
    return 0;
  else
    for (i = 0; i < n; i++)
      if (C.State != 0 || !g->e[i].Simple)
        *l++ = i;

exact:
  le = l;
  for (l = List; l < le; l++)
    {
    ENTRY *e = &g->e[*l];
    if (e->Simple)
      {
      DBL d1, d2;
      if (Exact (&C.P, &C.D, (BOX *) e->Obj, &d1, &d2))
        {
        if (Stack != 0)
          found |= Push_Both (e->Obj, Ray, &d1, &d2, Stack);
        else if (!found || *(volatile DBL *) &d1 <= Best_Depth)
          {                         /* same depth: the last one, as before */
          if (second)
            Best_Second = found ? Best_Depth : 1.0e30;
          Best_Depth = d1;
          Best_Object = e->Obj;
          found = 1;
          }
        else if (second && d1 < Best_Second)
          Best_Second = d1;
        }
      }
    else
      {
      OBJECT *o = e->Obj;
      if ((o->Bound == 0 || Ray_In_Bounds (Ray, o->Bound))
          && (*o->Methods->All_Intersections_Method) (o, Ray, Stack))
        found = 1;
      Set_Ray (Ray, g->Trans);      /* the child may have replaced it */
      }
    }
  return found;
  }

static int Group_All (OBJECT *Object, RAY *Ray, ISTACK *Stack)
  {
  return Group_Any (((XMETHODS *) Object->Methods)->Group, Ray, Stack, 0);
  }

/* The same for the automatic groups: also the depth of the second box. */
static __attribute__ ((noinline)) int Group_Run (GROUP *g, RAY *Ray)
  {
  return Group_Any (g, Ray, 0, 1);
  }

/* ------------------------------------------------------------------------ */
/*  Bounding objects                                                        */
/* ------------------------------------------------------------------------ */

static int Bound_All (OBJECT *Object, RAY *Ray, ISTACK *Stack)
  {
  return All_Box_Intersections (Object, Ray, Stack);
  }

static int General_Bound (OBJECT *Bound, RAY *Ray)
  {
  DBL d1, d2;
  int hit;
  ISTACK *Stack;

  if (Bound->Bound == 0 && Bound->Clip == 0)
    {
    if (Bound->Methods == &Sphere_Methods)
      {
      hit = Intersect_Sphere (Ray, (void *) Bound, &d1, &d2);
      return hit || Inside_Object (&Ray->Initial, Bound);
      }
    if (Bound->Methods == &Plane_Methods)
      {
      hit = Intersect_Plane (Ray, (void *) Bound, &d1) && d1 > 1.0e-8;
      return hit || Inside_Object (&Ray->Initial, Bound);
      }
    }
  if (Ray_In_Bounds (Ray, Bound->Bound))
    {
    Stack = open_istack ();
    hit = (*Bound->Methods->All_Intersections_Method) (Bound, Ray, Stack);
    close_istack (Stack);
    if (hit)
      return 1;
    }
  return Inside_Object (&Ray->Initial, Bound);
  }


/* The slow part, kept apart so that the filter below saves few registers. */
static __attribute__ ((noinline)) int Bound_Exact (RAY *Ray, BOX *box)
  {
  DBL d1, d2;

  if (box->Trans != 0)
    {
    Set_Ray (Ray, box->Trans);
    return Exact (&C.P, &C.D, box, &d1, &d2) || Inside_Bounds (&C.P, box);
    }
  return Exact (&Ray->Initial, &Ray->Direction, box, &d1, &d2)
         || Inside_Bounds (&Ray->Initial, box);
  }

static __attribute__ ((noinline)) void New_Origin (XMETHODS *x, RAY *Ray)
  {
  const long *r = (const long *) Ray;
  long *k = x->Key;
  DBL ox, oy, oz;

  k[0] = r[0]; k[1] = r[1]; k[2] = r[2]; k[3] = r[3]; k[4] = r[4]; k[5] = r[5];
  x->ox = ox = x->Centre.x - Ray->Initial.x;
  x->oy = oy = x->Centre.y - Ray->Initial.y;
  x->oz = oz = x->Centre.z - Ray->Initial.z;
  x->c = ox * ox + oy * oy + oz * oz - x->Radius2;
  }

/* FALSE only if the ray certainly misses the sphere around the box. */
static __inline__ int Near (XMETHODS *x, RAY *Ray)
  {
  const long *r = (const long *) Ray, *k = x->Key;
  DBL b;

  if (r[1] != k[1] || r[5] != k[5] || r[3] != k[3] || r[0] != k[0]
      || r[4] != k[4] || r[2] != k[2])
    New_Origin (x, Ray);
  if (*(long *) &x->c <= 0)
    return 1;                       /* origin inside the sphere */
  /* directions are unit vectors, the radius has a 0.05 % margin */
  b = x->ox * Ray->Direction.x + x->oy * Ray->Direction.y + x->oz * Ray->Direction.z;
  return b > 0.0 && b * b >= x->c;
  }

int Ray_In_Bounds (RAY *Ray, OBJECT *Bound)
  {
  for (; Bound != 0; Bound = Bound->Sibling)
    {
    Bounding_Region_Tests++;
    if (Bound->Methods->All_Intersections_Method == Bound_All)
      {
      Ray_Box_Tests++;
      if (!Near ((XMETHODS *) Bound->Methods, Ray) || !Bound_Exact (Ray, (BOX *) Bound))
        return 0;
      }
    else if (!General_Bound (Bound, Ray))
      return 0;
    Bounding_Region_Tests_Succeeded++;
    }
  return 1;
  }


/* TRUE if the pixel of a camera ray is beside a bounding box on the screen. */
static __inline__ int Beside (OBJECT *Bound)
  {
  XMETHODS *x = (XMETHODS *) Bound->Methods;
  long px = Pix_X, py = Pix_Y;

  if (x->M.All_Intersections_Method != Bound_All || x->Rect.Obj == 0 || !OUTSIDE (&x->Rect))
    return 0;
  Bounding_Region_Tests++;
  Ray_Box_Tests++;
  return 1;
  }

/* Create_Ray (render.c) calls this first : remembers the pixel. */
void BoxFast_Pixel (RAY *Ray, int w, int h, DBL x, DBL y)
  {
  long px = (long) x, py = (long) y;
  if (w != Frame.Screen_Width || h != Frame.Screen_Height)
    Rects = 0;
  Pix_Ray = Ray;
  Pix_X = px;
  Pix_Y = py;
  }

/* Same as the original (objects.c), with inline copies. */
int Intersection (INTERSECTION *Ray_Intersection, OBJECT *Object, RAY *Ray)
  {
  DBL d1, d2, Closest;
  ISTACK *Stack;
  INTERSECTION *Local, *Best;

  if (Object == 0)
    return 0;
  if (Ray == Empty_Ray && Object->Methods != &Plane_Methods)
    return 0;                       /* reflection beside everything (shade.c) */
  if (Object->Bound == 0)
    {
    if (Object->Clip == 0)
      {
      if (Ray == Pix_Ray && Trace_Level == 0 && Rects)
        {                           /* camera ray */
        RECT *r = RECT_OF (Object);
        long px = Pix_X, py = Pix_Y;
        if (r->Obj == Object && OUTSIDE (r))
          {
          if (Object->Methods == &Sphere_Methods)
            Ray_Sphere_Tests++;
          else
            Ray_Box_Tests++;
          return 0;
          }
        }
      if (Object->Methods == &Sphere_Methods)
        {
        if (!Intersect_Sphere (Ray, (void *) Object, &d1, &d2))
          return 0;
        d1 = d2;
        goto simple;
        }
      if (Object->Methods == &Plane_Methods)
        {
        if (!Intersect_Plane (Ray, (void *) Object, &d1) || d1 <= 1.0e-8)
          return 0;
simple: Ray_Intersection->Depth = d1;
        Ray_Intersection->IPoint.x = d1 * Ray->Direction.x + Ray->Initial.x;
        Ray_Intersection->IPoint.y = d1 * Ray->Direction.y + Ray->Initial.y;
        Ray_Intersection->IPoint.z = d1 * Ray->Direction.z + Ray->Initial.z;
        Ray_Intersection->NFlag = 0;
        Ray_Intersection->Object = Object;
        return 1;
        }
      }
    }
  else if (Trace_Level == 0 && Ray == Pix_Ray && Rects && Beside (Object->Bound))
    return 0;
  else if (!Ray_In_Bounds (Ray, Object->Bound))
    return 0;

  if (Object->Methods->All_Intersections_Method == Group_All
      && ((XMETHODS *) Object->Methods)->Group->All_Simple)
    {
    if (!Group_All (Object, Ray, 0))
      return 0;
    d1 = Best_Depth;
    Object = Best_Object;
    goto simple;
    }

  Stack = open_istack ();
  if (!(*Object->Methods->All_Intersections_Method) (Object, Ray, Stack))
    {
    close_istack (Stack);
    return 0;
    }
  Closest = HUGE_VAL;
  Best = 0;
  while (Stack->top_entry != 0)
    {
    Local = &Stack->istack[--Stack->top_entry];
    if (Local->Depth < Closest)
      {
      Best = Local;
      Closest = Local->Depth;
      }
    }
  if (Best != 0)
    *Ray_Intersection = *Best;
  close_istack (Stack);
  return 1;
  }

/* ------------------------------------------------------------------------ */
/*  Preparation, once the scene is parsed                                   */
/* ------------------------------------------------------------------------ */

#define MAX_SHARED 64
static TRANSFORM *Shared[MAX_SHARED];
static int Shared_Count = 0;
static TRANSFORM Identity_T;

/* Same matrices -> same pointer.  The tracer never frees or modifies them:
   main() leaves with exit() without destroying the frame. */
static TRANSFORM *Share (TRANSFORM *T)
  {
  int i, j;
  const long *a = (const long *) T, *b;

  for (i = 0; i < Shared_Count; i++)
    {
    b = (const long *) Shared[i];
    for (j = 0; j < (int) (sizeof (TRANSFORM) / sizeof (long)); j++)
      if (a[j] != b[j])
        break;
    if (j == (int) (sizeof (TRANSFORM) / sizeof (long)))
      return Shared[i];
    }
  if (Shared_Count < MAX_SHARED)
    Shared[Shared_Count++] = T;
  return T;
  }

static int Is_Box (OBJECT *o)
  {
  return o->Methods == &Box_Methods
         || o->Methods->All_Intersections_Method == Bound_All;
  }

/* Pixels covered by a box: projection of its corners (it is convex). */
static void Screen_Rect (RECT *r, OBJECT *Obj, const VECTOR *bounds, TRANSFORM *Trans)
  {
  CAMERA *cam = Frame.Camera;
  DBL (*m)[4] = Trans ? Trans->matrix : Identity_T.matrix;
  DBL W = Frame.Screen_Width, H = Frame.Screen_Height;
  DBL ux, uy, uz, det, X, Y, Z, qx, qy, qz, t, a, b, sx, sy;
  DBL lx = 1.0e9, hx = -1.0e9, ly = 1.0e9, hy = -1.0e9;
  int i;

  r->Obj = 0;                       /* unknown: everywhere */
  r->x0 = r->y0 = -32000;
  r->x1 = r->y1 = 32000;
#define CROSS(rx, ry, rz, A, B) rx = A.y*B.z - A.z*B.y; ry = A.z*B.x - A.x*B.z; rz = A.x*B.y - A.y*B.x;
  CROSS (ux, uy, uz, cam->Right, cam->Up)
  det = ux * cam->Direction.x + uy * cam->Direction.y + uz * cam->Direction.z;
  if (fabs (det) < 1.0e-6)
    return;
  for (i = 0; i < 8; i++)
    {
    VECTOR q, v;
    X = bounds[i & 1].x; Y = bounds[(i >> 1) & 1].y; Z = bounds[i >> 2].z;
    q.x = X * m[0][0] + Y * m[1][0] + Z * m[2][0] + m[3][0] - cam->Location.x;
    q.y = X * m[0][1] + Y * m[1][1] + Z * m[2][1] + m[3][1] - cam->Location.y;
    q.z = X * m[0][2] + Y * m[1][2] + Z * m[2][2] + m[3][2] - cam->Location.z;
    /* q = t (Direction + a Right + b Up) */
    CROSS (ux, uy, uz, cam->Right, cam->Up)
    t = (q.x * ux + q.y * uy + q.z * uz) / det;
    if (t < 1.0e-3)
      return;                       /* behind the camera */
    CROSS (qx, qy, qz, cam->Up, cam->Direction)
    a = (q.x * qx + q.y * qy + q.z * qz) / det / t;
    CROSS (qx, qy, qz, cam->Direction, cam->Right)
    b = (q.x * qx + q.y * qy + q.z * qz) / det / t;
    sx = a * W + 0.5 * W;
    sy = (H - 1.0) - b * H - 0.5 * H;
    if (fabs (sx) > 30000.0 || fabs (sy) > 30000.0)
      return;
    if (sx < lx) lx = sx;
    if (sx > hx) hx = sx;
    if (sy < ly) ly = sy;
    if (sy > hy) hy = sy;
    }
  r->x0 = (long) lx - 2; r->x1 = (long) hx + 2;
  r->y0 = (long) ly - 2; r->y1 = (long) hy + 2;
  r->Obj = Obj;
  }

static void Prepare_Bound (OBJECT *o)
  {
  BOX *box = (BOX *) o;
  XMETHODS *x;
  DBL cx, cy, cz, px, py, pz, r, r2 = 0.0;
  VECTOR c;
  int i;

  if (o->Methods != &Box_Methods || o->Bound != 0 || o->Clip != 0 || box->Inverted)
    return;
  for (i = 0; i < 6; i++)
    if (fabs ((&box->bounds[0].x)[i]) > 1.0e6)
      return;                       /* "infinite" box */
  if ((x = (XMETHODS *) MALLOC (sizeof (XMETHODS))) == 0)
    return;
  cx = 0.5 * (box->bounds[0].x + box->bounds[1].x);
  cy = 0.5 * (box->bounds[0].y + box->bounds[1].y);
  cz = 0.5 * (box->bounds[0].z + box->bounds[1].z);
#define FWD(o_, X, Y, Z)                                                    \
  if (box->Trans) { DBL (*m)[4] = box->Trans->matrix;                       \
    o_.x = X * m[0][0] + Y * m[1][0] + Z * m[2][0] + m[3][0];               \
    o_.y = X * m[0][1] + Y * m[1][1] + Z * m[2][1] + m[3][1];               \
    o_.z = X * m[0][2] + Y * m[1][2] + Z * m[2][2] + m[3][2]; }             \
  else { o_.x = X; o_.y = Y; o_.z = Z; }
  FWD (c, cx, cy, cz)
  for (i = 0; i < 8; i++)
    {
    VECTOR q;
    px = box->bounds[i & 1].x; py = box->bounds[(i >> 1) & 1].y; pz = box->bounds[i >> 2].z;
    FWD (q, px, py, pz)
    q.x -= c.x; q.y -= c.y; q.z -= c.z;
    r = q.x * q.x + q.y * q.y + q.z * q.z;
    if (r > r2) r2 = r;
    }
  for (i = 0; i < 6; i++)
    x->Key[i] = -1L;                /* a NaN: never the origin of a ray */
  Screen_Rect (&x->Rect, o, box->bounds, box->Trans);
  x->M = Box_Methods;
  x->M.All_Intersections_Method = Bound_All;
  x->Group = 0;
  x->Centre = c;
  x->Radius2 = r2 * 1.001 + 1.0e-3 * EPS;
  o->Methods = &x->M;
  }

/* Tables for the n objects of the list; 0 if it is not worth it. */
static GROUP *Make_Group (OBJECT **v, int n)
  {
  OBJECT *s;
  GROUP *g;
  ENTRY *e;
  QBOX *q;
  RECT *r;
  TRANSFORM *T = 0;
  DBL lo[3], hi[3], ext, w, a, b;
  int simple = 0, i, u;
  long c[6];

  for (u = 0; u < n; u++)
    {
    BOX *box = (BOX *) (s = v[u]);
    if (!Is_Box (s) || s->Bound != 0 || s->Clip != 0)
      continue;
    if (simple == 0)
      {
      T = box->Trans;
      for (i = 0; i < 3; i++) { lo[i] = 1.0e30; hi[i] = -1.0e30; }
      }
    if (box->Trans != T)
      continue;
    for (i = 0; i < 3; i++)
      {
      a = (&box->bounds[0].x)[i]; b = (&box->bounds[1].x)[i];
      if (a < lo[i]) lo[i] = a;
      if (b > hi[i]) hi[i] = b;
      }
    simple++;
    }
  if (simple < MIN_GROUP || n > MAX_GROUP)
    return 0;
  ext = 0.0;
  for (i = 0; i < 3; i++)
    if (0.5 * (hi[i] - lo[i]) > ext) ext = 0.5 * (hi[i] - lo[i]);
  if (ext < 1.0e-3 || ext > 1.0e6)
    return 0;

  g = (GROUP *) MALLOC (sizeof (GROUP));
  e = (ENTRY *) MALLOC (sizeof (ENTRY) * n);
  q = (QBOX *) MALLOC (sizeof (QBOX) * n * 8);
  r = (RECT *) MALLOC (sizeof (RECT) * n);
  if (g == 0 || e == 0 || q == 0 || r == 0)
    return 0;
  if (T == 0)
    T = &Identity_T;
  g->n = n;
  g->Simple = simple;
  g->All_Simple = (simple == n);
  g->Trans = T;
  g->Gx = 0.5 * (lo[0] + hi[0]);
  g->Gy = 0.5 * (lo[1] + hi[1]);
  g->Gz = 0.5 * (lo[2] + hi[2]);
  g->Scale = Q_COORD / ext;
  g->Hull[0].x = lo[0]; g->Hull[0].y = lo[1]; g->Hull[0].z = lo[2];
  g->Hull[1].x = hi[0]; g->Hull[1].y = hi[1]; g->Hull[1].z = hi[2];
  g->e = e;
  for (i = 0; i < 8; i++)
    g->q[i] = q + i * n;
  g->r = r;
  for (u = 0; u < n; u++, e++, q++, r++)
    {
    BOX *box = (BOX *) (s = v[u]);
    e->Obj = s;
    e->Simple = 0;
    r->Obj = 0;
    r->x0 = r->y0 = -32000;
    r->x1 = r->y1 = 32000;
    if (!Is_Box (s) || s->Bound != 0 || s->Clip != 0
        || (box->Trans ? box->Trans : &Identity_T) != T)
      continue;
    e->Simple = 1;
    Screen_Rect (r, s, box->bounds, box->Trans);
    for (i = 0; i < 3; i++)
      {
      a = (&box->bounds[0].x)[i]; b = (&box->bounds[1].x)[i];
      w = (0.5 * (a + b) - (&g->Gx)[i]) * g->Scale;
      c[i] = (long) w;      /* error < 1, hence + 4 below */
      c[i+3] = (long) (0.5 * fabs (b - a) * g->Scale) + 4;
      }
    for (i = 0; i < 8; i++)
      {                             /* corners giving the min and the max */
      QBOX *p = q + i * n;
      long xl = c[0] - c[3], xh = c[0] + c[3], yl = c[1] - c[4];
      long yh = c[1] + c[4], zl = c[2] - c[5], zh = c[2] + c[5];
      int nx = i & 1, ny = i & 2, nz = i & 4;
      p->yn[0] = nz ? xh : xl;  p->yn[1] = nx ? zl : zh;    /* x dz - z dx */
      p->yx[0] = nz ? xl : xh;  p->yx[1] = nx ? zh : zl;
      p->zn[0] = ny ? xh : xl;  p->zn[1] = nx ? yl : yh;    /* x dy - y dx */
      p->zx[0] = ny ? xl : xh;  p->zx[1] = nx ? yh : yl;
      p->xn[0] = nz ? yh : yl;  p->xn[1] = ny ? zl : zh;    /* y dz - z dy */
      p->xx[0] = nz ? yl : yh;  p->xx[1] = ny ? zh : zl;
      }
    }
  return g;
  }

static void Prepare_Union (OBJECT *o)
  {
  static OBJECT *v[MAX_GROUP];
  OBJECT *s;
  XMETHODS *x;
  GROUP *g;
  int n = 0;

  for (s = ((CSG *) o)->Children; s != 0; s = s->Sibling)
    {
    if (n >= MAX_GROUP)
      return;
    v[n++] = s;
    }
  if ((g = Make_Group (v, n)) == 0
      || (x = (XMETHODS *) MALLOC (sizeof (XMETHODS))) == 0)
    return;
  x->M = *o->Methods;
  x->M.All_Intersections_Method = Group_All;
  x->Group = g;
  o->Methods = &x->M;
  }

static void Prepare (OBJECT *o, int bounding)
  {
  for (; o != 0; o = o->Sibling)
    {
    if (o->Bound != 0)
      Prepare (o->Bound, 1);
    if (o->Clip != 0 && o->Clip != o->Bound)
      Prepare (o->Clip, 0);
    if (o->Methods == &Box_Methods)
      {
      if (((BOX *) o)->Trans != 0)
        ((BOX *) o)->Trans = Share (((BOX *) o)->Trans);
      if (bounding)
        Prepare_Bound (o);
      }
    else if (o->Methods == &CSG_Union_Methods || o->Methods == &CSG_Merge_Methods
             || o->Methods == &CSG_Intersection_Methods)
      {
      Prepare (((CSG *) o)->Children, 0);
      if (o->Methods == &CSG_Union_Methods && o->Clip == 0)
        Prepare_Union (o);
      }
    }
  }

#include "autogrp.c"

static void Foot_Init (void);

void BoxFast_Init (void)
  {
  int i, j;
  OBJECT **p, *o;

  for (i = 0; i < 4; i++)
    for (j = 0; j < 4; j++)
      Identity_T.matrix[i][j] = Identity_T.inverse[i][j] = (i == j) ? 1.0 : 0.0;
  C.Trans = 0;
  Rects = 1;
  /* A light without looks_like is never hit, but was tested by every ray. */
  for (p = &Frame.Objects; *p != 0; )
    if ((*p)->Methods == &Light_Source_Methods && ((LIGHT_SOURCE *) *p)->Children == 0
        && (*p)->Clip == 0)
      *p = (*p)->Sibling;
    else
      p = &(*p)->Sibling;
  Prepare (Frame.Objects, 0);

  for (i = 0; i < N_RECT; i++)
    Rect_Table[i].Obj = 0;
  for (o = Frame.Objects; o != 0; o = o->Sibling)
    {
    RECT *r = RECT_OF (o);
    VECTOR b[2];
    if (r->Obj != 0 || o->Bound != 0 || o->Clip != 0)
      continue;
    if (o->Methods == &Sphere_Methods)
      {                             /* the cube around the sphere */
      VECTOR *c = &((SPHERE *) o)->Center;
      DBL R = fabs (((SPHERE *) o)->Radius);
      b[0].x = c->x - R; b[0].y = c->y - R; b[0].z = c->z - R;
      b[1].x = c->x + R; b[1].y = c->y + R; b[1].z = c->z + R;
      Screen_Rect (r, o, b, 0);
      }
    else if (o->Methods == &Box_Methods)
      Screen_Rect (r, o, ((BOX *) o)->bounds, ((BOX *) o)->Trans);
    }
  Auto_Init ();
  Foot_Init ();
  }

#include "shade.c"

/* Interactive mode: the camera moves, no screen rectangles. */
void BoxFast_No_Rects ()
  {
  Rects = 0;
  }
