/****************************************************************************
*                shade.c      (included by boxfast.c)
*
*  Determine_Apparent_Colour + Compute_Reflected_Colour + Diffuse + Reflect in
*  one function, for the usual case: one texture layer, no normal pattern, no
*  spotlight, no area light, no fog.  Everything else goes to the original.
*  Operations, their order and their roundings are those of the original.
*
*  "Footprints": seen from a light, an object covers a bounded area of a plane.
*  A point of the plane outside that area cannot be in its shadow, so the
*  shadow ray is not traced at all.  In the same way, seen from the mirror
*  image of the camera, an object covers the area where it is reflected.
*****************************************************************************/
extern int  Quality_Flags, Shadow_Test_Flag, RT_NoShadows;
extern long Reflected_Rays_Traced, Number_Of_Rays, Shadow_Ray_Tests;
extern DBL  Max_Trace_Level;
#define Lights Frame.Light_Sources
#define PLAIN_TEXTURE(t) ((t)->Type == PNF_TEXTURE && (t)->Next_Layer == 0 && (t)->Tnormal == 0)

#define BLACK 0.003
#define Q_USED   0x2F               /* the quality bits that matter here */
#define Q_WANTED 0x24               /* shadows + reflections, no "quick" */

/* ------------------------------------------------------------------------ */
/*  Footprints                                                              */
/* ------------------------------------------------------------------------ */
#define MAX_PLANES 4
#define MAX_LIGHTS 6
#define MAX_FINITE 32

typedef struct { long a0, a1, b0, b1; } AREA;
typedef struct
  {
  PLANE *Plane;
  int   a, b;                       /* the 2 coordinates used (0 x 1 y 2 z) */
  signed char Known[MAX_LIGHTS + 1];/* [0] reflection of the camera rays  */
  int   n;
  AREA  Area[MAX_LIGHTS + 1][MAX_FINITE];
  } FOOT;
static FOOT *Foot = 0;
static int  N_Foot = 0, N_Planes = 0;

/* Doubles compared as integers: the high word, made monotonic. */
static __inline__ long Ord (const DBL *v)
  {
  long h = *(const long *) v;
  return h ^ ((h >> 31) & 0x7FFFFFFFL);
  }

static long Ord_Of (DBL v)
  {
  volatile DBL m = v;
  return Ord ((const DBL *) &m);
  }

/* TRUE if the point of the plane is outside every area of the table. */
static int Outside_All (const FOOT *f, int k, const VECTOR *P)
  {
  long a = Ord (&P->x + f->a), b = Ord (&P->x + f->b);
  const AREA *r = f->Area[k];
  int i;

  for (i = f->n; --i >= 0; r++)
    if (a >= r->a0 && a <= r->a1 && b >= r->b0 && b <= r->b1)
      return 0;
  return 1;
  }

/* The 8 corners of a volume that certainly holds the object, or 0. */
static int Corners (OBJECT *o, VECTOR *q)
  {
  const VECTOR *b;
  VECTOR s[2];
  TRANSFORM *T = 0;
  int i;

  if (o->Bound != 0 && o->Bound->Methods->All_Intersections_Method == Bound_All)
    {
    b = ((BOX *) o->Bound)->bounds;
    T = ((BOX *) o->Bound)->Trans;
    }
  else if (o->Methods == &Sphere_Methods)
    {
    VECTOR *c = &((SPHERE *) o)->Center;
    DBL R = fabs (((SPHERE *) o)->Radius);
    s[0].x = c->x - R; s[0].y = c->y - R; s[0].z = c->z - R;
    s[1].x = c->x + R; s[1].y = c->y + R; s[1].z = c->z + R;
    b = s;
    }
  else if (Is_Box (o))
    {
    b = ((BOX *) o)->bounds;
    T = ((BOX *) o)->Trans;
    }
  else if (o->Methods->All_Intersections_Method == Group_All
           && ((XMETHODS *) o->Methods)->Group->All_Simple)
    {
    GROUP *g = ((XMETHODS *) o->Methods)->Group;
    b = g->Hull;
    T = g->Trans;
    }
  else
    return 0;
  for (i = 0; i < 8; i++)
    {
    DBL X = b[i & 1].x, Y = b[(i >> 1) & 1].y, Z = b[i >> 2].z;
    if (T)
      {
      DBL (*m)[4] = T->matrix;
      q[i].x = X * m[0][0] + Y * m[1][0] + Z * m[2][0] + m[3][0];
      q[i].y = X * m[0][1] + Y * m[1][1] + Z * m[2][1] + m[3][1];
      q[i].z = X * m[0][2] + Y * m[1][2] + Z * m[2][2] + m[3][2];
      }
    else
      { q[i].x = X; q[i].y = Y; q[i].z = Z; }
    if (fabs (q[i].x) > 1.0e5 || fabs (q[i].y) > 1.0e5 || fabs (q[i].z) > 1.0e5)
      return 0;
    }
  return 1;
  }

/* Areas of the plane covered by all the objects seen from E.  hE = distance
   from E to the plane (> 0 on the side of the objects, < 0: mirror image). */
static int Areas (FOOT *f, int k, VECTOR *E, DBL hE, DBL side, DBL len)
  {
  OBJECT *o, *v[MAX_FINITE + MAX_LOOSE];
  VECTOR q[8], *N = &f->Plane->Normal_Vector;
  AREA *r = f->Area[k];
  int i, n = 0, u = 0, nv = 0;

  if (BoxFast_Auto)
    {                               /* the groups, then the other objects */
    if ((nv = Auto_Volumes (v, 24)) > 24)
      return 0;
    for (i = 0; i < N_Loose; i++)
      v[nv++] = Loose[i];
    }
  for (o = BoxFast_Auto ? v[0] : Frame.Objects; o != 0;
       o = BoxFast_Auto ? (++u < nv ? v[u] : 0) : o->Sibling)
    {
    DBL lo[2], hi[2], h, t, p[2], m;
    int j;
    if (o->Methods == &Plane_Methods)
      continue;
    if (n >= MAX_FINITE || !Corners (o, q))
      return 0;
    lo[0] = lo[1] = 1.0e30;
    hi[0] = hi[1] = -1.0e30;
    for (i = 0; i < 8; i++)
      {
      h = side * (N->x * q[i].x + N->y * q[i].y + N->z * q[i].z + f->Plane->Distance) / len;
      /* corner not clearly between E and the plane: no bounded area */
      if (hE > 0.0 ? h > 0.98 * hE : h < 0.9 * hE)
        return 0;
      t = hE / (hE - h);
      for (j = 0; j < 2; j++)
        {
        int c = j ? f->b : f->a;
        p[j] = (&E->x)[c] + ((&q[i].x)[c] - (&E->x)[c]) * t;
        if (p[j] < lo[j]) lo[j] = p[j];
        if (p[j] > hi[j]) hi[j] = p[j];
        }
      }
    for (j = 0; j < 2; j++)
      {                             /* generous margins */
      m = 0.01 + 0.002 * (hi[j] - lo[j]) + 1.0e-5 * (fabs (lo[j]) + fabs (hi[j]));
      lo[j] -= m;
      hi[j] += m;
      }
    r->a0 = Ord_Of (lo[0]) - 1; r->a1 = Ord_Of (hi[0]) + 1;
    r->b0 = Ord_Of (lo[1]) - 1; r->b1 = Ord_Of (hi[1]) + 1;
    r++;
    n++;
    }
  f->n = n;
  return 1;
  }

static void Foot_Init (void)
  {
  OBJECT *o;
  FOOT *f;
  LIGHT_SOURCE *L;

  N_Foot = N_Planes = 0;
  for (o = Frame.Objects; o != 0; o = o->Sibling)
    if (o->Methods == &Plane_Methods)
      N_Planes++;
  if (N_Planes == 0 || N_Planes > MAX_PLANES)
    return;
  if (Foot == 0 && (Foot = (FOOT *) MALLOC (sizeof (FOOT) * N_Planes)) == 0)
    return;
  for (o = Frame.Objects; o != 0; o = o->Sibling)
    {
    VECTOR *N, E;
    DBL len, h, side, ax, ay, az;
    int k;
    if (o->Methods != &Plane_Methods)
      continue;
    f = &Foot[N_Foot++];
    f->Plane = (PLANE *) o;
    f->n = 0;
    N = &f->Plane->Normal_Vector;
    for (k = 0; k <= MAX_LIGHTS; k++)
      f->Known[k] = 0;
    len = sqrt_ (N->x * N->x + N->y * N->y + N->z * N->z);
    if (len < 1.0e-6)
      continue;
    ax = fabs (N->x); ay = fabs (N->y); az = fabs (N->z);
    f->a = 0; f->b = 2;             /* drop the main axis of the normal */
    if (ax >= ay && ax >= az) f->a = 1;
    else if (az >= ay) f->b = 1;

#define HEIGHT(V) ((N->x * V.x + N->y * V.y + N->z * V.z + f->Plane->Distance) / len)
    E = Frame.Camera->Location;
    h = HEIGHT (E);
    side = (h < 0.0) ? -1.0 : 1.0;
    if (fabs (h) >= 0.1 && fabs (h) < 1.0e4)
      {                             /* mirror image of the camera */
      E.x -= 2.0 * h * N->x / len;
      E.y -= 2.0 * h * N->y / len;
      E.z -= 2.0 * h * N->z / len;
      f->Known[0] = Areas (f, 0, &E, -fabs (h), side, len);
      }
    for (k = 1, L = Lights; L != 0 && k <= MAX_LIGHTS; L = L->Next_Light_Source, k++)
      {
      h = HEIGHT (L->Center);
      side = (h < 0.0) ? -1.0 : 1.0;
      if (fabs (h) >= 0.1 && fabs (h) < 1.0e4)
        f->Known[k] = Areas (f, k, &L->Center, fabs (h), side, len);
      }
    }
  }

/* The areas are only used for points at less than 1e5 (rounding errors). */
#define NEAR_(v) ((*(const long *) &(v) & 0x7FFFFFFFL) < 0x40F86A00L)

static __inline__ FOOT *Foot_Of (OBJECT *o, const VECTOR *P)
  {
  int i;
  if (o->Methods == &Plane_Methods && NEAR_ (P->x) && NEAR_ (P->y) && NEAR_ (P->z))
    for (i = 0; i < N_Foot; i++)
      if (Foot[i].Plane == (PLANE *) o)
        return &Foot[i];
  return 0;
  }

/* ------------------------------------------------------------------------ */
/*  Shading                                                                 */
/* ------------------------------------------------------------------------ */

/* pow (x, y) for x > 0, like math-68881.h; 0 for x = 0 (y > 0). */
static __inline__ DBL Power (DBL x, DBL y)
  {
  DBL r;
  if (!(x > 0.0))
    return 0.0;
#ifdef __HAVE_68881__
  __asm__ ("flogn.x %1,%0" : "=f" (r) : "f" (x));
  r *= y;
  __asm__ ("fetox.x %1,%0" : "=f" (r) : "f" (r));
#else
  r = pow (x, y);
#endif
  return r;
  }

static __attribute__ ((noinline)) void Phong (FINISH *F, VECTOR *LD, VECTOR *Eye,
  VECTOR *N, COLOUR *C, COLOUR *L, COLOUR *Pig)
  {
  DBL c, len, I, nx = N->x, ny = N->y, nz = N->z;

  c = Eye->x * nx + Eye->y * ny + Eye->z * nz;
  if (c < 0.0)
    c = -c;
  else
    { nx = -nx; ny = -ny; nz = -nz; }
  len = sqrt_ (LD->x * LD->x + LD->y * LD->y + LD->z * LD->z);
  if (len == 0.0)
    c = 0.0;
  else
    c = ((nx * c * 2.0 + Eye->x) * LD->x + (ny * c * 2.0 + Eye->y) * LD->y
         + (nz * c * 2.0 + Eye->z) * LD->z) / len;
  if (c < 0.0)
    c = 0.0;
  I = (F->Phong_Size != 1.0) ? Power (c, F->Phong_Size) : c;
  I = I * F->Phong;
  if (F->Metallic_Flag)
    {
    C->Red   = I * Pig->Red   * L->Red   + C->Red;
    C->Green = I * Pig->Green * L->Green + C->Green;
    C->Blue  = I * Pig->Blue  * L->Blue  + C->Blue;
    }
  else
    {
    C->Red   = I * L->Red   + C->Red;
    C->Green = I * L->Green + C->Green;
    C->Blue  = I * L->Blue  + C->Blue;
    }
  }

/* checker with the usual frequency 1, phase 0, 2 colours, no turbulence. */
#define FLOOR_(i, v) i = (long) (v); if ((v) < 0.0) i--;

static __inline__ long Checker_Index (DBL v)
  {
  DBL t;
  long i;

  v += 0.001;
  t = v * 0.5;                      /* exact, like the division by 2 */
  FLOOR_ (i, t)
  t = v - ((DBL) (i + i) - 0.001);
  FLOOR_ (i, t)
  return i;
  }

/* "scale 1" and the like leave a matrix that changes nothing. */
static int Is_Identity (TRANSFORM *T)
  {
  static TRANSFORM *Last = 0;
  static int Answer = 0;
  int i, j;

  if (T == Last)
    return Answer;
  Last = T;
  Answer = 1;
  for (i = 0; i < 4; i++)
    for (j = 0; j < 3; j++)
      if (T->inverse[i][j] != ((i == j) ? 1.0 : 0.0))
        Answer = 0;
  return Answer;
  }

static __inline__ void Pigment_At (COLOUR *C, PIGMENT *p, VECTOR *P)
  {
  VECTOR Q, *P0 = P;

  if (p->Type == COLOUR_PIGMENT)                 /* COLOUR_PIGMENT */
    {
    *C = *p->Colour1;
    return;
    }
  C->Red = C->Green = C->Blue = C->Filter = 0.0;
  if (p->Type == CHECKER_PIGMENT && *(long *) &p->Frequency == 0x3FF00000L
      && ((long *) &p->Frequency)[1] == 0 && *(long *) &p->Phase == 0
      && (p->Flags & HAS_TURB) == 0 && p->Colour_Map != 0
      && p->Colour_Map->Number_Of_Entries == 2)
    {                               /* CHECKER_PIGMENT, plain */
    if (p->Trans != 0 && !Is_Identity (p->Trans))
      {
      MInvTransPoint (&Q, P, p->Trans);
      P = &Q;
      }
    if (NEAR_ (P->x) && NEAR_ (P->y) && NEAR_ (P->z))
      {
      long n = Checker_Index (P->x);
      COLOUR_MAP_ENTRY *e = p->Colour_Map->Colour_Map_Entries;
      DBL v;
      n += Checker_Index (P->y);
      n += Checker_Index (P->z);
      v = (DBL) (n & 1);
      while (v > e->value)
        e++;
      *C = e->Colour;
      return;
      }
    }
  Add_Pigment (C, p, P0);
  }

/* TRUE if no other plane stands between the point and the light. */
static int Planes_Clear (PLANE *p, RAY *Ray, DBL d)
  {
  DBL t;
  int i;

  for (i = 0; i < N_Foot; i++)
    if (Foot[i].Plane != p && Intersect_Plane (Ray, Foot[i].Plane, &t) && t < d)
      return 0;
  return 1;
  }

void Determine_Apparent_Colour (INTERSECTION *I, COLOUR *Colour, RAY *Ray)
  {
  OBJECT  *Object = I->Object;
  TEXTURE *Tex = Object->Texture;
  FINISH  *F;
  FOOT    *Ft;
  LIGHT_SOURCE *L;
  VECTOR  N;
  COLOUR  Pig, Em, LC;
  RAY     R;
  int     k, camera;
  volatile DBL Att;
  DBL     a, t;

  if (!PLAIN_TEXTURE (Tex)
      || (Quality_Flags & Q_USED) != ((Quality_Flags & 8) | Q_WANTED) || RT_NoShadows
      || *(long *) &Frame.Fog_Distance != 0)
    {
    Old_Shade (I, Colour, Ray);
    return;
    }
  F = Tex->Finish;
  if (*(long *) &F->Specular != 0 || *(long *) &F->Crand != 0)
    {
    Old_Shade (I, Colour, Ray);
    return;
    }
  for (L = Lights; L != 0; L = L->Next_Light_Source)
    if (L->Light_Type == SPOT_SOURCE || L->Area_Light)
      {
      Old_Shade (I, Colour, Ray);
      return;
      }
  camera = (Trace_Level == 0 && Ray == Pix_Ray && Rects);

  if (I->NFlag)
    N = I->INormal;
  else if (Object->Methods == &Plane_Methods)
    N = ((PLANE *) Object)->Normal_Vector;
  else
    Normal (&N, Object, &I->IPoint);

  Pigment_At (&Pig, Tex->Pigment, &I->IPoint);

  if (N.x * Ray->Direction.x + N.y * Ray->Direction.y + N.z * Ray->Direction.z > 0.0)
    {
    N.x = -N.x;
    N.y = -N.y;
    N.z = -N.z;
    }

  Ft = Foot_Of (Object, &I->IPoint);

  /* Compute_Reflected_Colour : ambient */
  Em.Red = Em.Green = Em.Blue = 0.0;
  a = 1.0 - Pig.Filter;
  Att = a;
  a = a * F->Ambient;
  if (a != 0.0)
    {
    Em.Red   = a * Pig.Red;
    Em.Green = a * Pig.Green;
    Em.Blue  = a * Pig.Blue;
    }

  /* Diffuse */
  if (F->Diffuse != 0.0 || F->Phong != 0.0)
    {
    R.Initial = I->IPoint;
    R.Quadric_Constants_Cached = 0;
    for (k = 1, L = Lights; L != 0; L = L->Next_Light_Source, k++)
      {
      DBL dx, dy, dz, d, c;

      if (fabs (L->Colour.Red) < BLACK && fabs (L->Colour.Green) < BLACK
          && fabs (L->Colour.Blue) < BLACK)
        continue;
      dx = L->Center.x - I->IPoint.x;
      dy = L->Center.y - I->IPoint.y;
      dz = L->Center.z - I->IPoint.z;
      d = sqrt_ (dx * dx + dy * dy + dz * dz);
      t = 1.0 / d;
      R.Direction.x = dx * t;
      R.Direction.y = dy * t;
      R.Direction.z = dz * t;
      c = N.x * R.Direction.x + N.y * R.Direction.y + N.z * R.Direction.z;
      if (c < 0.0)
        {
        if (!(Object->Type & DOUBLE_ILLUMINATE))   /* DOUBLE_ILLUMINATE */
          continue;
        c = -c;
        }
      LC = L->Colour;
      if (Ft != 0 && k <= MAX_LIGHTS && Ft->Known[k]
          && Outside_All (Ft, k, &I->IPoint)
          && (N_Planes == 1 || Planes_Clear ((PLANE *) Object, &R, d)))
        Shadow_Ray_Tests++;         /* nothing can be in the way */
      else
        {
        Shadow_Test_Flag = 1;
        Block_Point_Light (L, d, &R, &LC);
        Shadow_Test_Flag = 0;
        if (!(fabs (LC.Red) > BLACK || fabs (LC.Green) > BLACK || fabs (LC.Blue) > BLACK))
          continue;
        /* the call may have changed the registers' extra bits: again */
        c = N.x * R.Direction.x + N.y * R.Direction.y + N.z * R.Direction.z;
        if (c < 0.0)
          c = -c;
        }
      if (F->Phong > 0.0)
        {
        Phong (F, &R.Direction, &Ray->Direction, &N, &Em, &LC, &Pig);
        c = N.x * R.Direction.x + N.y * R.Direction.y + N.z * R.Direction.z;
        if (c < 0.0)
          c = -c;
        }
      if (F->Diffuse > 0.0)
        {
        if (F->Brilliance != 1.0)
          c = Power (c, F->Brilliance);
        c = F->Diffuse * Att * c;
        Em.Red   = c * Pig.Red   * LC.Red   + Em.Red;
        Em.Green = c * Pig.Green * LC.Green + Em.Green;
        Em.Blue  = c * Pig.Blue  * LC.Blue  + Em.Blue;
        }
      }
    }

  Colour->Red   += Em.Red;
  Colour->Green += Em.Green;
  Colour->Blue  += Em.Blue;

  /* Reflect */
  if (F->Reflection != 0.0)
    {
    COLOUR *T = &Em;

    Reflected_Rays_Traced++;
    if (Ft != 0 && camera && Ft->Known[0] && N_Planes == 1 && Max_Trace_Level >= 1.0
        && Outside_All (Ft, 0, &I->IPoint))
      {                             /* the reflected ray sees the background */
      Number_Of_Rays++;
      T = &Frame.Background_Colour;
      }
    else
      {
      DBL dx = Ray->Direction.x, dy = Ray->Direction.y, dz = Ray->Direction.z;
      DBL nx = N.x, ny = N.y, nz = N.z;

      a = dx * nx + dy * ny + dz * nz;
      if (a < 0.0)
        a = -a;
      else
        { nx = -nx; ny = -ny; nz = -nz; }
      dx = nx * a * 2.0 + dx;
      R.Direction.x = dx;
      R.Initial.x = dx * 0.002 + I->IPoint.x;
      dy = ny * a * 2.0 + dy;
      R.Direction.y = dy;
      R.Initial.y = dy * 0.002 + I->IPoint.y;
      dz = nz * a * 2.0 + dz;
      R.Direction.z = dz;
      R.Initial.z = dz * 0.002 + I->IPoint.z;
      Copy_Ray_Containers (&R, Ray);
      R.Quadric_Constants_Cached = 0;
      Em.Red = Em.Green = Em.Blue = Em.Filter = 0.0;
      if (Ft != 0 && camera && Ft->Known[0] && N_Planes > 1
          && Outside_All (Ft, 0, &I->IPoint))
        Empty_Ray = &R;           /* only the other planes */
      Trace_Level++;
      Trace (&R, &Em);
      Trace_Level--;
      if (Empty_Ray == &R)
        Empty_Ray = 0;
      }
    Colour->Red   = F->Reflection * T->Red   + Colour->Red;
    Colour->Green = F->Reflection * T->Green + Colour->Green;
    Colour->Blue  = F->Reflection * T->Blue  + Colour->Blue;
    }

  /* what is seen through the surface */
  if (fabs (Pig.Filter) > BLACK && (Quality_Flags & 16))
    {
    COLOUR B;
    B.Red = B.Green = B.Blue = B.Filter = 0.0;
    Refract (Tex, &I->IPoint, Ray, F->Refraction > 0.0 ? &N : 0, &B);
    Colour->Red   = Pig.Red   * B.Red   * Pig.Filter + Colour->Red;
    Colour->Green = Pig.Green * B.Green * Pig.Filter + Colour->Green;
    Colour->Blue  = Pig.Blue  * B.Blue  * Pig.Filter + Colour->Blue;
    }
  }
