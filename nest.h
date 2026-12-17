#ifndef NEST_H
#define NEST_H
#include <stdio.h>
#define MAX_PARTS 100
#define MAX_CLAMPS 24
#define MAX_ITEMS 2000
typedef struct { double x,y; } Point;
typedef struct { double x,y,w,h; } Rect;
typedef struct {
    char type, layer[80];
    int color;
    Point a,b;
    double radius,start,end;
} Entity;
typedef struct { Entity *e; int count,qty; Rect box; unsigned char *drawing; size_t drawing_size; } Part;
typedef struct { int part,sheet,turn; double x,y; double degrees,c,s,ox,oy,w,h; } Placement;
typedef struct {
    Placement placed[MAX_ITEMS];
    int count,sheets;
} Nest;
typedef struct {
    double width,height,margin,gap,clamp_gap;
    int rotate,clamp_count;
    Rect clamps[MAX_CLAMPS];
    void (*progress)(int percent);
    int progress_start,progress_span;
} Settings;
const char *load_dxf(FILE *f,Part *part);
void free_part(Part *part);
const char *pack(const Part *parts,int count,const Settings *settings,Nest *nest,int *bad);
const char *fill_stock(const Part *,const int *,const Settings *,Nest *,int);
const char *stock_order(const Part *,int,const Settings *,int allow_large,int counts[2]);
Rect nest_bounds(const Nest *,int sheet);
int write_dxf(FILE *f,const Part *parts,const Nest *nest,int sheet,int legacy);
Point transform(Point p,const Part *part,const Placement *placement);
double arc_sweep(const Entity *e);
#endif
