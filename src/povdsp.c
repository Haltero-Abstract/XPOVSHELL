/* povdsp.c - DSP 56001 view transform for POVVIEW (code: PVTX.S56) */
#include <stdio.h>
#include <string.h>
#include <mint/osbind.h>
#include <mint/falcon.h>
#include "pvtx.h"

#define HOST_ISR   (*(volatile unsigned char *) 0xFFFFA202UL)
#define HOST_DATA  (*(volatile unsigned long *) 0xFFFFA204UL)

static void Put (long w) { while (!(HOST_ISR & 2)) ; HOST_DATA = (unsigned long) w & 0xFFFFFFUL; }
static long Get (void)
  {
  unsigned long v;
  while (!(HOST_ISR & 1)) ;
  v = HOST_DATA & 0xFFFFFFUL;
  if (v & 0x800000UL) v |= 0xFF000000UL;
  return (long) v;
  }

static int locked = 0;
int Vtx_Open (void)
  {
  static unsigned char pk[512 * 3];
  long i, n = (long) pvtx_code_words;
  if (Dsp_Lock () != 0) return 0;
  locked = 1;
  for (i = 0; i < n; i++)
    { pk[3*i] = (unsigned char) (pvtx_code[i] >> 16); pk[3*i+1] = (unsigned char) (pvtx_code[i] >> 8); pk[3*i+2] = (unsigned char) pvtx_code[i]; }
  Dsp_ExecBoot ((char *) pk, n, 0);
  return 1;
  }

void Vtx_Close (void) { if (locked) { Dsp_Unlock (); locked = 0; } }

static long sn; static const long *scam, *sin_; static long *sout;
static long job (void)
  {
  long i; int j;
  Put (sn);
  for (j = 0; j < 12; j++) Put (scam[j]);
  for (i = 0; i < sn; i++)
    {
    Put (sin_[3*i]); Put (sin_[3*i+1]); Put (sin_[3*i+2]);
    sout[3*i] = Get (); sout[3*i+1] = Get (); sout[3*i+2] = Get ();
    }
  return 0;
  }

void Vtx_Run (int n, const long *cam12, const long *in, long *out)
  {
  sn = n; scam = cam12; sin_ = in; sout = out;
  Supexec (job);
  }
