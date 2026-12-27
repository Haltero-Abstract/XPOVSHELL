/*
 * XPOVSHELL (XPOVSHEL.PRG) - front end for POV-Ray 2.2 (Atari Falcon port)
 *
 *   - picks a .POV scene with the GEM file selector
 *   - lets you set every command-line option of POVRAY.TTP
 *   - runs POVRAY.TTP (looked for in the folder you started POVSHELL from)
 *   - remembers the settings in XPOVSHEL.CFG (reads an older POVSHELL.CFG too)
 *
 * Text mode (VT52, 40 columns) + the AES file selector, so it runs on any
 * TOS/EmuTOS/MiNT without needing a resource file.
 *
 * Test hook: if XPOVSHEL.CFG contains "AUTORUN=1" the program launches
 * the render at once, without any interaction.
 */
#include <mint/osbind.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ------------------------------------------------------------- trace -- */
/* XPOVSHEL.LOG (current folder) : what happened, to find why a start fails */
static char Logpath[200] = "XPOVSHEL.LOG";   /* absolute once main() knows the folder */

static void trace_s (const char *what, const char *str)
{
    char line[160];
    long h;
    snprintf (line, sizeof line, "%s [%s]\r\n", what, str ? str : "(null)");
    h = Fopen (Logpath, 2);
    if (h < 0) h = Fcreate (Logpath, 0);
    if (h < 0) return;
    Fseek (0, (short) h, 2);
    Fwrite ((short) h, (long) strlen (line), line);
    Fclose ((short) h);
}

static void trace (const char *fmt, long a, long b)
{
    char line[96];
    long h;
    snprintf (line, sizeof line, fmt, a, b);
    strcat (line, "\r\n");
    h = Fopen (Logpath, 2);
    if (h < 0) h = Fcreate (Logpath, 0);
    if (h < 0) return;
    Fseek (0, (short) h, 2);
    Fwrite ((short) h, (long) strlen (line), line);
    Fclose ((short) h);
}

/* --------------------------------------------------------------- _FPU -- */
static char Used[16] = "POVRAY.TTP";
static long fpu_cookie;
static long read_fpu (void)
{
    long *jar = *(long **) 0x5A0L;
    fpu_cookie = 0;
    if (jar) while (jar[0]) { if (jar[0] == 0x5F465055L) { fpu_cookie = jar[1]; break; } jar += 2; }
    return 0;
}
static int has_fpu (void) { Supexec (read_fpu); return (fpu_cookie >> 16) != 0; }

/* ----------------------------------------------------------- language -- */
/* French texts on a French TOS, English ones on any other.  The language is
   bits 8-15 of the _AKP cookie (TOS 4, EmuTOS, MiNT), else the country in the
   header of the ROM.  lang=fr or lang=en in XPOVSHEL.CFG forces the choice. */
static int  French = 0;
static char Lang[8] = "auto";               /* auto / fr / en */
static long tos_country;
#define TR(fr,en) (French ? (fr) : (en))

static long read_country (void)
{
    long *jar = *(long **) 0x5A0L;
    char *sys = *(char **) 0x4F2L;          /* OS header, possibly a copy in RAM */
    tos_country = -1;
    if (jar) while (jar[0]) {
        if (jar[0] == 0x5F414B50L) { tos_country = (jar[1] >> 8) & 0xFF; return 0; }
        jar += 2;
    }
    sys = *(char **) (sys + 8);             /* os_beg: the header in ROM */
    tos_country = *(unsigned short *) (sys + 0x1C) >> 1;
    return 0;
}
static void set_language (void)
{
    if (tolower (Lang[0]) == 'f') French = 1;
    else if (tolower (Lang[0]) == 'e') French = 0;
    else {
        Supexec (read_country);
        French = tos_country == 2 || tos_country == 7;      /* France, French-speaking Switzerland */
    }
}

/* ---------------------------------------------------------------- AES -- */
static short a_ctrl[5], a_glob[15], a_in[16], a_out[8];
static void *a_ain[4], *a_aout[2];
static void *a_pb[6] = { a_ctrl, a_glob, a_in, a_out, a_ain, a_aout };

static void aes (short op, short nin, short nout, short naddr)
{
    register long d0 __asm__ ("d0") = 200;
    register void *d1 __asm__ ("d1") = a_pb;
    a_ctrl[0] = op; a_ctrl[1] = nin; a_ctrl[2] = nout; a_ctrl[3] = naddr; a_ctrl[4] = 0;
    __asm__ volatile ("trap #2" : "+d" (d0) : "d" (d1) : "d2", "a0", "a1", "a2", "memory", "cc");
}

static short appl_init (void) { aes (10, 0, 1, 0); return a_out[0]; }
static void appl_exit (void) { aes (19, 0, 1, 0); }
static short fsel_input (char *path, char *name, short *button)
{
    a_ain[0] = path; a_ain[1] = name;
    aes (90, 0, 2, 2);
    *button = a_out[1];
    return a_out[0];
}

/* ----------------------------------------------------------- settings -- */
#define LEN 80
typedef struct {
    char scene[LEN];      /* +I  full path                                */
    char outname[LEN];    /* +O  empty = automatic (scene name + .TGA)    */
    int  width, height;   /* +W +H                                        */
    char format;          /* +F  t / d / r                                */
    int  aa;              /* +A  on/off                                   */
    char aa_thr[12];      /*     threshold                                */
    int  jitter;          /* +J  on/off                                   */
    char jit_val[12];
    int  aa_depth;        /* +R  1..9                                     */
    int  disp;            /* +D  on/off                                   */
    char disp_fmt, disp_pal;
    char verbose;         /* +V  '0' = off, else 1..9 letters             */
    int  bound;           /* +MB threshold                                */
    char sr[12], er[12], sc[12], ec[12];   /* +SR +ER +SC +EC, empty = none */
    int  pause, abort_en, cont;            /* +P +X +C                      */
    char lib[LEN];        /* +L                                           */
    int  dsp;             /* POVDSP environment variable                  */
    int  draft;           /* draft mode: +U2 and +MB1                     */
    int  rt, rtstep;      /* interactive preview: +N<step>                */
    int  budget, bsecs, lite;  /* time budget mode: +G<secs>[L]            */
    char extra[LEN];      /* free extra options                           */
    int  autorun;
} SET;

static SET S;
static char Povdir[LEN + 8] = "";           /* folder of POVSHELL, for the .CFG */

static void defaults (void)
{
    memset (&S, 0, sizeof S);
    S.width = 320; S.height = 240; S.format = 't';
    strcpy (S.aa_thr, "0.3"); strcpy (S.jit_val, "0.4");
    S.aa_depth = 3; S.disp = 1; S.disp_fmt = '0'; S.disp_pal = '3';
    S.verbose = '1'; S.bound = 25; S.dsp = 1; S.bsecs = 30; S.rtstep = 8;
}

static short inset_w = 160, inset_h = 96;       /* pixels of the preview box (set after the layout) */
static int pv_mesh = 0;                          /* 1 = export POVPREV.MSH for POVVIEW (with pv_mode) */
static int pv_mode = 0;                          /* 1 = render the small preview image into POVPREV.DMP */
static void pv_dims (int *pw, int *ph)
{
    int w = inset_w > 208 ? 208 : inset_w, h;
    if (S.width < 1 || S.height < 1) { *pw = 160; *ph = 96; return; }
    h = (int) ((long) w * S.height / S.width);
    if (h > inset_h) { h = inset_h; w = (int) ((long) h * S.width / S.height); }
    if (h > 160) h = 160;
    w &= ~1; h &= ~1;
    if (w < 16) w = 16;
    if (h < 8) h = 8;
    *pw = w; *ph = h;
}

/* Build the command-line pieces.  argv[] strings are placed in 'buf'.   */
static int build_args (char **argv, char *buf, int bufsize)
{
    int n = 0, used = 0;
    char tmp[LEN + 8];
    char *s;
#define ADD(...) do { snprintf (tmp, sizeof tmp, __VA_ARGS__); \
        if (used + (int) strlen (tmp) + 1 < bufsize) { s = buf + used; strcpy (s, tmp); \
        used += (int) strlen (tmp) + 1; argv[n++] = s; } } while (0)

    {   /* scene: only the file name; the working directory is its folder */
        char *p = strrchr (S.scene, '\\');
        ADD ("+I%s", p ? p + 1 : S.scene);
    }
    if (pv_mode) {                      /* small, fast image for the inset */
        int pw, ph;
        pv_dims (&pw, &ph);
        ADD ("+OPOVPREV.DMP"); ADD ("+W%d", pw); ADD ("+H%d", ph); ADD ("+FD"); ADD ("-D"); ADD ("-V");
        ADD ("+MB%d", S.draft ? 1 : S.bound);
        ADD ("+G%d%s", 4, S.lite ? "L" : "");
        if (S.lib[0]) ADD ("+L%s", S.lib);
        argv[n] = NULL;
        return n;
    }
    if (S.outname[0]) ADD ("+O%s", S.outname);
    else {
        char o[LEN], *p = strrchr (S.scene, '\\'), *d;
        strcpy (o, p ? p + 1 : S.scene);
        d = strrchr (o, '.'); if (d) *d = 0;
        strcat (o, S.format == 'd' ? ".DMP" : S.format == 'r' ? ".RAW" : ".TGA");
        ADD ("+O%s", o);
    }
    if (S.rt && S.width > 0 && S.height > 0) {      /* preview: 320 wide, same aspect ratio */
        ADD ("+W%d", 320);
        ADD ("+H%d", (int) ((320L * S.height / S.width) & ~1L));
    } else {
        ADD ("+W%d", S.width);
        ADD ("+H%d", S.height);
    }
    ADD ("+F%c", S.format);
    if (S.aa) ADD ("+A%s", S.aa_thr);
    if (S.aa && S.jitter) ADD ("+J%s", S.jit_val);
    if (S.aa) ADD ("+R%d", S.aa_depth);
    if (S.disp) ADD ("+D%c%c", S.disp_fmt, S.disp_pal);
    if (S.verbose != '0') ADD ("+V%c", S.verbose);
    ADD ("+MB%d", S.draft ? 1 : S.bound);
    if (S.draft) ADD ("+U2");
    if (S.rt) ADD ("+N%d", S.rtstep > 0 ? S.rtstep : 8);
    if (S.budget) ADD ("+G%d%s", S.bsecs > 0 ? S.bsecs : 30, S.lite ? "L" : "");
    if (S.sr[0]) ADD ("+SR%s", S.sr);
    if (S.er[0]) ADD ("+ER%s", S.er);
    if (S.sc[0]) ADD ("+SC%s", S.sc);
    if (S.ec[0]) ADD ("+EC%s", S.ec);
    if (S.pause) ADD ("+P");
    if (S.abort_en) ADD ("+X");
    if (S.cont) ADD ("+C");
    if (S.lib[0]) ADD ("+L%s", S.lib);
    if (S.extra[0]) {            /* split the free text on spaces */
        static char ex[LEN];
        char *t;
        strcpy (ex, S.extra);
        for (t = strtok (ex, " "); t; t = strtok (NULL, " ")) ADD ("%s", t);
    }
    argv[n] = NULL;
    return n;
}

/* ---------------------------------------------------------------- IO ---- */
static void put (const char *s) { Cconws (s); }
static void cls (void) { put ("\033E"); }
static void nl (void) { put ("\r\n"); }

static void ask (const char *prompt, char *dst, int max)
{
    char b[LEN + 2];
    put (prompt); put (" ["); put (dst); put ("]\r\n> ");
    b[0] = (char) (max - 1); b[1] = 0;
    Cconrs (b);
    nl ();
    if (b[1] > 0) { memcpy (dst, b + 2, (size_t) b[1]); dst[(int) b[1]] = 0; }
}

static int ask_int (const char *prompt, int cur)
{
    char b[12];
    snprintf (b, sizeof b, "%d", cur);
    ask (prompt, b, sizeof b);
    return atoi (b);
}

static int key (void) { return (int) (Cconin () & 0xFF); }

/* ------------------------------------------------------------ cfg file -- */
static void cfg_path (char *dst)
{
    snprintf (dst, LEN + 16, "%sXPOVSHEL.CFG", Povdir);
}

static void cfg_save (void)
{
    char p[LEN + 16];
    FILE *f;
    cfg_path (p);
    f = fopen (p, "w");
    if (!f) return;
    fprintf (f, "scene=%s\r\noutname=%s\r\nwidth=%d\r\nheight=%d\r\nformat=%c\r\n", S.scene, S.outname, S.width, S.height, S.format);
    fprintf (f, "aa=%d\r\naa_thr=%s\r\njitter=%d\r\njit_val=%s\r\naa_depth=%d\r\n", S.aa, S.aa_thr, S.jitter, S.jit_val, S.aa_depth);
    fprintf (f, "disp=%d\r\ndisp_fmt=%c\r\ndisp_pal=%c\r\nverbose=%c\r\nbound=%d\r\n", S.disp, S.disp_fmt, S.disp_pal, S.verbose, S.bound);
    fprintf (f, "sr=%s\r\ner=%s\r\nsc=%s\r\nec=%s\r\n", S.sr, S.er, S.sc, S.ec);
    fprintf (f, "pause=%d\r\nabort=%d\r\ncont=%d\r\nlib=%s\r\ndsp=%d\r\nextra=%s\r\ndraft=%d\r\nbudget=%d\r\nbsecs=%d\r\nlite=%d\r\nrt=%d\r\nrtstep=%d\r\n", S.pause, S.abort_en, S.cont, S.lib, S.dsp, S.extra, S.draft, S.budget, S.bsecs, S.lite, S.rt, S.rtstep);
    fprintf (f, "lang=%s\r\n", Lang);
    fclose (f);
}

static void cfg_load (void)
{
    char p[LEN + 16], line[160], *v;
    FILE *f;
    cfg_path (p);
    f = fopen (p, "r");
    if (!f) {                               /* settings of the versions named POVSHELL */
        snprintf (p, sizeof p, "%sPOVSHELL.CFG", Povdir);
        f = fopen (p, "r");
    }
    if (!f) return;
    while (fgets (line, sizeof line, f)) {
        size_t n = strlen (line);
        while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
        v = strchr (line, '=');
        if (!v) continue;
        *v++ = 0;
        if (!strcmp (line, "lang")) { strncpy (Lang, v, sizeof Lang - 1); continue; }
#define STR(k,f) if (!strcmp (line, k)) { strncpy (S.f, v, sizeof S.f - 1); continue; }
#define INT(k,f) if (!strcmp (line, k)) { S.f = atoi (v); continue; }
#define CHR(k,f) if (!strcmp (line, k)) { S.f = v[0]; continue; }
        STR ("scene", scene) STR ("outname", outname) INT ("width", width) INT ("height", height)
        CHR ("format", format) INT ("aa", aa) STR ("aa_thr", aa_thr) INT ("jitter", jitter)
        STR ("jit_val", jit_val) INT ("aa_depth", aa_depth) INT ("disp", disp)
        CHR ("disp_fmt", disp_fmt) CHR ("disp_pal", disp_pal) CHR ("verbose", verbose)
        INT ("bound", bound) STR ("sr", sr) STR ("er", er) STR ("sc", sc) STR ("ec", ec)
        INT ("pause", pause) INT ("abort", abort_en) INT ("cont", cont) STR ("lib", lib)
        INT ("dsp", dsp) INT ("draft", draft) INT ("budget", budget) INT ("bsecs", bsecs) INT ("lite", lite) INT ("rt", rt) INT ("rtstep", rtstep) STR ("extra", extra) INT ("autorun", autorun)
    }
    fclose (f);
}

/* --------------------------------------------------------------- run ---- */
static int run_povray (void)
{
    char *argv[40];
    static char abuf[1024];
    static char env[1400];
    char cmd[128], prog[LEN + 16], *e = env;
    int n, i, total = 0;
    long rc;

    if (!S.scene[0]) { trace ("run: no scene", 0, 0); put ("No scene chosen.\r\n"); return -1; }
    n = build_args (argv, abuf, sizeof abuf);

    /* the working folder is the scene's folder */
    {
        char dir[LEN], *p = strrchr (S.scene, '\\');
        if (p) {
            size_t k = (size_t) (p - S.scene);
            memcpy (dir, S.scene, k); dir[k] = 0;
            if (dir[1] == ':') Dsetdrv (toupper (dir[0]) - 'A');
            Dsetpath (dir[1] == ':' ? dir + 2 : dir);
            if (k == 2 && dir[1] == ':') Dsetpath ("\\");
        }
    }

    {   /* with an FPU: POVRAY.TTP ; without: POVSOFT.TTP (software floating point) */
        int fpu = has_fpu ();
        const char *first = fpu ? "POVRAY.TTP" : "POVSOFT.TTP";
        const char *second = fpu ? "POVSOFT.TTP" : NULL;
        snprintf (prog, sizeof prog, "%s%s", Povdir, first);
        trace_s ("looking for", prog);
        if (Fsfirst (prog, 0) != 0 && second) {
            snprintf (prog, sizeof prog, "%s%s", Povdir, second);
            first = second;
        }
        if (Fsfirst (prog, 0) != 0) {
            trace_s ("NOT FOUND", prog);
            put (first); put (" not found next to XPOVSHEL.PRG");
            if (!fpu) put (" (this machine has no FPU: POVSOFT.TTP is needed)");
            put (".\r\n"); return -1;
        }
        strncpy (Used, first, sizeof Used - 1);
        trace ("running %ld (fpu=%ld)", (long) Used[3], fpu);
    }

    for (i = 0; i < n; i++) total += (int) strlen (argv[i]) + 1;
    if (!S.dsp) { strcpy (e, "POVDSP=0"); e += 9; }
    if (pv_mode && !pv_mesh) { strcpy (e, "POVLOG=0"); e += 9; }   /* mesh: redirected below */
    if (pv_mesh) { strcpy (e, "POVMESH=1"); e += 10; }

    if (total < 120) {                       /* classic command line */
        char *c = cmd + 1;
        *c = 0;
        for (i = 0; i < n; i++) { if (i) *c++ = ' '; strcpy (c, argv[i]); c += strlen (argv[i]); }
        cmd[0] = (char) (c - (cmd + 1));
    } else {                                 /* ARGV= extended argument passing */
        cmd[0] = 127; cmd[1] = 0;
        strcpy (e, "ARGV="); e += 6;
        strcpy (e, "povray"); e += 7;
        for (i = 0; i < n; i++) { strcpy (e, argv[i]); e += strlen (argv[i]) + 1; }
    }
    *e = 0;

    if (!pv_mode) {
        cls ();
        put ("Running "); put (Used); put (" ");
        for (i = 0; i < n; i++) { put (argv[i]); put (" "); }
        nl ();
    }
    {   char al[200]; al[0] = 0;
        for (i = 0; i < n && strlen (al) + strlen (argv[i]) + 2 < sizeof al; i++) { strcat (al, argv[i]); strcat (al, " "); }
        trace_s ("args", al);
        trace ("draft=%ld", (long) S.draft, 0);
    }
    if (pv_mode) {                       /* silent run: send the console output of the child to a file */
        /* two files: in a single one, the messages would overwrite the errors */
        long o1 = Fdup (1), o2 = Fdup (2), fo = Fcreate ("POVPREV.OUT", 0), fh = Fcreate ("POVPREV.LOG", 0);
        if (fh >= 0 && fo >= 0 && o1 >= 0 && o2 >= 0) {
            Fforce (1, (short) fo); Fforce (2, (short) fh);
            rc = Pexec (0, prog, cmd, env);
            Fforce (1, (short) o1); Fforce (2, (short) o2);
            Fclose ((short) fo); Fclose ((short) fh); Fclose ((short) o1); Fclose ((short) o2);
            Fdelete ("POVPREV.OUT");
            if (rc == 0) Fdelete ("POVPREV.LOG");      /* kept to explain an error */
        } else rc = Pexec (0, prog, cmd, env);
    } else
        rc = Pexec (0, prog, cmd, env);
    trace ("pexec returned %ld", rc, 0);
    if (!pv_mode) {
        char m[60];
        snprintf (m, sizeof m, "\r\nPOV-Ray ended (code %ld). Press a key.\r\n", rc);
        put (m);
    }
    return (int) rc;
}

/* -------------------------------------------------------------- menu ---- */
static const char *onoff (int v) { return v ? "ON" : "off"; }

static void pick_scene (void)
{
    char path[LEN + 16], name[16] = "";
    short button;
    char *p;
    if (S.scene[0] && (p = strrchr (S.scene, '\\'))) {
        size_t k = (size_t) (p - S.scene);
        memcpy (path, S.scene, k + 1); strcpy (path + k + 1, "*.POV");
    } else {
        strcpy (path, "C:\\*.POV");
    }
    if (appl_init () >= 0) {
        fsel_input (path, name, &button);
        appl_exit ();
        if (button && name[0]) {
            p = strrchr (path, '\\');
            if (p) {
                size_t k = (size_t) (p - path);
                memcpy (S.scene, path, k + 1);
                strcpy (S.scene + k + 1, name);
            }
        }
    } else {
        ask ("Scene full path (C:\\X\\Y.POV)", S.scene, LEN);
    }
}

static void show (void)
{
    char *argv[40];
    static char abuf[1024];
    char l[160];
    int n, i;
    const char *p = strrchr (S.scene, '\\');
    cls ();
    put ("POV-Ray 2.2 Falcon  (FPU+DSP)\r\n");
    put ("----------------------------------------\r\n");
    snprintf (l, sizeof l, "1 Scene   +I : %s\r\n", S.scene[0] ? (p ? p + 1 : S.scene) : "(none)"); put (l);
    snprintf (l, sizeof l, "2 Output  +O : %s\r\n", S.outname[0] ? S.outname : "(auto)"); put (l);
    snprintf (l, sizeof l, "3 Size  +W+H : %dx%d\r\n", S.width, S.height); put (l);
    snprintf (l, sizeof l, "4 Format  +F : %c (t/d/r)\r\n", S.format); put (l);
    snprintf (l, sizeof l, "5 Antialias+A: %s %s\r\n", onoff (S.aa), S.aa ? S.aa_thr : ""); put (l);
    snprintf (l, sizeof l, "6 Jitter  +J : %s %s\r\n", onoff (S.jitter), S.jitter ? S.jit_val : ""); put (l);
    snprintf (l, sizeof l, "7 AA depth+R : %d\r\n", S.aa_depth); put (l);
    snprintf (l, sizeof l, "8 Display +D : %s %c%c\r\n", onoff (S.disp), S.disp_fmt, S.disp_pal); put (l);
    snprintf (l, sizeof l, "9 Verbose +V : %c\r\n", S.verbose); put (l);
    snprintf (l, sizeof l, "A Bounds  +MB: %d\r\n", S.bound); put (l);
    snprintf (l, sizeof l, "B Part.SR/ER : %s-%s  SC/EC: %s-%s\r\n", S.sr[0] ? S.sr : "-", S.er[0] ? S.er : "-", S.sc[0] ? S.sc : "-", S.ec[0] ? S.ec : "-"); put (l);
    snprintf (l, sizeof l, "C Pause+P:%s G Abort+X:%s\r\n", onoff (S.pause), onoff (S.abort_en)); put (l);
    snprintf (l, sizeof l, "H Continue+C : %s\r\n", onoff (S.cont)); put (l);
    snprintf (l, sizeof l, "D Library +L : %s\r\n", S.lib[0] ? S.lib : "-"); put (l);
    snprintf (l, sizeof l, "E DSP broad phase: %s\r\n", onoff (S.dsp)); put (l);
    snprintf (l, sizeof l, "F Extra opts : %s\r\n", S.extra[0] ? S.extra : "-"); put (l);
    snprintf (l, sizeof l, "K Draft mode (fast): %s\r\n", onoff (S.draft)); put (l);
    put ("----------------------------------------\r\n");
    put ("R Run  S Save  L Load  Q Quit  I=type path\r\n\r\n");
    if (S.scene[0]) {
        n = build_args (argv, abuf, sizeof abuf);
        put ("povray ");
        for (i = 0; i < n; i++) { put (argv[i]); put (" "); }
        nl ();
    }
}

static void edit_partial (void)
{
    ask ("First row  (+SR, empty=none)", S.sr, sizeof S.sr);
    ask ("Last row   (+ER)", S.er, sizeof S.er);
    ask ("First col  (+SC)", S.sc, sizeof S.sc);
    ask ("Last col   (+EC)", S.ec, sizeof S.ec);
}

static int text_main (int argc, char **argv)
{
    int k, done = 0;

    /* Folder of POVSHELL: current directory at start-up */
    {
        char d[LEN];
        Dgetpath (d, 0);
        snprintf (Povdir, sizeof Povdir, "%c:%s%s", 'A' + (int) Dgetdrv (), d, d[0] && d[strlen (d) - 1] == '\\' ? "" : "\\");
    }
    defaults ();
    cfg_load ();
    if (argc > 1 && argv[1][0]) strncpy (S.scene, argv[1], LEN - 1);   /* TTP-style: scene on the command line */

    if (S.autorun) { run_povray (); Pterm0 (); }

    while (!done) {
        show ();
        k = toupper (key ());
        switch (k) {
        case '1': pick_scene (); break;
        case 'I': ask ("Scene full path (C:\\X\\Y.POV)", S.scene, LEN); break;
        case '2': ask ("Output file (empty = auto)", S.outname, LEN); break;
        case '3': S.width = ask_int ("Width", S.width); S.height = ask_int ("Height", S.height); break;
        case '4': S.format = S.format == 't' ? 'd' : S.format == 'd' ? 'r' : 't'; break;
        case '5': S.aa = !S.aa; if (S.aa) ask ("AA threshold (0.1..1)", S.aa_thr, sizeof S.aa_thr); break;
        case '6': S.jitter = !S.jitter; if (S.jitter) ask ("Jitter amount", S.jit_val, sizeof S.jit_val); break;
        case '7': S.aa_depth = ask_int ("AA depth 1..9", S.aa_depth); if (S.aa_depth < 1) S.aa_depth = 1; if (S.aa_depth > 9) S.aa_depth = 9; break;
        case '8': S.disp = !S.disp; break;
        case '9': S.verbose = S.verbose == '0' ? '1' : S.verbose == '1' ? '2' : '0'; break;
        case 'A': S.bound = ask_int ("Bounding threshold (+MB)", S.bound); break;
        case 'B': edit_partial (); break;
        case 'C': S.pause = !S.pause; break;
        case 'G': S.abort_en = !S.abort_en; break;
        case 'H': S.cont = !S.cont; break;
        case 'D': ask ("Library path (+L)", S.lib, LEN); break;
        case 'E': S.dsp = !S.dsp; break;
        case 'K': S.draft = !S.draft; break;
        case 'F': ask ("Extra options (e.g. +MS300 -SP)", S.extra, LEN); break;
        case 'S': cfg_save (); break;
        case 'L': cfg_load (); break;
        case 'R': cfg_save (); run_povray (); key (); break;
        case 'Q': case 27: done = 1; break;
        }
    }
    cfg_save ();
    Pterm0 ();
    return 0;
}

/* ======================================================================= */
/*  GEM dialog front end                                                    */
/* ======================================================================= */
typedef struct { char *te_ptext, *te_ptmplt, *te_pvalid; short te_font, te_junk1, te_just,
                 te_color, te_junk2, te_thickness, te_txtlen, te_tmplen; } TEDI;
typedef struct { short ob_next, ob_head, ob_tail; unsigned short ob_type, ob_flags, ob_state;
                 void *ob_spec; short ob_x, ob_y, ob_w, ob_h; } OBJ;

#define G_BOX 20
#define G_STRING 28
#define G_FTEXT 29
#define G_BUTTON 26
#define F_SEL 0x01
#define F_DEF 0x02
#define F_EXIT 0x04
#define F_EDIT 0x08
#define F_RADIO 0x10
#define F_LAST 0x20
#define F_TOUCH 0x40
#define ST_SEL 1

#define MAXOBJ 100
#define G_USERDEF 24
static OBJ T[MAXOBJ];
static TEDI TE[MAXOBJ];
static int nobj;

static void form_dial_ (short flag, short x1, short y1, short w1, short h1, short x2, short y2, short w2, short h2)
{
    a_in[0] = flag; a_in[1] = x1; a_in[2] = y1; a_in[3] = w1; a_in[4] = h1;
    a_in[5] = x2; a_in[6] = y2; a_in[7] = w2; a_in[8] = h2;
    aes (51, 9, 1, 0);
}
static short form_do_ (OBJ *tree, short start) { a_in[0] = start; a_ain[0] = tree; aes (50, 1, 1, 1); return a_out[0]; }
static void form_center_ (OBJ *tree, short *x, short *y, short *w, short *h)
{
    a_ain[0] = tree; aes (54, 0, 5, 1);
    *x = a_out[1]; *y = a_out[2]; *w = a_out[3]; *h = a_out[4];
}
static void objc_draw_ (OBJ *tree, short obj, short depth, short x, short y, short w, short h)
{
    a_in[0] = obj; a_in[1] = depth; a_in[2] = x; a_in[3] = y; a_in[4] = w; a_in[5] = h;
    a_ain[0] = tree; aes (42, 6, 1, 1);
}
static void obfix_ (OBJ *tree, short obj) { a_in[0] = obj; a_ain[0] = tree; aes (114, 1, 1, 1); }
static void graf_mouse_ (short m) { a_in[0] = m; a_ain[0] = 0; aes (78, 1, 1, 1); }
static void mouse_wait_release (void)
{
    int n;
    for (n = 0; n < 2000; n++) {            /* graf_mkstate: wait until no button is down */
        aes (79, 0, 5, 0);
        if (a_out[3] == 0) break;
    }
}
static void wind_update_ (short f) { a_in[0] = f; aes (107, 1, 1, 0); }
static short form_alert_ (short def, const char *s) { a_in[0] = def; a_ain[0] = (void *) s; aes (52, 1, 1, 1); return a_out[0]; }
static void desk_area (short *x, short *y, short *w, short *h)
{
    a_in[0] = 0; a_in[1] = 4; aes (104, 2, 5, 0);
    *x = a_out[1]; *y = a_out[2]; *w = a_out[3]; *h = a_out[4];
}
static short fsel_exinput_ (char *path, char *name, short *button, const char *label)
{
    a_ain[0] = path; a_ain[1] = name; a_ain[2] = (void *) label;
    aes (91, 0, 2, 3);
    *button = a_out[1];
    return a_out[0];
}

/* object builder: coordinates in characters */
static int add (int parent, unsigned short type, int x, int y, int w, int h, unsigned short flags, unsigned short state, void *spec)
{
    int i = nobj++;
    OBJ *o = &T[i];
    o->ob_next = -1; o->ob_head = -1; o->ob_tail = -1;
    o->ob_type = type; o->ob_flags = flags; o->ob_state = state; o->ob_spec = spec;
    o->ob_x = (short) x; o->ob_y = (short) y; o->ob_w = (short) w; o->ob_h = (short) h;
    if (parent >= 0) {
        if (T[parent].ob_head < 0) T[parent].ob_head = (short) i;
        else T[T[parent].ob_tail].ob_next = (short) i;
        T[parent].ob_tail = (short) i;
        o->ob_next = (short) parent;           /* last child points to parent */
    }
    return i;
}

static int  o_scene, o_scenename, o_out, o_outname, o_outauto, o_w, o_h, o_ft, o_fd, o_fr, o_aa, o_aathr, o_jit, o_jitv, o_depth;
static int  o_disp, o_verb, o_bound, o_sr, o_er, o_sc, o_ec, o_pause, o_abort, o_cont, o_dsp, o_lib, o_extra, o_draft, o_budget, o_bsec, o_lite, o_prev, o_rtstep, o_cam;
static char f_bsec[6], f_rts[4];
static int  o_cmd1, o_cmd2, o_render, o_save, o_load, o_quit;
static char scene_label[48], out_label[48], cmd1[80], cmd2[80];
static char f_w[6], f_h[6], f_aathr[6], f_jitv[6], f_depth[3], f_verb[3], f_bound[6];
static char f_sr[8], f_er[8], f_sc[8], f_ec[8], f_lib[44], f_extra[44];

static int str_ (int parent, int x, int y, const char *t) { return add (parent, G_STRING, x, y, (int) strlen (t), 1, 0, 0, (void *) t); }
static int btn_ (int parent, int x, int y, int w, const char *t, unsigned short fl, unsigned short st)
{ return add (parent, G_BUTTON, x, y, w, 1, fl, st, (void *) t); }
static int fld_ (int parent, int x, int y, int len, char *buf, const char *valid)
{
    int i = nobj, k;
    static char tm[MAXOBJ][48], va[MAXOBJ][48];
    for (k = 0; k < len; k++) { tm[i][k] = '_'; va[i][k] = valid[0]; }
    tm[i][len] = 0; va[i][len] = 0;
    TE[i].te_ptext = buf; TE[i].te_ptmplt = tm[i]; TE[i].te_pvalid = va[i];
    TE[i].te_font = 3; TE[i].te_junk1 = 0; TE[i].te_just = 0; TE[i].te_color = 0x1180;
    TE[i].te_junk2 = 0; TE[i].te_thickness = 0; TE[i].te_txtlen = (short) (len + 1); TE[i].te_tmplen = (short) (len + 1);
    return add (parent, G_FTEXT, x, y, len, 1, F_EDIT, 0, &TE[i]);
}

#define F3D_BG   0x0400            /* AES 4.x 3D flags: background, indicator, activator */
#define F3D_IND  0x0200
#define F3D_ACT  0x0600

static int plate_ (int parent, int x, int y, int w, const char *t)      /* raised label plate */
{ return add (parent, G_BUTTON, x, y, w, 1, F3D_ACT, 0, (void *) t); }
static int frame_ (int parent, int x, int y, int w, int h, const char *title)
{
    add (parent, G_BOX, x, y, w, h, 0, 0, (void *) 0x00FF1100L);
    return plate_ (parent, x + 2, y, (int) strlen (title) + 2, title);
}
static int bt_ (int parent, int x, int y, int w, const char *t, unsigned short fl)
{ return btn_ (parent, x, y, w, t, (unsigned short) (fl | F3D_ACT), 0); }
static int fd_ (int parent, int x, int y, int len, char *buf, const char *valid)
{
    int i = fld_ (parent, x, y, len, buf, valid);
    T[i].ob_flags |= F3D_IND;
    return i;
}


/* ===================== VDI + preview inset ============================= */
typedef struct { void *fd_addr; short fd_w, fd_h, fd_wdwidth, fd_stand, fd_nplanes, fd_r1, fd_r2, fd_r3; } MFDB;
typedef struct { OBJ *pb_tree; short pb_obj, pb_prevstate, pb_currstate, pb_x, pb_y, pb_w, pb_h, pb_xc, pb_yc, pb_wc, pb_hc; long pb_parm; } PARMBLK;
typedef struct { long (*ub_code) (PARMBLK *); long ub_parm; } USERBLK;

static short v_ctrl[12], v_in[40], v_out[128], v_pin[16], v_pout[16];
static void *v_pb[5] = { v_ctrl, v_in, v_pin, v_out, v_pout };
static short vh = 0, vplanes = 0;

static void vdi (short op, short npts, short nin, short sub)
{
    register long d0 __asm__ ("d0") = 115;
    register void *d1 __asm__ ("d1") = v_pb;
    v_ctrl[0] = op; v_ctrl[1] = npts; v_ctrl[2] = 0; v_ctrl[3] = nin; v_ctrl[4] = 0; v_ctrl[5] = sub; v_ctrl[6] = vh;
    __asm__ volatile ("trap #2" : "+d" (d0) : "d" (d1) : "d2", "a0", "a1", "a2", "memory", "cc");
}

static void vdi_open (void)
{
    int i;
    aes (77, 0, 5, 0);                       /* graf_handle */
    vh = a_out[0];
    for (i = 0; i < 10; i++) v_in[i] = 1;
    v_in[10] = 2;
    vdi (100, 0, 11, 0);                     /* v_opnvwk */
    vh = v_ctrl[6];
    v_in[0] = 1; vdi (102, 0, 1, 1);         /* vq_extnd: planes */
    vplanes = v_out[4];
    trace ("vdi handle %ld planes %ld", (long) vh, (long) vplanes);
}

#define PV_MAXW 208
#define PV_MAXH 160
static unsigned char pv_rgb[PV_MAXW * PV_MAXH * 3];
static unsigned char pv_dev[PV_MAXW * PV_MAXH * 2 + 64];
static unsigned char pv_std[PV_MAXW * PV_MAXH * 2 + 64];
static MFDB pv_mf;
static short pv_w, pv_h, pv_ok = 0;
static int o_inset;
static short ins_x, ins_y, ins_w, ins_h;

static long inset_draw (PARMBLK *pb)
{
    short x1 = pb->pb_x, y1 = pb->pb_y, x2 = pb->pb_x + pb->pb_w - 1, y2 = pb->pb_y + pb->pb_h - 1;
    short cx1 = pb->pb_xc, cy1 = pb->pb_yc, cx2 = pb->pb_xc + pb->pb_wc - 1, cy2 = pb->pb_yc + pb->pb_hc - 1;
    MFDB scr;
    ins_x = pb->pb_x; ins_y = pb->pb_y; ins_w = pb->pb_w; ins_h = pb->pb_h;
    if (vh == 0) return pb->pb_currstate & ~1;
    v_in[0] = 1; v_pin[0] = cx1; v_pin[1] = cy1; v_pin[2] = cx2; v_pin[3] = cy2; vdi (129, 2, 1, 0);   /* vs_clip */
    v_in[0] = 1; vdi (23, 0, 1, 0);                                                                  /* vsf_interior solid */
    v_in[0] = 1; vdi (25, 0, 1, 0);                                                                  /* vsf_color black */
    v_pin[0] = x1; v_pin[1] = y1; v_pin[2] = x2; v_pin[3] = y2; vdi (114, 2, 0, 0);                  /* vr_recfl */
    if (pv_ok) {
        short dx = (short) (x1 + (pb->pb_w - pv_w) / 2), dy = (short) (y1 + (pb->pb_h - pv_h) / 2);
        memset (&scr, 0, sizeof scr);
        v_in[0] = 3;
        v_pin[0] = 0; v_pin[1] = 0; v_pin[2] = (short) (pv_w - 1); v_pin[3] = (short) (pv_h - 1);
        v_pin[4] = dx; v_pin[5] = dy; v_pin[6] = (short) (dx + pv_w - 1); v_pin[7] = (short) (dy + pv_h - 1);
        v_ctrl[7] = (short) ((unsigned long) &pv_mf >> 16); v_ctrl[8] = (short) ((unsigned long) &pv_mf & 0xFFFF);
        v_ctrl[9] = (short) ((unsigned long) &scr >> 16);   v_ctrl[10] = (short) ((unsigned long) &scr & 0xFFFF);
        vdi (109, 4, 1, 0);                                                                          /* vro_cpyfm */
    }
    v_in[0] = 0; vdi (129, 2, 1, 0);
    return pb->pb_currstate & ~1;
}
static USERBLK inset_ub = { inset_draw, 0 };

/* read POVPREV.DMP (POV-Ray DUMP: w,h little endian, then per line: number, R[w] G[w] B[w]) and
   convert it to the device format of the screen */
static int pv_convert (int w, int hh);
static int pv_load (void)
{
    static unsigned char row[3 * PV_MAXW + 4];
    long h = Fopen ("POVPREV.DMP", 0);
    int w, hh, y, x, planes = vplanes, wdw, k;
    short pal[256][3];
    int npal = 1 << (planes > 8 ? 8 : planes);
    pv_ok = 0;
    if (h < 0) { trace ("pv_load: no file", 0, 0); return -1; }
    if (Fread ((short) h, 4, row) != 4) { Fclose ((short) h); return -1; }
    w = row[0] | (row[1] << 8); hh = row[2] | (row[3] << 8);
    if (w < 2 || w > PV_MAXW || hh < 2 || hh > PV_MAXH) { Fclose ((short) h); trace ("pv_load: bad size %ld", (long) w, (long) hh); return -1; }
    memset (pv_rgb, 0, sizeof pv_rgb);
    for (k = 0; k < hh; k++) {
        if (Fread ((short) h, 2 + 3L * w, row) != 2 + 3L * w) break;
        y = row[0] | (row[1] << 8);
        if (y < 0 || y >= hh) continue;
        for (x = 0; x < w; x++) {
            pv_rgb[(y * w + x) * 3 + 0] = row[2 + x];
            pv_rgb[(y * w + x) * 3 + 1] = row[2 + w + x];
            pv_rgb[(y * w + x) * 3 + 2] = row[2 + 2 * w + x];
        }
    }
    Fclose ((short) h);
    Fdelete ("POVPREV.DMP");
    return pv_convert (w, hh);
}
/* pv_rgb (w x hh) -> device format of the screen, ready for the inset */
static int pv_convert (int w, int hh)
{
    int y, x, planes = vplanes, wdw, k;
    short pal[256][3];
    int npal = 1 << (planes > 8 ? 8 : planes);
    pv_ok = 0;
    wdw = (w + 15) / 16;
    pv_w = (short) w; pv_h = (short) hh;
    memset (&pv_mf, 0, sizeof pv_mf);
    pv_mf.fd_addr = pv_dev; pv_mf.fd_w = (short) (wdw * 16); pv_mf.fd_h = pv_h; pv_mf.fd_wdwidth = (short) wdw;
    pv_mf.fd_stand = 0; pv_mf.fd_nplanes = (short) planes;
    if (planes >= 15) {                                   /* true colour 16 bits RGB565 */
        unsigned short *d = (unsigned short *) pv_dev;
        for (y = 0; y < hh; y++)
            for (x = 0; x < w; x++) {
                unsigned char *p = pv_rgb + (y * w + x) * 3;
                d[y * wdw * 16 + x] = (unsigned short) (((p[0] >> 3) << 11) | ((p[1] >> 2) << 5) | (p[2] >> 3));
            }
        pv_ok = 1;
        return 0;
    }
    if (planes < 1 || planes > 8) return -1;
    for (k = 0; k < npal; k++) {                          /* the real palette of the desktop */
        v_in[0] = k; v_in[1] = 1; vdi (26, 0, 2, 0);
        pal[k][0] = (short) ((long) v_out[1] * 255 / 1000);
        pal[k][1] = (short) ((long) v_out[2] * 255 / 1000);
        pal[k][2] = (short) ((long) v_out[3] * 255 / 1000);
    }
    {   /* nearest colour with Floyd-Steinberg error diffusion */
        static short err[2][PV_MAXW + 2][3];
        static unsigned char ncache[4096];
        int cur = 0, nxt = 1, c;
        memset (err, 0, sizeof err);
        memset (ncache, 255, sizeof ncache);
        memset (pv_std, 0, (size_t) planes * hh * wdw * 2);
        for (y = 0; y < hh; y++) {
            memset (err[nxt], 0, sizeof err[nxt]);
            for (x = 0; x < w; x++) {
                int v[3], best = 0; long bd = 0x7FFFFFFFL;
                for (c = 0; c < 3; c++) {
                    v[c] = pv_rgb[(y * w + x) * 3 + c] + err[cur][x + 1][c] / 16;
                    if (v[c] < 0) v[c] = 0; if (v[c] > 255) v[c] = 255;
                }
                {
                    int ci = ((v[0] >> 4) << 8) | ((v[1] >> 4) << 4) | (v[2] >> 4);
                    if (ncache[ci] != 255) best = ncache[ci];
                    else {
                        for (k = 0; k < npal; k++) {
                            long dr = v[0] - pal[k][0], dg = v[1] - pal[k][1], db = v[2] - pal[k][2];
                            long d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
                            if (d < bd) { bd = d; best = k; if (d == 0) break; }
                        }
                        ncache[ci] = (unsigned char) best;
                    }
                }
                for (c = 0; c < 3; c++) {
                    int e = v[c] - pal[best][c];
                    err[cur][x + 2][c] += (short) (e * 7);
                    err[nxt][x][c] += (short) (e * 3);
                    err[nxt][x + 1][c] += (short) (e * 5);
                    err[nxt][x + 2][c] += (short) e;
                }
                for (c = 0; c < planes; c++)
                    if (best & (1 << c))
                        ((unsigned short *) pv_std)[((long) c * hh + y) * wdw + (x >> 4)] |= (unsigned short) (0x8000 >> (x & 15));
            }
            cur ^= 1; nxt ^= 1;
        }
    }
    {   MFDB src = pv_mf;
        src.fd_addr = pv_std; src.fd_stand = 1;
        v_ctrl[7] = (short) ((unsigned long) &src >> 16);   v_ctrl[8] = (short) ((unsigned long) &src & 0xFFFF);
        v_ctrl[9] = (short) ((unsigned long) &pv_mf >> 16); v_ctrl[10] = (short) ((unsigned long) &pv_mf & 0xFFFF);
        vdi (110, 0, 0, 0);                               /* vr_trnfm */
    }
    pv_ok = 1;
    return 0;
}

static short Desk_h = 400;

static void build_tree (void)
{
    int r;
    nobj = 0;
    r = add (-1, G_BOX, 0, 0, 76, 20, F3D_BG, 0, (void *) 0x00FE1180L);
    plate_ (r, 2, 1, 72, "XPOVSHELL   -   POV-RAY 2.2  FALCON 030   -   FPU + DSP");

    frame_ (r, 1, 2, 74, 6, TR ("SCENE ET IMAGE", "SCENE AND IMAGE"));
    o_scene = bt_ (r, 3, 3, 12, "Scene...", F_SEL | F_EXIT);
    o_scenename = str_ (r, 17, 3, scene_label); T[o_scenename].ob_w = 56;
    o_out = bt_ (r, 3, 4, 12, "Image...", F_SEL | F_EXIT);
    o_outname = str_ (r, 17, 4, out_label); T[o_outname].ob_w = 46;
    o_outauto = bt_ (r, 65, 4, 8, "Auto", F_SEL | F_EXIT);
    str_ (r, 3, 5, TR ("Taille", "Size"));
    o_w = fd_ (r, 10, 5, 4, f_w, "9"); str_ (r, 15, 5, "x"); o_h = fd_ (r, 17, 5, 4, f_h, "9");
    o_ft = bt_ (r, 27, 5, 6, "TGA", F_SEL | F_RADIO | F_TOUCH);
    o_fd = bt_ (r, 34, 5, 6, "DUMP", F_SEL | F_RADIO | F_TOUCH);
    o_fr = bt_ (r, 41, 5, 6, "RAW", F_SEL | F_RADIO | F_TOUCH);
    o_aa = bt_ (r, 3, 6, 12, "Antialias", F_SEL | F_TOUCH);
    str_ (r, 16, 6, TR ("seuil", "level")); o_aathr = fd_ (r, 22, 6, 4, f_aathr, "X");
    o_jit = bt_ (r, 28, 6, 9, "Jitter", F_SEL | F_TOUCH);
    o_jitv = fd_ (r, 38, 6, 4, f_jitv, "X");
    str_ (r, 44, 6, TR ("Prof.", "Depth")); o_depth = fd_ (r, 50, 6, 1, f_depth, "9");

    frame_ (r, 1, 8, 74, 5, TR ("CALCUL", "RENDERING"));
    o_draft = bt_ (r, 3, 9, 20, TR ("Brouillon (rapide)", "Draft (fast)"), F_SEL | F_TOUCH);
    o_dsp = bt_ (r, 26, 9, 12, TR ("DSP actif", "Use DSP"), F_SEL | F_TOUCH);
    str_ (r, 41, 9, "MB"); o_bound = fd_ (r, 44, 9, 3, f_bound, "9");
    o_budget = bt_ (r, 3, 10, 14, TR ("Temps limite", "Time limit"), F_SEL | F_TOUCH);
    str_ (r, 18, 10, "s"); o_bsec = fd_ (r, 20, 10, 3, f_bsec, "9");
    o_lite = bt_ (r, 26, 10, TR (13, 16), TR ("Sans reflets", "No reflections"), F_SEL | F_TOUCH);
    str_ (r, 3, 11, "+SR"); o_sr = fd_ (r, 7, 11, 5, f_sr, "X");
    str_ (r, 20, 11, "+ER"); o_er = fd_ (r, 24, 11, 5, f_er, "X");
    str_ (r, 37, 11, "+SC"); o_sc = fd_ (r, 41, 11, 5, f_sc, "X");
    str_ (r, 54, 11, "+EC"); o_ec = fd_ (r, 58, 11, 5, f_ec, "X");

    frame_ (r, 1, 13, 74, 4, "OPTIONS");
    o_disp = bt_ (r, 3, 14, 10, TR ("Affichage", "Display"), F_SEL | F_TOUCH);
    str_ (r, 16, 14, "Verb"); o_verb = fd_ (r, 21, 14, 1, f_verb, "X");
    o_pause = bt_ (r, 28, 14, 9, "Pause", F_SEL | F_TOUCH);
    o_abort = bt_ (r, 40, 14, 11, TR ("Abandon", "Abort"), F_SEL | F_TOUCH);
    o_cont = bt_ (r, 54, 14, 12, TR ("Continuer", "Continue"), F_SEL | F_TOUCH);
    str_ (r, 3, 15, TR ("Biblio +L", "Libr. +L")); o_lib = fd_ (r, 13, 15, 14, f_lib, "X");
    str_ (r, 34, 15, "Extra"); o_extra = fd_ (r, 40, 15, 13, f_extra, "X");

    o_inset = 0; o_cam = -1;                      /* no preview inset any more */

    o_cmd1 = str_ (r, 3, 17, cmd1); T[o_cmd1].ob_w = 70;
    o_cmd2 = str_ (r, 3, 18, cmd2); T[o_cmd2].ob_w = 70;
    o_render = bt_ (r, 3, 19, 10, TR ("Rendu", "Render"), F_SEL | F_DEF | F_EXIT);
    o_prev = bt_ (r, 15, 19, 12, "Preview", F_SEL | F_EXIT);
    str_ (r, TR (29, 28), 19, TR ("pas", "step")); o_rtstep = fd_ (r, 33, 19, 2, f_rts, "9");
    o_save = bt_ (r, 38, 19, 10, TR ("Sauver", "Save"), F_SEL | F_EXIT);
    o_load = bt_ (r, 50, 19, 10, TR ("Charger", "Load"), F_SEL | F_EXIT);
    o_quit = bt_ (r, 62, 19, 12, TR ("Quitter", "Quit"), F_SEL | F_EXIT);
    T[nobj - 1].ob_flags |= F_LAST;
    /* the last child has ob_next = parent (0): already so */
    for (r = 0; r < nobj; r++) obfix_ (T, (short) r);
    {   /* spread the rows out when the screen is tall enough */
        short ch = T[1].ob_h, pitch;
        int i;
        pitch = (short) ((Desk_h - 12) / 20);
        if (pitch < ch) pitch = ch;
        if (pitch > ch + 6) pitch = (short) (ch + 6);
        if (ch > 0 && pitch > ch) {
            for (i = 1; i < nobj; i++) {
                T[i].ob_y = (short) ((T[i].ob_y / ch) * pitch + (pitch - ch) / 2);
                if (T[i].ob_type == G_BOX || T[i].ob_type == G_USERDEF) T[i].ob_h = (short) ((T[i].ob_h / ch) * pitch);
            }
            T[0].ob_h = (short) (20 * pitch);
            {   /* trim the blank row at the bottom of each section by half a row */
                short S2 = (short) ((pitch - ch) / 2 + ch / 2 - 2), lim[3];
                lim[0] = (short) (8 * pitch); lim[1] = (short) (13 * pitch); lim[2] = (short) (17 * pitch);
                for (i = 1; i < nobj; i++) {
                    int k = (T[i].ob_y >= lim[0]) + (T[i].ob_y >= lim[1]) + (T[i].ob_y >= lim[2]);
                    if (T[i].ob_type == G_BOX && T[i].ob_y > 0 && T[i].ob_h > pitch) T[i].ob_h -= S2;   /* section frames */
                    T[i].ob_y -= (short) (k * S2);
                }
                T[0].ob_h -= (short) (3 * S2);
            }
        }
    }
    {   /* buttons and fields a little smaller than a row: they no longer touch each other nor the lines */
        int i, ch2 = T[1].ob_h;
        if (ch2 >= 12)
            for (i = 1; i < nobj; i++)
                if (T[i].ob_type == G_BUTTON) { T[i].ob_y += (T[i].ob_flags & F_SEL) ? 4 : 4; T[i].ob_h -= 4; }
    }
    inset_w = T[o_inset].ob_w; inset_h = T[o_inset].ob_h;
}

static void cp (char *d, const char *s, int n) { strncpy (d, s, (size_t) n - 1); d[n - 1] = 0; }
static void setsel (int o, int v) { if (v) T[o].ob_state |= ST_SEL; else T[o].ob_state &= (unsigned short) ~ST_SEL; }
static int  issel (int o) { return T[o].ob_state & ST_SEL; }

static void to_dialog (void)
{
    const char *p = strrchr (S.scene, '\\');
    char b[12];
    cp (scene_label, S.scene[0] ? (p ? p + 1 : S.scene) : TR ("(aucune scene choisie)", "(no scene chosen)"), sizeof scene_label);
    if (!S.outname[0]) cp (out_label, TR ("(automatique : nom de la scene)", "(automatic: scene name)"), sizeof out_label);
    else if (strlen (S.outname) <= 38) cp (out_label, S.outname, sizeof out_label);
    else { strcpy (out_label, ".."); cp (out_label + 2, S.outname + strlen (S.outname) - 36, sizeof out_label - 2); }
    snprintf (b, sizeof b, "%d", S.width);  cp (f_w, b, sizeof f_w);
    snprintf (b, sizeof b, "%d", S.height); cp (f_h, b, sizeof f_h);
    cp (f_aathr, S.aa_thr, sizeof f_aathr); cp (f_jitv, S.jit_val, sizeof f_jitv);
    snprintf (b, sizeof b, "%d", S.aa_depth); cp (f_depth, b, sizeof f_depth);
    f_verb[0] = S.verbose; f_verb[1] = 0;
    snprintf (b, sizeof b, "%d", S.bound); cp (f_bound, b, sizeof f_bound);
    cp (f_sr, S.sr, sizeof f_sr); cp (f_er, S.er, sizeof f_er); cp (f_sc, S.sc, sizeof f_sc); cp (f_ec, S.ec, sizeof f_ec);
    cp (f_lib, S.lib, sizeof f_lib); cp (f_extra, S.extra, sizeof f_extra);
    setsel (o_ft, S.format == 't'); setsel (o_fd, S.format == 'd'); setsel (o_fr, S.format == 'r');
    setsel (o_aa, S.aa); setsel (o_jit, S.jitter); setsel (o_disp, S.disp);
    setsel (o_pause, S.pause); setsel (o_abort, S.abort_en); setsel (o_cont, S.cont); setsel (o_dsp, S.dsp); setsel (o_draft, S.draft);
    setsel (o_budget, S.budget);
    snprintf (b, sizeof b, "%d", S.rtstep); cp (f_rts, b, sizeof f_rts); setsel (o_lite, S.lite);
    snprintf (b, sizeof b, "%d", S.bsecs); cp (f_bsec, b, sizeof f_bsec);
}

static void from_dialog (void)
{
    S.width = atoi (f_w) > 0 ? atoi (f_w) : S.width;
    S.height = atoi (f_h) > 0 ? atoi (f_h) : S.height;
    if (f_aathr[0]) cp (S.aa_thr, f_aathr, sizeof S.aa_thr);
    if (f_jitv[0]) cp (S.jit_val, f_jitv, sizeof S.jit_val);
    S.aa_depth = atoi (f_depth); if (S.aa_depth < 1) S.aa_depth = 1; if (S.aa_depth > 9) S.aa_depth = 9;
    S.verbose = f_verb[0] ? f_verb[0] : '0';
    S.bound = atoi (f_bound);
    cp (S.sr, f_sr, sizeof S.sr); cp (S.er, f_er, sizeof S.er); cp (S.sc, f_sc, sizeof S.sc); cp (S.ec, f_ec, sizeof S.ec);
    cp (S.lib, f_lib, sizeof S.lib); cp (S.extra, f_extra, sizeof S.extra);
    S.format = issel (o_fd) ? 'd' : issel (o_fr) ? 'r' : 't';
    S.aa = issel (o_aa) != 0; S.jitter = issel (o_jit) != 0; S.disp = issel (o_disp) != 0;
    S.pause = issel (o_pause) != 0; S.abort_en = issel (o_abort) != 0; S.cont = issel (o_cont) != 0; S.dsp = issel (o_dsp) != 0; S.draft = issel (o_draft) != 0;
    S.budget = issel (o_budget) != 0; S.rt = 0;
    S.rtstep = atoi (f_rts) > 0 ? atoi (f_rts) : 8; S.lite = issel (o_lite) != 0;
    S.bsecs = atoi (f_bsec) > 0 ? atoi (f_bsec) : 30;
}

static void trim_ (char *s) { int n = (int) strlen (s); while (n > 0 && s[n-1] == ' ') s[--n] = 0; }

static void make_preview (void)
{
    char *argv[40], full[400] = "povray";
    static char abuf[1024];
    int n, i;
    cmd1[0] = cmd2[0] = 0;
    if (S.scene[0]) {
        n = build_args (argv, abuf, sizeof abuf);
        for (i = 0; i < n; i++) { strcat (full, " "); if (strlen (full) + strlen (argv[i]) < sizeof full - 2) strcat (full, argv[i]); }
    }
    cp (cmd1, full, 69);
    if (strlen (full) > 68) cp (cmd2, full + 68, 69);
}

static void redraw_obj (int obj, short x, short y, short w, short h) { objc_draw_ (T, (short) obj, 1, x, y, w, h); }
static int live_pending = 0;
static int force_mesh = 0;
static int pv_pending = 1;                      /* compute the preview as soon as the dialog is on screen */
static char mesh_scene[LEN];
static unsigned long mesh_stamp;
static unsigned long scene_stamp (void)
{
    unsigned char *d;
    if (Fsfirst (S.scene, 0) != 0) return 0;
    d = (unsigned char *) Fgetdta ();
    return ((unsigned long) d[22] << 24) | ((unsigned long) d[23] << 16) | ((unsigned long) d[24] << 8) | d[25] ^ ((unsigned long) d[26] << 20) ^ ((unsigned long) d[28] << 8) ^ d[29];
}
static void scene_cwd (void)
{
    char dir[LEN], *q = strrchr (S.scene, '\\');
    if (q) {
        size_t k = (size_t) (q - S.scene);
        memcpy (dir, S.scene, k); dir[k] = 0;
        if (dir[1] == ':') Dsetdrv (toupper (dir[0]) - 'A');
        Dsetpath (dir[1] == ':' ? dir + 2 : dir);
        if (k == 2 && dir[1] == ':') Dsetpath ("\\");
    }
}
/* copies 's' into the text of an alert: lines of 30 characters at most, cut at
   the spaces, without the characters that have a meaning there */
static void alert_add (char *d, const char *s, int lines)
{
    char w[160];
    int i, n = 0, cut;
    for (i = 0; s[i] && n < (int) sizeof w - 1; i++)
        if ((unsigned char) s[i] >= ' ') w[n++] = s[i] == '[' ? '(' : s[i] == ']' ? ')' : s[i] == '|' ? '/' : s[i];
    w[n] = 0;
    s = w;
    while (*s && lines-- > 0) {
        while (*s == ' ' || *s == '.') s++;
        n = (int) strlen (s);
        if (n > 30) {
            for (cut = 30; cut > 0 && s[cut] != ' '; cut--) ;
            n = cut > 0 ? cut : 30;
        }
        if (n == 0) break;
        strcat (d, "|"); strncat (d, s, (size_t) n);
        s += n;
    }
}

/* POV-Ray could not read the scene: says why, from POVPREV.LOG */
static void mesh_error (void)
{
    char a[400], l[160], where[160] = "", why[160] = "", *p;
    FILE *f = fopen ("POVPREV.LOG", "r");
    int next = 0;
    if (f) {
        while (fgets (l, sizeof l, f)) {
            if (next && l[0] >= ' ') { strcpy (why, l); next = 0; }
            if ((p = strstr (l, "Error in")) != NULL) { strcpy (where, p + 8); why[0] = 0; next = 1; }
            else if ((p = strstr (l, "Cannot open")) != NULL || (p = strstr (l, "Too many symbols")) != NULL) {
                strcpy (where, p); why[0] = 0; next = 0; break;
            }
        }
        fclose (f);
    }
    trace_s ("scene not readable", where);
    strcpy (a, TR ("[3][POV-Ray 2.2 ne lit pas la|scene :", "[3][POV-Ray 2.2 cannot read|this scene:"));
    if (where[0]) { alert_add (a, where, why[0] ? 1 : 3); alert_add (a, why, 2); }
    else alert_add (a, TR ("aucun objet a afficher", "no object to show"), 1);
    strcat (a, "][ OK ]");
    form_alert_ (1, a);
}

/* exports POVPREV.MSH for the scene unless the cached one is still valid;
   returns 0 if there is nothing to show */
static int mesh_update (int force)
{
    unsigned long st = scene_stamp ();
    scene_cwd ();
    if (!force && st && st == mesh_stamp && !strcmp (mesh_scene, S.scene) && Fsfirst ("POVPREV.MSH", 0) == 0) return 1;
    Fdelete ("POVPREV.MSH");                /* never show the scene before */
    mesh_scene[0] = 0;
    pv_mode = 1; pv_mesh = 1;
    run_povray ();
    pv_mode = 0; pv_mesh = 0;
    if (Fsfirst ("POVPREV.MSH", 0) != 0) return 0;
    strcpy (mesh_scene, S.scene);
    mesh_stamp = scene_stamp ();
    return 1;
}

static int have_povview (void)
{
    char p[LEN + 16];
    snprintf (p, sizeof p, "%sPOVVIEW.PRG", Povdir);
    return Fsfirst (p, 0) == 0;
}

/* after POVVIEW: arrow pointer, mouse shown, keyboard chip back in relative mouse mode */
static void restore_mouse (void)
{
    static const char c[1] = { 0x08 };
    __asm__ volatile ("pea %0\n\tmove.w #0,-(%%sp)\n\tmove.w #25,-(%%sp)\n\ttrap #14\n\tlea 8(%%sp),%%sp"
                      : : "m" (c) : "d0", "d1", "d2", "a0", "a1", "a2", "memory", "cc");
    graf_mouse_ (0);
    graf_mouse_ (257); graf_mouse_ (257);
}

static int run_povview (int direct)
{
    char p[LEN + 16], cmd[128];
    snprintf (p, sizeof p, "%sPOVVIEW.PRG", Povdir);
    if (direct) snprintf (cmd + 1, 120, "-s2 -f%s", S.scene); else strcpy (cmd + 1, "-s2");
    cmd[0] = (char) strlen (cmd + 1);
    return (int) Pexec (0, p, cmd, "\0");
}

static int run_povview_snap (int w, int h, int direct)
{
    char p[LEN + 16], cmd[128];
    snprintf (p, sizeof p, "%sPOVVIEW.PRG", Povdir);
    if (direct) snprintf (cmd + 1, 120, "-oPOVPREV.DMP -w%d -h%d -f%s", w, h, S.scene);
    else snprintf (cmd + 1, 120, "-oPOVPREV.DMP -w%d -h%d", w, h);
    cmd[0] = (char) strlen (cmd + 1);
    return (int) Pexec (0, p, cmd, 0L);
}

/* live camera in the inset: POVVIEW draws by itself into the inset rectangle */
static void run_povview_live (void)
{
    char p[LEN + 16], cmd[80];
    snprintf (p, sizeof p, "%sPOVVIEW.PRG", Povdir);
    snprintf (cmd + 1, 76, "-L%d,%d,%d,%d,%d,%d", (int) ins_x, (int) ins_y, (int) ins_w, (int) ins_h, (int) vh, (int) vplanes);
    cmd[0] = (char) strlen (cmd + 1);
    trace_s ("live", cmd + 1);
    trace ("live rc=%ld", Pexec (0, p, cmd, 0L), 0);
}


/* ---------------------------------------------------------------------- */
/*  the preview engine runs inside POVSHELL, a few milliseconds at a time  */
/* ---------------------------------------------------------------------- */
extern int Eng_LoadScene (const char *pov);
extern int Eng_LoadMesh (const char *msh);
extern int Eng_Begin (int w, int h, int use_dsp);
extern int Eng_Step (long maxticks);
extern int Eng_Dsp (void);
extern void Eng_Free (void);
extern unsigned short *Eng_Image (int *w, int *h);

static int job = 0;                                   /* 1 = an image is being computed */
static short dlg_x, dlg_y, dlg_w, dlg_h;

static void job_start (void)
{
    int pw, ph, ok;
    job = 0;
    return;                                           /* inset removed */
    if (!S.scene[0]) return;
    pv_dims (&pw, &ph);
    scene_cwd ();
    ok = Eng_LoadScene (S.scene);                     /* reads the .POV itself */
    if (!ok) {                                        /* needs POV-Ray (macros, #include, ...) */
        graf_mouse_ (2);
        mesh_update (force_mesh);
        graf_mouse_ (0);
        ok = Eng_LoadMesh ("POVPREV.MSH");
    }
    force_mesh = 0;
    trace ("job_start load=%ld", (long) ok, 0);
    if (ok && Eng_Begin (pw, ph, 1)) job = 1;
}

static void job_finish (void)
{
    int w, h, i;
    unsigned short *im = Eng_Image (&w, &h);
    job = 0;
    if (!im || w > PV_MAXW || h > PV_MAXH) return;
    for (i = 0; i < w * h; i++) {
        unsigned short c = im[i];
        pv_rgb[3 * i]     = (unsigned char) ((c >> 8) & 0xF8);
        pv_rgb[3 * i + 1] = (unsigned char) ((c >> 3) & 0xFC);
        pv_rgb[3 * i + 2] = (unsigned char) ((c << 3) & 0xF8);
    }
    pv_w = (short) w; pv_h = (short) h;
    pv_convert (w, h);
    trace ("job done dsp=%ld", (long) Eng_Dsp (), 0);
    objc_draw_ (T, (short) o_inset, 1, dlg_x, dlg_y, dlg_w, dlg_h);
}

static void job_abort (void) { job = 0; }

/* ---- a form_do that keeps computing between the events ---- */
static void evnt_multi_ (short flags, short *ev, short *mx, short *my, short *kr, short *clk)
{
    static short msg[8];
    short i;
    for (i = 0; i < 16; i++) a_in[i] = 0;
    a_in[0] = flags; a_in[1] = 2; a_in[2] = 1; a_in[3] = 1;
    a_ain[0] = msg;
    aes (25, 16, 7, 1);
    *ev = a_out[0]; *mx = a_out[1]; *my = a_out[2]; *kr = a_out[5]; *clk = a_out[6];
}
static short objc_find_ (OBJ *tree, short x, short y)
{
    a_in[0] = 0; a_in[1] = 8; a_in[2] = x; a_in[3] = y; a_ain[0] = tree;
    aes (43, 4, 1, 1);
    return a_out[0];
}
static short form_button_ (OBJ *tree, short obj, short clicks, short *next)
{
    a_in[0] = obj; a_in[1] = clicks; a_ain[0] = tree;
    aes (56, 2, 2, 1);
    *next = a_out[1];
    return a_out[0];
}
static short objc_edit_ (OBJ *tree, short obj, short kc, short idx, short kind)
{
    a_in[0] = obj; a_in[1] = kc; a_in[2] = idx; a_in[3] = kind; a_ain[0] = tree;
    aes (46, 4, 2, 1);
    return a_out[1];
}
static short next_edit (OBJ *tree, short from, int dirn)
{
    int i, n = 0;
    for (i = from + dirn; n < nobj + 2; i += dirn, n++) {
        if (i >= nobj) i = 0;
        if (i < 0) i = nobj - 1;
        if ((tree[i].ob_flags & F_EDIT) && !(tree[i].ob_state & 8)) return (short) i;
    }
    return from;
}

static short form_do_bg (OBJ *tree, short start)
{
    short edit = start, idx = 0, ret = -1;
    if (edit > 0 && (tree[edit].ob_flags & F_EDIT)) idx = objc_edit_ (tree, edit, 0, 0, 1);
    else edit = 0;
    while (ret < 0) {
        short ev, mx, my, kr, clk, nobj_, cont;
        evnt_multi_ ((short) (job ? 0x23 : 0x03), &ev, &mx, &my, &kr, &clk);
        if (ev & 1) {                                        /* key */
            int sc = (kr >> 8) & 0xFF, ch = kr & 0xFF;
            if (sc == 0x1C || sc == 0x72) {                  /* Return / Enter : the default button */
                int i;
                for (i = 0; i < nobj; i++)
                    if ((tree[i].ob_flags & F_DEF) && !(tree[i].ob_state & 8)) {
                        tree[i].ob_state |= ST_SEL; ret = (short) i; break;
                    }
            } else if (edit && (sc == 0x0F || sc == 0x50 || sc == 0x48)) {   /* Tab, Down, Up */
                short nx = next_edit (tree, edit, sc == 0x48 ? -1 : 1);
                if (nx != edit) { objc_edit_ (tree, edit, 0, idx, 3); edit = nx; idx = objc_edit_ (tree, edit, 0, 0, 1); }
            } else if (edit && !(sc == 0x01 && ch == 27 && 0)) {
                idx = objc_edit_ (tree, edit, kr, idx, 2);
            }
        }
        if (ev & 2) {                                        /* button */
            short obj = objc_find_ (tree, mx, my);
            if (obj >= 0) {
                cont = form_button_ (tree, obj, clk, &nobj_);
                if (!cont) ret = nobj_;
                else if (nobj_ > 0 && nobj_ != edit && (tree[nobj_].ob_flags & F_EDIT)) {
                    if (edit) objc_edit_ (tree, edit, 0, idx, 3);
                    edit = nobj_; idx = objc_edit_ (tree, edit, 0, 0, 1);
                }
            }
        }
        if (ret < 0 && job && Eng_Step (2)) job_finish ();
    }
    if (edit) objc_edit_ (tree, edit, 0, idx, 3);
    return ret;
}

static void gem_dialog (void)
{
    short x, y, w, h, ret, sx, sy, sw, sh;
    int done = 0, first = 1;
    desk_area (&sx, &sy, &sw, &sh);
    Desk_h = sh;
    trace ("desktop %ld x %ld", sw, sh);
    vdi_open ();
    build_tree ();
    trace ("tree built, %ld objects", nobj, 0);
    for (;;) {
        to_dialog ();
        make_preview ();
        form_center_ (T, &x, &y, &w, &h);
        wind_update_ (1); wind_update_ (3);
        form_dial_ (0, 0, 0, 0, 0, x, y, w, h);
        objc_draw_ (T, 0, 8, x, y, w, h);
        graf_mouse_ (0);
        mouse_wait_release ();
        trace ("dialog drawn at %ld,%ld", x, y);
        dlg_x = x; dlg_y = y; dlg_w = w; dlg_h = h;
        if (pv_pending) { pv_pending = 0; job_start (); }
        if (live_pending) {
            live_pending = 0;
            mesh_update (0);
            graf_mouse_ (256);
            ;
            graf_mouse_ (257);
            pv_load ();
            objc_draw_ (T, (short) o_inset, 1, x, y, w, h);
        }
        for (;;) {
            ret = form_do_bg (T, (short) o_w) & 0x7FFF;
            trace ("form_do returned %ld (quit=%ld)", ret, o_quit);
            from_dialog ();
            trim_ (S.outname); trim_ (S.lib); trim_ (S.extra);
            if (ret == o_render || ret == o_prev || ret == o_cam || ret == o_save || ret == o_load || ret == o_quit || ret == o_scene || ret == o_out || ret == o_outauto) {
                T[ret].ob_state &= (unsigned short) ~ST_SEL;
                break;
            }
            /* a touch-exit toggle: refresh the preview and the fields */
            make_preview ();
            redraw_obj (o_cmd1, x, y, w, h); redraw_obj (o_cmd2, x, y, w, h);
        }
        form_dial_ (3, 0, 0, 0, 0, x, y, w, h);
        wind_update_ (2); wind_update_ (0);
        if (ret == o_quit) { cfg_save (); break; }
        if (ret == o_save) { cfg_save (); form_alert_ (1, TR ("[1][Reglages enregistres dans|XPOVSHEL.CFG][ OK ]", "[1][Settings saved in|XPOVSHEL.CFG][ OK ]")); }
        else if (ret == o_load) { cfg_load (); pv_pending = 1; }
        else if (ret == o_outauto) { S.outname[0] = 0; }
        else if (ret == o_out) {
            char path[LEN + 16], name[16] = "";
            short button;
            const char *src = S.outname[0] ? S.outname : S.scene;
            const char *p = strrchr (src, '\\');
            const char *ext = S.format == 't' ? "*.TGA" : S.format == 'd' ? "*.DMP" : "*.*";
            if (p) { size_t k = (size_t) (p - src); memcpy (path, src, k + 1); strcpy (path + k + 1, ext); }
            else strcpy (path, "C:\\*.TGA");
            if (S.outname[0] && p) cp (name, p + 1, sizeof name);
            fsel_exinput_ (path, name, &button, TR ("Enregistrer l'image sous", "Save the image as"));
            if (button && name[0]) {
                char *q = strrchr (path, '\\');
                if (q && strlen (path) + strlen (name) < LEN) {
                    size_t k = (size_t) (q - path);
                    memcpy (S.outname, path, k + 1); strcpy (S.outname + k + 1, name);
                }
            }
        }
        else if (ret == o_scene) {
            char path[LEN + 16], name[16] = "";
            short button;
            const char *p = strrchr (S.scene, '\\');
            if (p) { size_t k = (size_t) (p - S.scene); memcpy (path, S.scene, k + 1); strcpy (path + k + 1, "*.POV"); }
            else strcpy (path, "C:\\*.POV");
            trace_s ("fsel in path", path);
            fsel_exinput_ (path, name, &button, TR ("Choisir une scene POV-Ray", "Choose a POV-Ray scene"));
            trace ("fsel button=%ld", (long) button, 0);
            trace_s ("fsel out path", path);
            trace_s ("fsel out name", name);
            if (button && name[0]) {
                char *q = strrchr (path, '\\');
                if (q) { size_t k = (size_t) (q - path); memcpy (S.scene, path, k + 1); strcpy (S.scene + k + 1, name); pv_pending = 1; }
            }
        }
        else if (ret == o_cam) {
            trace ("inset click pv_ok=%ld", (long) pv_ok, 0);
            if (!S.scene[0]) { form_alert_ (1, TR ("[3][Choisissez d'abord une scene.][ OK ]", "[3][Please choose a scene first.][ OK ]")); }
            else { force_mesh = 1; pv_pending = 1; }
        }
        else if (ret == o_render || ret == o_prev) {
            trace_s ("render, scene", S.scene);
            if (!S.scene[0]) { form_alert_ (1, TR ("[3][Choisissez d'abord une scene.][ OK ]", "[3][Please choose a scene first.][ OK ]")); }
            else {
                cfg_save ();
                job_abort (); Eng_Free ();
                S.rt = (ret == o_prev);
                if (S.rt && have_povview ()) {
                    graf_mouse_ (2);
                    S.rt = 0;
                    scene_cwd ();
                    graf_mouse_ (256);
                    if (strlen (S.scene) >= 80 || run_povview (1) == 2) {      /* needs POV-Ray for this scene */
                        graf_mouse_ (2);
                        if (mesh_update (0)) {
                            graf_mouse_ (256);
                            run_povview (0);
                        } else {
                            graf_mouse_ (257); graf_mouse_ (0);
                            mesh_error ();
                            graf_mouse_ (256);
                        }
                    }
                    restore_mouse ();
                    form_dial_ (3, 0, 0, 0, 0, 0, 0, sx + sw, sy + sh);
                    continue;
                }
                if (S.rt) form_alert_ (1, TR ("[1][APERCU CAMERA|Fleches : avancer / tourner|W S haut/bas  A D cote  R F alt.|+ - vitesse  T ombres  Y reflets|C = POVCAM.INC   Q = quitter][ OK ]",
                                            "[1][CAMERA PREVIEW|Arrows: move / turn|W S up/down  A D side  R F alt.|+ - speed  T shadows  Y reflect.|C = POVCAM.INC   Q = quit][ OK ]"));
                graf_mouse_ (256);
                run_povray ();
                S.rt = 0;
                key ();
                graf_mouse_ (257);
                form_dial_ (3, 0, 0, 0, 0, 0, 0, sx + sw, sy + sh);   /* repaint everything */
            }
        }
        (void) first; (void) done;
    }
}

int main (int argc, char **argv)
{
    int text = 0, i;
    for (i = 1; i < argc; i++) if (!strcmp (argv[i], "-t")) text = 1;
    {   /* folder of POVSHELL */
        char d[LEN];
        Dgetpath (d, 0);
        snprintf (Povdir, sizeof Povdir, "%c:%s%s", 'A' + (int) Dgetdrv (), d, d[0] && d[strlen (d) - 1] == '\\' ? "" : "\\");
    }
    snprintf (Logpath, sizeof Logpath, "%sXPOVSHEL.LOG", Povdir);
    trace ("XPOVSHELL start, argc=%ld", argc, 0);
    defaults (); cfg_load ();
    trace ("config loaded, autorun=%ld", S.autorun, 0);
    set_language ();
    trace ("country %ld, french=%ld", tos_country, (long) French);
    if (S.autorun || text) return text_main (argc, argv);
    {
        short id = appl_init ();
        trace ("appl_init returned %ld", id, 0);
        if (id < 0) {
            put ("\r\nXPOVSHELL: the AES is not available, text mode.\r\n(press a key)\r\n");
            key ();
            return text_main (argc, argv);
        }
    }
    {   /* the dialog is 62 characters wide: too wide for a 320 pixel screen */
        short sx, sy, sw, sh;
        desk_area (&sx, &sy, &sw, &sh);
        if (sw < 620) {
            trace ("desktop %ld px wide: text mode", sw, 0);
            form_alert_ (1, TR ("[1][Ecran trop etroit pour la|fenetre (640 pixels).|Le menu texte est utilise.][ OK ]",
                              "[1][Screen too narrow for the|window (640 pixels).|The text menu is used.][ OK ]"));
            appl_exit ();
            return text_main (argc, argv);
        }
    }
    graf_mouse_ (0);
    gem_dialog ();
    trace ("dialog closed normally", 0, 0);
    appl_exit ();
    return 0;
}
