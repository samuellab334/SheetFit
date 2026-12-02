#ifndef SHEETFIT_SIM_H
#define SHEETFIT_SIM_H
#include "cam.h"
#include <stdint.h>

#define SIM_MAX_CLAMPS 24

typedef struct { Rect base; double height; } SimClamp;
typedef struct {
    CamMove *moves,current;
    int count,capacity,next;
    double fraction,duration,elapsed,width,height,stock,radius,tool_length,pitch;
    int cols,rows,clamp_count,collision;
    SimClamp clamps[SIM_MAX_CLAMPS];
    uint8_t *removed,*surface;
    int *dirty_min,*dirty_max,first_dirty,last_dirty;
} CamSim;

int sim_build(CamSim *,const CamPlan *,const CamSettings *,double,double);
const char *sim_check_job(const CamSim *);
void sim_free(CamSim *);
int sim_detail_region(CamSim *,const CamSim *,Rect,double pitch);
void sim_reset(CamSim *);
int sim_add_clamp(CamSim *,Rect,double);
/* Returns 1 while more motion is available, 0 at the end, -1 on collision. */
int sim_advance(CamSim *,double seconds);
#endif
