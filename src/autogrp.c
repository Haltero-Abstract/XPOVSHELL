/****************************************************************************
*                autogrp.c      (included by boxfast.c)
*
*  Automatic groups.  POV-Ray 2.2 breaks a top level union without bounded_by
*  into its objects, and searches many loose objects with a priority queue in
*  doubles.  Here the loose objects that are close to each other are put, once
*  the scene is parsed, in a tree of small groups with a bounding sphere; the
*  boxes of a group get the integer tables of a hand written union.
*
*  The original search is kept, and still decides in every doubtful case (two
*  objects at the same depth, transparent or shadowless objects, points too
*  close to a surface or to the light): the picture stays the same.
*
*  POVAUTO=0 in the environment switches the groups off.
*
*  Modified and unofficial version of POV-Ray 2.2, see POVLEGAL.DOC.
*****************************************************************************/
extern int Use_Slabs, Quality_Flags;
extern long Shadow_Ray_Tests;

#define CELL_MAX   8                /* objects of a group                */
#define CELL_BOXES 3                /* boxes needed for integer tables   */
#define MAX_LOOSE  12               /* planes, very large objects        */
#define MIN_AUTO   10               /* finite objects, without slabs     */
#define MIN_SLABS  6                /* the same, when slabs are in use   */
#define DOUBT      2.0e-3

/* Bounding sphere, with what depends on the origin of the ray ------------- */
typedef struct
  {
  DBL    ox, oy, oz, c;             /* for the origin number Serial      */
  long   Serial;
  VECTOR Centre;
  DBL    R, R2;
  RECT   Rect;
  } BALL;

typedef struct { OBJECT *o; BALL *B; } ITEM;    /* B = 0: test it directly */

typedef struct
  {
  BALL     B;
  OBJECT   *b;                      /* the bounding box itself           */
  int      Skip, Count;             /* next node if missed; objects      */
  GROUP    *g;                      /* leaves: boxes, then the others    */
  ITEM     *o;
  int      n;
  } NODE;

static NODE   *Node = 0;
static int    N_Node = 0, N_Loose = 0;
int           BoxFast_Auto = 0;
static OBJECT *Loose[MAX_LOOSE];
static int    Sort_Axis;
static long   Origin_Key[6], Serial = 0;
static int    Shadow_On, Try, Wasted;
static struct { LIGHT_SOURCE *L; int Node; OBJECT *o; } Last_Block[4];

static DBL Mid (OBJECT *o, int a)
  {
  return (&o->Bounds.Lower_Left.x)[a] + 0.5 * (&o->Bounds.Lengths.x)[a];
  }

static DBL Size (OBJECT *o)
  {
  VECTOR *l = &o->Bounds.Lengths, *p = &o->Bounds.Lower_Left;
  DBL s = l->x;
  if (l->y > s) s = l->y;
  if (l->z > s) s = l->z;
  if (l->x < 0.0 || l->y < 0.0 || l->z < 0.0 || fabs (p->x) > 1.0e4
      || fabs (p->y) > 1.0e4 || fabs (p->z) > 1.0e4)
    return 1.0e30;
  return s;
  }

static int Cmp (const void *a, const void *b)
  {
  DBL x = Mid (*(OBJECT **) a, Sort_Axis), y = Mid (*(OBJECT **) b, Sort_Axis);
  return x < y ? -1 : x > y;
  }

static int Plain_Box (OBJECT *o)
  {
  return Is_Box (o) && o->Bound == 0 && o->Clip == 0 && !((BOX *) o)->Inverted;
  }

static BOX *Volume (OBJECT **v, int n, VECTOR *mlo, VECTOR *mhi, BALL *B)
  {
  BOX  *b;
  VECTOR lo, hi;
  XMETHODS *x;
  int  i, a;

  if ((b = (BOX *) MALLOC (sizeof (BOX))) == 0)
    return 0;
  lo.x = lo.y = lo.z = mlo->x = mlo->y = mlo->z = 1.0e30;
  hi.x = hi.y = hi.z = mhi->x = mhi->y = mhi->z = -1.0e30;
  for (i = 0; i < n; i++)
    for (a = 0; a < 3; a++)
      {
      DBL l = (&v[i]->Bounds.Lower_Left.x)[a], h = l + (&v[i]->Bounds.Lengths.x)[a];
      DBL m = 1.0e-4 + 1.0e-6 * (fabs (l) + fabs (h)), c = 0.5 * (l + h);
      l -= m; h += m;
      if (l < (&lo.x)[a]) (&lo.x)[a] = l;
      if (h > (&hi.x)[a]) (&hi.x)[a] = h;
      if (c < (&mlo->x)[a]) (&mlo->x)[a] = c;
      if (c > (&mhi->x)[a]) (&mhi->x)[a] = c;
      }
  for (i = 0; i < (int) sizeof (BOX); i++)
    ((char *) b)[i] = 0;
  b->Methods = &Box_Methods;
  b->Type = v[0]->Type;
  b->bounds[0] = lo;
  b->bounds[1] = hi;
  Prepare_Bound ((OBJECT *) b);
  if (b->Methods == &Box_Methods)
    return 0;
  x = (XMETHODS *) b->Methods;
  B->Centre = x->Centre;
  B->R2 = x->Radius2;
  B->R = sqrt_ (x->Radius2);
  B->Rect = x->Rect;
  B->Serial = -1;
  return b;
  }

/* Builds the node of the objects v[0..n-1]; 0 if something is missing. */
static int Build_Node (OBJECT **v, int n)
  {
  NODE *d = &Node[N_Node++];
  VECTOR mlo, mhi, x, y;
  int  i, j, a;

  if ((d->b = (OBJECT *) Volume (v, n, &mlo, &mhi, &d->B)) == 0)
    return 0;
  d->Count = n;
  d->g = 0;
  d->o = 0;
  d->n = 0;
  if (n > CELL_MAX)
    {                               /* two halves, along the longest axis */
    OBJECT **w = v + n / 2;
    DBL c;
    Sort_Axis = 0;
    if (mhi.y - mlo.y > mhi.x - mlo.x) Sort_Axis = 1;
    if (mhi.z - mlo.z > (&mhi.x)[Sort_Axis] - (&mlo.x)[Sort_Axis]) Sort_Axis = 2;
    a = Sort_Axis;
    qsort ((void *) v, n, sizeof (OBJECT *), Cmp);
    c = 0.5 * (Mid (w[-1], a) + Mid (w[0], a));
    if ((&Frame.Camera->Location.x)[a] < c)
      i = Build_Node (v, n / 2) && Build_Node (w, n - n / 2);
    else                            /* the half of the camera comes first */
      i = Build_Node (w, n - n / 2) && Build_Node (v, n / 2);
    if (!i)
      return 0;
    }
  else
    {                               /* boxes with the same transformation first */
    TRANSFORM *T = 0;
    int best = 0;
    for (i = 0; i < n; i++)
      if (Plain_Box (v[i]))
        {
        int k = 0;
        for (j = 0; j < n; j++)
          if (Plain_Box (v[j]) && ((BOX *) v[j])->Trans == ((BOX *) v[i])->Trans)
            k++;
        if (k > best) { best = k; T = ((BOX *) v[i])->Trans; }
        }
    if (best >= CELL_BOXES)
      {
      for (i = j = 0; i < n; i++)
        if (Plain_Box (v[i]) && ((BOX *) v[i])->Trans == T)
          {
          OBJECT *t = v[i];
          for (a = i; a > j; a--) v[a] = v[a-1];
          v[j++] = t;
          }
      if ((d->g = Make_Group (v, best)) != 0)
        { v += best; n -= best; }
      }
    d->n = n;
    if (n > 0 && (d->o = (ITEM *) MALLOC (n * sizeof (ITEM))) == 0)
      return 0;
    for (i = 0; i < n; i++)
      {
      d->o[i].o = v[i];
      d->o[i].B = 0;
      if (d->Count == 1 || v[i]->Bound != 0
          || (v[i]->Methods == &Sphere_Methods && v[i]->Clip == 0)
          || (Plain_Box (v[i]) && ((BOX *) v[i])->Trans == 0))
        continue;                   /* its own test is as fast */
      if ((d->o[i].B = (BALL *) MALLOC (sizeof (BALL))) == 0
          || Volume (v + i, 1, &x, &y, d->o[i].B) == 0)
        return 0;
      }
    }
  d->Skip = N_Node;
  return 1;
  }

static void Auto_Init (void)
  {
  OBJECT *o, **v;
  DBL lo[3], hi[3], ext = 0.0;
  int n = 0, m = 0, a, i;
  char *e = getenv ("POVAUTO");

  BoxFast_Auto = N_Node = N_Loose = Try = Wasted = 0;
  Shadow_On = 1;
  for (i = 0; i < 4; i++)
    Last_Block[i].L = 0;
  if ((e != 0 && e[0] == '0') || (Quality_Flags & Q_QUICKC) || !(Quality_Flags & Q_SHADOW))
    return;
  for (a = 0; a < 3; a++) { lo[a] = 1.0e30; hi[a] = -1.0e30; }

#define FINITE(o)  (Size (o) < 1.0e4)
  for (o = Frame.Objects; o != 0; o = o->Sibling)
    {
    if (o->Methods == &Light_Source_Methods)
      return;                       /* looks_like: leave it to the original */
    n++;
    if (FINITE (o))
      for (a = 0; a < 3; a++)
        {
        DBL c = Mid (o, a);
        if (c < lo[a]) lo[a] = c;
        if (c > hi[a]) hi[a] = c;
        }
    }
  for (a = 0; a < 3; a++)
    if (hi[a] - lo[a] > ext) ext = hi[a] - lo[a];
  if (n < MIN_SLABS || (v = (OBJECT **) MALLOC (n * sizeof (OBJECT *))) == 0)
    return;
  for (o = Frame.Objects; o != 0; o = o->Sibling)
    if (!FINITE (o) || (Size (o) > 0.6 * ext && N_Loose < 4))
      {
      if (N_Loose >= MAX_LOOSE)
        return;
      Loose[N_Loose++] = o;
      }
    else
      v[m++] = o;
  if (m < (Use_Slabs ? MIN_SLABS : MIN_AUTO))
    return;
  if ((Node = (NODE *) MALLOC (2 * m * sizeof (NODE))) == 0 || !Build_Node (v, m))
    return;
  BoxFast_Auto = 1;
  }

/* ------------------------------------------------------------------------ */

/* Gives a number to the origin of the ray. */
static __inline__ void Number_Origin (RAY *Ray)
  {
  const long *r = (const long *) Ray;
  long *k = Origin_Key;

  if (r[1] == k[1] && r[5] == k[5] && r[3] == k[3] && r[0] == k[0]
      && r[4] == k[4] && r[2] == k[2])
    return;
  k[0] = r[0]; k[1] = r[1]; k[2] = r[2]; k[3] = r[3]; k[4] = r[4]; k[5] = r[5];
  Serial++;
  }

/* FALSE only if the ray certainly misses the ball before the distance Max. */
static __inline__ int Hits_Ball (BALL *B, RAY *Ray, DBL Max)
  {
  DBL b;

  if (B->Serial != Serial)
    {
    DBL ox, oy, oz;
    B->Serial = Serial;
    B->ox = ox = B->Centre.x - Ray->Initial.x;
    B->oy = oy = B->Centre.y - Ray->Initial.y;
    B->oz = oz = B->Centre.z - Ray->Initial.z;
    B->c = ox * ox + oy * oy + oz * oz - B->R2;
    }
  if (*(long *) &B->c <= 0)
    return 1;
  b = B->ox * Ray->Direction.x + B->oy * Ray->Direction.y + B->oz * Ray->Direction.z;
  return b > 0.0 && b * b >= B->c && b - B->R <= Max;
  }

/* Trace (render.c): 1 = hit, 0 = nothing, -1 = ask the original search. */
int BoxFast_Trace (RAY *Ray, INTERSECTION *Best)
  {
  DBL best = 1.0e30, second = 1.0e30;
  INTERSECTION I;
  int i, j, camera, found = 0;
  long px = Pix_X, py = Pix_Y;

  camera = (Trace_Level == 0 && Ray == Pix_Ray && Rects);

#define CANDIDATE                                                           \
    if (I.Depth < best)                                                     \
      { second = best; best = I.Depth; *Best = I; found = 1; }              \
    else if (I.Depth < second) second = I.Depth;

  for (i = 0; i < N_Loose; i++)
    if (Intersection (&I, Loose[i], Ray))
      { CANDIDATE }

  Number_Origin (Ray);
  if (Ray != Empty_Ray)
    for (i = 0; i < N_Node; )
      {
      NODE *d = &Node[i];
      if (   (camera && d->B.Rect.Obj != 0 && OUTSIDE (&d->B.Rect))
          || !Hits_Ball (&d->B, Ray, best))
        {
        i = d->Skip;
        continue;
        }
      i++;
      if (d->g != 0 && Group_Run (d->g, Ray))
        {
        DBL g1 = Best_Depth, g2 = Best_Second;
        if (g1 < best)
          {
          second = (g2 < best) ? g2 : best;
          best = g1;
          found = 1;
          Best->Depth = g1;
          Best->IPoint.x = g1 * Ray->Direction.x + Ray->Initial.x;
          Best->IPoint.y = g1 * Ray->Direction.y + Ray->Initial.y;
          Best->IPoint.z = g1 * Ray->Direction.z + Ray->Initial.z;
          Best->NFlag = 0;
          Best->Object = Best_Object;
          }
        else if (g1 < second)
          second = g1;
        }
      for (j = 0; j < d->n; j++)
        {
        BALL *B = d->o[j].B;
        if (B != 0 && ((camera && B->Rect.Obj != 0 && OUTSIDE (&B->Rect))
                       || !Hits_Ball (B, Ray, best)))
          continue;
        if (Intersection (&I, d->o[j].o, Ray))
          { CANDIDATE }
        }
      }
  if (found && second - best <= 1.0e-7 * (1.0 + best))
    return -1;                      /* two surfaces at the same place */
  return found;
  }

/* TRUE if no light goes through the surface at that point.  In that case the
   original multiplies the light by zero, whatever else is in the way. */
static int Opaque (OBJECT *o, DBL depth, RAY *Ray)
  {
  TEXTURE *t = o->Texture;
  INTERSECTION I;
  COLOUR C;

  if (t == 0)
    return 0;
  if (t->Type == PNF_TEXTURE && t->Next_Layer == 0 && t->Pigment != 0
      && t->Pigment->Type == COLOUR_PIGMENT)
    return *(long *) &t->Pigment->Colour1->Filter == 0;
  I.Object = o;
  I.Depth = depth;
  I.NFlag = 0;
  I.IPoint.x = depth * Ray->Direction.x + Ray->Initial.x;
  I.IPoint.y = depth * Ray->Direction.y + Ray->Initial.y;
  I.IPoint.z = depth * Ray->Direction.z + Ray->Initial.z;
  Make_ColourA (&C, 1.0, 1.0, 1.0, 1.0);
  Filter_Shadow_Ray (&I, &C);
  return C.Red == 0.0 && C.Green == 0.0 && C.Blue == 0.0;
  }

/* What a hit at depth d means for a light at distance L. */
#define JUDGE(d, obj)                                                       \
  if (d < L + DOUBT)                                                        \
    {                                                                       \
    if (d > DOUBT && d < L - DOUBT && !(obj)->No_Shadow_Flag                \
        && Opaque (obj, d, Ray))                                            \
      return 1;                                                             \
    doubt = 1;                                                              \
    }

/* 1 = in the shadow, 0 = lit, -1 = see the original. */
static int Shadow_Node (NODE *d, RAY *Ray, DBL L)
  {
  int j, doubt = 0;
  INTERSECTION I;

  if (d->g != 0 && Group_Run (d->g, Ray))
    { JUDGE (Best_Depth, Best_Object) }
  for (j = 0; j < d->n; j++)
    if ((d->o[j].B == 0 || Hits_Ball (d->o[j].B, Ray, L + DOUBT))
        && Intersection (&I, d->o[j].o, Ray))
      { JUDGE (I.Depth, I.Object) }
  return -doubt;
  }

static int Shadow_Loose (OBJECT *o, RAY *Ray, DBL L)
  {
  INTERSECTION I;
  int doubt = 0;
  if (Intersection (&I, o, Ray))
    { JUDGE (I.Depth, I.Object) }
  return -doubt;
  }

/* Block_Point_Light (lighting.c): 1 = decided, 0 = ask the original. */
int BoxFast_Shadow (LIGHT_SOURCE *Light, DBL L, RAY *Ray, COLOUR *Colour)
  {
  int i, k, r, doubt = 0;

  if (!Shadow_On)
    return 0;
  if (++Try == 400)
    {                               /* much glass: not worth trying */
    if (Wasted > 100)
      Shadow_On = 0;
    Try = Wasted = 0;
    }
  Number_Origin (Ray);
  for (k = 0; k < 3 && Last_Block[k].L != Light && Last_Block[k].L != 0; k++) ;
  if (Last_Block[k].L == Light)
    {                               /* the last obstacle, often the same */
    if (Last_Block[k].o != 0)
      r = Shadow_Loose (Last_Block[k].o, Ray, L);
    else
      r = Hits_Ball (&Node[Last_Block[k].Node].B, Ray, L + DOUBT)
          ? Shadow_Node (&Node[Last_Block[k].Node], Ray, L) : 0;
    if (r > 0)
      goto black;
    }
  for (i = 0; i < N_Loose; i++)
    if ((r = Shadow_Loose (Loose[i], Ray, L)) > 0)
      {
      Last_Block[k].L = Light;
      Last_Block[k].o = Loose[i];
      goto black;
      }
    else
      doubt |= r;
  for (i = 0; i < N_Node; )
    {
    NODE *d = &Node[i];
    if (!Hits_Ball (&d->B, Ray, L + DOUBT))
      {
      i = d->Skip;
      continue;
      }
    if ((r = Shadow_Node (d, Ray, L)) > 0)
      {
      Last_Block[k].L = Light;
      Last_Block[k].o = 0;
      Last_Block[k].Node = i;
      goto black;
      }
    doubt |= r;
    i++;
    }
  if (doubt)
    { Wasted++; return 0; }
  Shadow_Ray_Tests++;
  return 1;

black:
  Shadow_Ray_Tests++;
  Make_Colour (Colour, 0.0, 0.0, 0.0);
  return 1;
  }

/* Number of groups, for POVRAY.LOG. */
int BoxFast_Groups ()
  {
  int i, n = 0;
  if (BoxFast_Auto)
    for (i = 0; i < N_Node; i++)
      if (Node[i].Skip == i + 1)
        n++;
  return n;
  }

/* The volumes used by the footprints (shade.c): nodes with few objects. */
static int Auto_Volumes (OBJECT **v, int max)
  {
  int limit, i, n;

  for (limit = 1; ; limit += 1 + limit / 4)
    {
    for (i = n = 0; i < N_Node && n <= max; )
      if (Node[i].Count <= limit || Node[i].Skip == i + 1)
        {
        if (n < max) v[n] = Node[i].b;
        n++;
        i = Node[i].Skip;
        }
      else
        i++;
    if (n <= max)
      return n;
    if (limit > 10000)
      return max + 1;
    }
  }
