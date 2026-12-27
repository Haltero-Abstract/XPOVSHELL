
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

