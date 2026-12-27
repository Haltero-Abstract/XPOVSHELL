/* dspvis.h - DSP 56001 broad phase for POV-Ray 2.2 on the Atari Falcon 030 */
#ifndef DSPVIS_H
#define DSPVIS_H

extern int           DspVis_Active;   /* broad phase usable for this scene   */
extern int           DspVis_Valid;    /* the ray being traced is a primary   */
extern int           DspVis_Secondary;/* DSP also used for other rays      */
extern unsigned long DspVis_Cur;      /* candidate mask of that ray          */
extern unsigned long *DspVis_Masks;   /* one mask per pixel of the line      */
extern unsigned long *DspVis_Bit;     /* per object: its bit, 0 = always test*/
extern unsigned long DspVis_Skipped, DspVis_Tested;

void DspVis_Init  (void);             /* once, before the first pixel        */
void DspVis_Line  (int y);            /* masks of the whole line y           */
int  DspVis_RayMask (struct Ray_Struct *Ray, unsigned long *mask); /* 1 = mask valid */
void DspVis_Close (void);             /* free the DSP (idempotent)           */

#endif
