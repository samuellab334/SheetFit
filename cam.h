#ifndef SHEETFIT_CAM_H
#define SHEETFIT_CAM_H
#include "nest.h"

typedef enum { CAM_ALUMINIUM, CAM_FORM_PLY } CamMaterial;
typedef struct { int rpm, cut, plunge, ramp; double stock, stepdown; } CamPreset;
CamPreset cam_preset(CamMaterial material);

typedef struct {
    Point *drawing, *cut, *clearing;
    int count, inside, placement, clearing_count;
    double perimeter, tab_span, width, height;
    Rect bounds;
} CamLoop;
typedef struct {
    CamLoop *loops;
    int count, capacity, point_count, ignored_etch, border_intrusion;
} CamPlan;
typedef struct {
    double stock, breakthrough, diameter, stepdown;
    CamMaterial material;
} CamSettings;

const char *cam_plan(const Part *,const Nest *,int,const Settings *,const CamSettings *,CamPlan *);
void cam_free(CamPlan *);
int cam_write(FILE *,const CamPlan *,const CamSettings *);
typedef struct { double x,y,z; int feed, rapid; } CamMove;
typedef int (*CamMoveSink)(const CamMove *,void *);
int cam_trace(const CamPlan *,const CamSettings *,CamMoveSink,void *);
double cam_tab_center(const CamLoop *,int);
int cam_tab_count(const CamLoop *);
#endif
