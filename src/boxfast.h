/* boxfast.h - fast boxes and fast shading, Atari Falcon port (see boxfast.c)
   Modified and unofficial version of POV-Ray 2.2, see POVLEGAL.DOC. */
#ifndef BOXFAST_H
#define BOXFAST_H

void BoxFast_Init PARAMS((void));       /* scene parsed, camera known        */
void BoxFast_No_Rects PARAMS((void));   /* the camera is going to move       */
void BoxFast_Pixel PARAMS((RAY *Ray, int w, int h, DBL x, DBL y));
extern int BoxFast_Auto;                /* automatic groups in use */
int BoxFast_Trace PARAMS((RAY *Ray, INTERSECTION *Best));   /* autogrp.c */
int BoxFast_Shadow PARAMS((LIGHT_SOURCE *Light, DBL L, RAY *Ray, COLOUR *Colour));
void Old_Shade PARAMS((INTERSECTION *Ray_Intersection, COLOUR *Colour, RAY *Ray));
void Block_Point_Light PARAMS((LIGHT_SOURCE *Light_Source, DBL Light_Source_Depth,
  RAY *Light_Source_Ray, COLOUR *Light_Colour));

#endif
