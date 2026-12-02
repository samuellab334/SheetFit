#ifndef SHEETFIT_SIM_RENDER_H
#define SHEETFIT_SIM_RENDER_H
#include "sim.h"
typedef struct {
    double scale,x,y,c,s,tilt,lift;
} SimProjection;
typedef struct {
    uint32_t *pixels;
    float *depth;
    size_t capacity;
    int width,height;
} SimImage;
void sim_image_free(SimImage *);
int sim_render(SimImage *,int,int,SimProjection,const CamSim *);
int sim_render_scaled(SimImage *,int,int,SimProjection,const CamSim *,int samples);
void sim_resolve(SimImage *,int factor);
#endif
