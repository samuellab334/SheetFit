#include "nest.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <errno.h>
#include <float.h>

#define PI 3.14159265358979323846
#define EPS 0.000000001
#define MAX_ENTITIES 50000
#define MAX_FREE 6000
static double min(double a,double b){return a<b?a:b;}
static double max(double a,double b){return a>b?a:b;}
static double angle(double x){x=fmod(x,360);return x<0?x+360:x;}
double arc_sweep(const Entity *e){return e->type=='C'?360:angle(e->end-e->start);}
static Point polar(Point p,double r,double degrees){
    double a=degrees*PI/180;
    return (Point){p.x+r*cos(a),p.y+r*sin(a)};
}

typedef struct {int code; char value[512];} Pair;
static int line(FILE *f,char *s){
    if(!fgets(s,512,f))return 0;
    size_t n=strlen(s);
    if(n==511 && s[n-1]!='\n')return -1;
    while(n && (unsigned char)s[n-1]<=32)s[--n]=0;
    return 1;
}
static int pair(FILE *f,Pair *g){
    char buf[512],*end;
    int status=line(f,buf);
    if(status<=0)return status;
    long code=strtol(buf,&end,10);
    if(end==buf || *end || code<0 || code>1071 || line(f,g->value)!=1)return -1;
    g->code=(int)code;
    char *v=g->value;
    while(*v==' ' || *v=='\t')v++;
    if(v!=g->value)memmove(g->value,v,strlen(v)+1);
    return 1;
}
static int number(const char *s,double *v){
    char *end;
    *v=strtod(s,&end);
    return end!=s && !*end && isfinite(*v) && fabs(*v)<=1e9;
}
static void bounds(Point p,double *b){
    b[0]=min(b[0],p.x); b[1]=min(b[1],p.y);
    b[2]=max(b[2],p.x); b[3]=max(b[3],p.y);
}
void free_part(Part *part){free(part->e);free(part->drawing);*part=(Part){0};}
static const char *add_entity(Part *part,int *capacity,Entity e,double *b){
        if(part->count==MAX_ENTITIES)return "DXF has more than 50,000 segments.";
        if(part->count==(*capacity)){
            (*capacity)=(*capacity)?(*capacity)*2:64;
            Entity *next=realloc(part->e,(size_t)(*capacity)*sizeof(*next));
            if(!next)return "Out of memory.";
            part->e=next;
        }
        part->e[part->count++]=e;
        if(e.type=='L'){bounds(e.a,b);bounds(e.b,b);}
        else if(e.type=='C'){
            bounds((Point){e.a.x-e.radius,e.a.y-e.radius},b);
            bounds((Point){e.a.x+e.radius,e.a.y+e.radius},b);
        }else{
            bounds(polar(e.a,e.radius,e.start),b);
            bounds(polar(e.a,e.radius,e.end),b);
            for(int a=0;a<360;a+=90)
                if(angle(a-e.start)<=arc_sweep(&e)+EPS)bounds(polar(e.a,e.radius,a),b);
        }
    return NULL;
}
typedef struct {Point p; double bulge;} Vertex;
static const char *light_poly(FILE *f,Pair *g,Part *p,int *capacity,double *bounds_out){
    Vertex *vertices=NULL;
    Entity e={0};
    strcpy(e.layer,"0");e.color=256;
    int n=0,cap=0,expected=-1,closed=0,yseen=0,status;
    const char *err="Invalid lightweight polyline.";
    while((status=pair(f,g))==1 && g->code){
        double v;
        if(g->code==8){
            if(!g->value[0] || strlen(g->value)>=sizeof(e.layer))goto done;
            strcpy(e.layer,g->value);continue;
        }
        switch(g->code){
            case 10:case 20:case 42:case 70:case 90:case 62:case 38:case 39:
            case 40:case 41:case 43:case 67:case 210:case 220:case 230:break;
            default:continue;
        }
        if(!number(g->value,&v))goto done;
        switch(g->code){
            case 10:
                if(n==MAX_ENTITIES || (n && !yseen))goto done;
                if(n==cap){
                    cap=cap?cap*2:16;
                    Vertex *next=realloc(vertices,(size_t)cap*sizeof(*next));
                    if(!next){err="Out of memory.";goto done;}
                    vertices=next;
                }
                vertices[n++]=(Vertex){{v,0},0};yseen=0;break;
            case 20:if(!n || yseen)goto done;vertices[n-1].p.y=v;yseen=1;break;
            case 42:if(!n)goto done;vertices[n-1].bulge=v;break;
            case 90:expected=(int)v;break;
            case 70:closed=(int)v&1;break;
            case 62:if(v>0 && v<=256)e.color=(int)v;break;
            default:if(v!=(g->code==230?1:0)){
                err="Only flat, zero-width XY polylines are supported.";goto done;
            }
        }
    }
    if(status!=1 || n<2 || !yseen || n!=expected)goto done;
    for(int i=0;i<n-1+closed;i++){
        Point a=vertices[i].p,b=vertices[(i+1)%n].p;
        double bulge=vertices[i].bulge,dx=b.x-a.x,dy=b.y-a.y;
        if(dx==0 && dy==0){if(bulge)goto done;continue;}
        e.type='L';e.a=a;e.b=b;
        if(bulge){
            double k=(1/bulge-bulge)/4;
            e.a=(Point){(a.x+b.x)/2-dy*k,(a.y+b.y)/2+dx*k};
            double rx=a.x-e.a.x,ry=a.y-e.a.y;
            e.radius=sqrt(rx*rx+ry*ry);
            if(!isfinite(e.radius) || e.radius<=0)goto done;
            e.type='A';
            if(bulge<0){Point tmp=a;a=b;b=tmp;}
            e.start=angle(atan2(a.y-e.a.y,a.x-e.a.x)*180/PI);
            e.end=angle(atan2(b.y-e.a.y,b.x-e.a.x)*180/PI);
            if(arc_sweep(&e)<=EPS)goto done;
        }
        const char *problem=add_entity(p,capacity,e,bounds_out);
        if(problem){err=problem;goto done;}
    }
    err=NULL;
done:
    free(vertices);return err;
}
const char *load_dxf(FILE *f,Part *part){
    Pair g;
    int reading=0,status,capacity=0,units=0,ended=0,metric=1;
    double b[]={DBL_MAX,DBL_MAX,-DBL_MAX,-DBL_MAX};
    const char *err="Incomplete or unreadable ASCII DXF.";
    *part=(Part){0};
    part->qty=1;
    while((status=pair(f,&g))==1){
        if(g.code==9 && (!strcmp(g.value,"$INSUNITS") || !strcmp(g.value,"$MEASUREMENT"))){
            int insert=!strcmp(g.value,"$INSUNITS");
            double v;
            if(pair(f,&g)!=1 || !number(g.value,&v))goto failed;
            if(insert)units=(int)v;else metric=(int)v;
        }
        if(g.code==0 && !strcmp(g.value,"SECTION")){
            if(pair(f,&g)!=1 || g.code!=2)goto failed;
            if(!strcmp(g.value,"ENTITIES")){reading=1;break;}
        }
    }
    if(!reading || pair(f,&g)!=1)goto failed;
    if((units && units!=4) || (!units && !metric)){
        err="DXF uses non-millimetre units. Export the part in mm.";goto failed;
    }
    while(g.code==0){
        if(!strcmp(g.value,"ENDSEC")){ended=1;break;}
        if(!strcmp(g.value,"LWPOLYLINE")){
            err=light_poly(f,&g,part,&capacity,b);
            if(err)goto failed;
            err="Incomplete or unreadable ASCII DXF.";continue;
        }
        Entity e={0};
        strcpy(e.layer,"0");
        e.color=256;
        if(!strcmp(g.value,"LINE"))e.type='L';
        else if(!strcmp(g.value,"ARC"))e.type='A';
        else if(!strcmp(g.value,"CIRCLE"))e.type='C';
        else {err="Unsupported entity. Export as 2D LINE, ARC and CIRCLE geometry.";goto failed;}
        unsigned fields=0;
        while((status=pair(f,&g))==1 && g.code!=0){
            double v=0;
            if(g.code==8){
                if(!g.value[0] || strlen(g.value)>=sizeof(e.layer))goto failed;
                strcpy(e.layer,g.value);
            }
            if((g.code>=10 && g.code<=51) || g.code==62 || g.code==67 || (g.code>=210 && g.code<=230)){
                if(!number(g.value,&v))goto failed;
            }
            switch(g.code){
                case 10:e.a.x=v; fields|=1;break;
                case 20:e.a.y=v; fields|=2;break;
                case 11:e.b.x=v; fields|=4;break;
                case 21:e.b.y=v; fields|=8;break;
                case 40:e.radius=v;fields|=16;break;
                case 50:e.start=angle(v);fields|=32;break;
                case 51:e.end=angle(v);fields|=64;break;
                case 62:if(v>0 && v<=256)e.color=(int)v;break;
                case 30:case 31:case 39:case 67:case 210:case 220:
                    if(fabs(v)>EPS){err="Only flat XY model-space geometry is supported.";goto failed;}break;
                case 230:if(fabs(v-1)>EPS){err="Only flat XY geometry is supported.";goto failed;}break;
            }
        }
        if(status!=1)goto failed;
        unsigned needed=e.type=='L'?15:e.type=='C'?19:115;
        if((fields&needed)!=needed || (e.type!='L' && e.radius<=0) || (e.type=='A' && arc_sweep(&e)<=EPS))goto failed;
        err=add_entity(part,&capacity,e,b);
        if(err)goto failed;
        err="Incomplete or unreadable ASCII DXF.";
    }
    if(!ended || !part->count || b[2]-b[0]<=EPS || b[3]-b[1]<=EPS)goto failed;
    part->box=(Rect){b[0],b[1],b[2]-b[0],b[3]-b[1]};
    return NULL;
failed:
    free_part(part);
    return err;
}

typedef struct {Rect *r; int count,capacity;} FreeRects;
static int add_rect(FreeRects *list,Rect r){
    if(r.w<=EPS || r.h<=EPS)return 1;
    if(list->count==MAX_FREE)return 0;
    if(list->count==list->capacity){
        int cap=list->capacity?list->capacity*2:16;
        if(cap>MAX_FREE)cap=MAX_FREE;
        Rect *r=realloc(list->r,(size_t)cap*sizeof(*r));
        if(!r)return 0;
        list->r=r;list->capacity=cap;
    }
    list->r[list->count++]=r;
    return 1;
}
static int contains(Rect a,Rect b){
    return b.x>=a.x-EPS && b.y>=a.y-EPS &&
           b.x+b.w<=a.x+a.w+EPS && b.y+b.h<=a.y+a.h+EPS;
}
static int subtract(FreeRects *list,Rect block){
    int original=list->count;
    for(int i=original-1;i>=0;i--){
        Rect r=list->r[i];
        double right=r.x+r.w,top=r.y+r.h;
        double br=block.x+block.w,bt=block.y+block.h;
        if(block.x>=right-EPS || br<=r.x+EPS || block.y>=top-EPS || bt<=r.y+EPS)continue;
        list->r[i]=list->r[--list->count];
        if(!add_rect(list,(Rect){r.x,r.y,block.x-r.x,r.h}) ||
           !add_rect(list,(Rect){br,r.y,right-br,r.h}) ||
           !add_rect(list,(Rect){r.x,r.y,r.w,block.y-r.y}) ||
           !add_rect(list,(Rect){r.x,bt,r.w,top-bt}))return 0;
    }
    for(int i=0;i<list->count;i++){
        for(int j=i+1;j<list->count;){
            if(contains(list->r[i],list->r[j]))list->r[j]=list->r[--list->count];
            else if(contains(list->r[j],list->r[i])){
                list->r[i]=list->r[--list->count];i--;break;
            }else j++;
        }
    }
    return 1;
}
typedef struct {Rect b;double deg,c,s;} Orientation;
typedef struct {Orientation option[184];int n;} Orientations;
static Point spin(Point p,Rect box,double c,double s){
    double x=p.x-box.x,y=p.y-box.y;
    return (Point){x*c-y*s,x*s+y*c};
}
static Orientation orientation(const Part *part,double deg){
    double c=cos(deg*PI/180),s=sin(deg*PI/180);
    double b[]={DBL_MAX,DBL_MAX,-DBL_MAX,-DBL_MAX};
    for(int i=0;i<part->count;i++){
        const Entity *e=&part->e[i];
        Point a=spin(e->a,part->box,c,s);
        if(e->type=='L'){bounds(a,b);bounds(spin(e->b,part->box,c,s),b);}
        else{
            double start=e->start+deg;
            bounds(polar(a,e->radius,start),b);bounds(polar(a,e->radius,e->end+deg),b);
            for(int k=0;k<360;k+=90)if(e->type=='C' || angle(k-start)<=arc_sweep(e)+EPS)
                bounds(polar(a,e->radius,k),b);
        }
    }
    return (Orientation){{b[0],b[1],b[2]-b[0],b[3]-b[1]},deg,c,s};
}
static void options(const Part *p,Orientations *out,int rotate){
    Rect b=p->box;
    out->option[0]=(Orientation){{0,0,b.w,b.h},0,1,0};out->n=1;
    if(!rotate)return;
    out->option[out->n++]=(Orientation){{-b.h,0,b.h,b.w},90,0,1};
    if(!p->count)return;
    double longest=0,aligned=0;
    for(int j=0;j<p->count;j++)if(p->e[j].type=='L'){
        double x=p->e[j].b.x-p->e[j].a.x,y=p->e[j].b.y-p->e[j].a.y;
        if(x*x+y*y>longest){longest=x*x+y*y;aligned=fmod(angle(-atan2(y,x)*180/PI),90);}
    }
    for(int j=1;j<182;j++){
        double deg=j<180?j:aligned+(j-180)*90;
        if(deg<1e-10 || fabs(deg-90)<1e-10)continue;
        Orientation o=orientation(p,deg);
        int dominated=0;
        for(int k=0;k<out->n;k++)if(out->option[k].b.w<=o.b.w+EPS && out->option[k].b.h<=o.b.h+EPS){dominated=1;break;}
        if(!dominated)out->option[out->n++]=o;
    }
}
typedef struct {Rect rect;double score1,score2;int turn,ok;} Candidate;
static Candidate choose(const FreeRects *list,const Orientations *angles,const Settings *s,int mode){
    Candidate best={0};
    for(int i=0;i<list->count;i++){
        Rect r=list->r[i];
        int limit=mode<3?1+s->rotate:angles->n;
        for(int turn=0;turn<limit;turn++){
            Rect box=angles->option[turn].b;
            double w=box.w+s->gap,h=box.h+s->gap;
            double dx=r.w-w,dy=r.h-h;
            if(dx < -EPS || dy < -EPS)continue;
            double first=mode==3?w*h:mode==4?r.y+h:mode==1?r.w*r.h-w*h:mode==2?r.y+h:min(dx,dy);
            double second=mode==2?r.x:max(dx,dy);
            if(!best.ok || first<best.score1-EPS ||
               (fabs(first-best.score1)<=EPS && second<best.score2-EPS))
                best=(Candidate){{r.x,r.y,w,h},first,second,turn,1};
        }
    }
    return best;
}
static int init_sheet(FreeRects *list,const Settings *s){
    if(!add_rect(list,(Rect){s->margin,s->margin,s->width-2*s->margin+s->gap,s->height-2*s->margin+s->gap}))return 0;
    for(int i=0;i<s->clamp_count;i++){
        Rect r=s->clamps[i];
        double q=s->clamp_gap,g=s->gap;
        if(!subtract(list,(Rect){r.x-q,r.y-q,r.w+2*q+g,r.h+2*q+g}))return 0;
    }
    return 1;
}
typedef struct {int part,sequence;double primary,secondary;} Item;
static int compare(const void *av,const void *bv){
    const Item *a=av,*b=bv;
    if(a->primary!=b->primary)return a->primary>b->primary?-1:1;
    if(a->secondary!=b->secondary)return a->secondary>b->secondary?-1:1;
    return a->sequence-b->sequence;
}
static const char *trial(const Part *parts,int count,const Settings *s,Nest *n,int *bad,int mode,const Orientations *angles,unsigned seed){
    Item items[MAX_ITEMS];
    FreeRects *sheets=calloc(MAX_ITEMS,sizeof(*sheets));
    if(!sheets)return "Out of memory.";
    int total=0,opened=0;
    const char *error=NULL;
    for(int p=0;p<count;p++){
        Rect b=parts[p].box;
        for(int j=0;j<parts[p].qty;j++){
            items[total]=(Item){p,total,mode==1?max(b.w,b.h):b.w*b.h,min(b.w,b.h)};
            if(seed){
                seed=1664525u*seed+1013904223u;
                items[total].primary*=0.45+(seed>>8)/16777216.0;
            }
            total++;
        }
    }
    qsort(items,(size_t)total,sizeof(*items),compare);
    n->count=n->sheets=0;
    for(int i=0;i<total;i++){
        int j,p=items[i].part;
        Candidate spot={0};
        for(j=0;j<opened;j++){
            spot=choose(&sheets[j],&angles[p],s,mode);
            if(spot.ok)break;
        }
        if(j==opened){
            opened++;
            if(!init_sheet(&sheets[j],s)){error="Nest exceeded available packing space or memory.";break;}
            spot=choose(&sheets[j],&angles[p],s,mode);
            if(!spot.ok){*bad=p;error="Part cannot fit a sheet with these settings.";break;}
        }
        if(!subtract(&sheets[j],spot.rect)){error="Nest exceeded available packing space or memory.";break;}
        Orientation o=angles[p].option[spot.turn];
        n->placed[n->count++]=(Placement){p,j,o.deg!=0,spot.rect.x,spot.rect.y,o.deg,o.c,o.s,o.b.x,o.b.y,o.b.w,o.b.h};
    }
    n->sheets=opened;
    for(int i=0;i<opened;i++)free(sheets[i].r);
    free(sheets);
    return error;
}
static Rect add_to_bounds(Rect b,Placement p){
    if(!b.w || !b.h)return (Rect){p.x,p.y,p.w,p.h};
    double x=min(b.x,p.x),y=min(b.y,p.y);
    return (Rect){x,y,max(b.x+b.w,p.x+p.w)-x,max(b.y+b.h,p.y+p.h)-y};
}
Rect nest_bounds(const Nest *n,int sheet){
    Rect bounds={0};
    for(int i=0;i<n->count;i++)if(n->placed[i].sheet==sheet)
        bounds=add_to_bounds(bounds,n->placed[i]);
    return bounds;
}
static int prefer_layout(const Nest *candidate,const Nest *current){
    if(!current->count || candidate->sheets!=current->sheets)
        return !current->count || candidate->sheets<current->sheets;
    Rect boxes[2][MAX_ITEMS]={0};
    const Nest *layouts[]={candidate,current};
    double area[2]={0},right[2]={0},top[2]={0};
    for(int k=0;k<2;k++){
        const Nest *n=layouts[k];
        for(int i=0;i<n->count;i++){
            Placement q=n->placed[i];
            boxes[k][q.sheet]=add_to_bounds(boxes[k][q.sheet],q);
        }
        for(int i=0;i<n->sheets;i++){
            Rect b=boxes[k][i];
            area[k]+=b.w*b.h;
            right[k]+=b.x+b.w;
            top[k]+=b.y+b.h;
        }
    }
    if(fabs(area[0]-area[1])>EPS)return area[0]<area[1];
    if(fabs(right[0]-right[1])>EPS)return right[0]<right[1];
    return top[0]<top[1]-EPS;
}
#include "contour.inc"
static void packing_progress(const Settings *settings,int percent){
    if(settings->progress)settings->progress(settings->progress_span?
        settings->progress_start+settings->progress_span*percent/100:percent);
}
const char *pack(const Part *parts,int count,const Settings *s,Nest *nest,int *bad){
    *bad=-1;
    if(count<1)return "Add at least one DXF.";
    if(s->width<=0 || s->height<=0 || s->margin<0 || s->gap<0 || s->clamp_gap<0 ||
       s->margin*2>=s->width || s->margin*2>=s->height)return "Check the sheet size, margins and spacing.";
    for(int i=0;i<s->clamp_count;i++){
        Rect r=s->clamps[i];
        if(r.x<0 || r.y<0 || r.w<=0 || r.h<=0 || r.x+r.w>s->width+EPS || r.y+r.h>s->height+EPS)
            return "Each clamp zone must fit inside the sheet.";
    }
    int total=0;
    for(int i=0;i<count;i++){
        if(parts[i].qty<1 || parts[i].qty>MAX_ITEMS-total)return "Use 1 to 2,000 parts per job.";
        total+=parts[i].qty;
    }
    Orientations *orient=calloc(count,sizeof(*orient));
    if(!orient)return "Out of memory.";
    for(int i=0;i<count;i++){
        options(&parts[i],&orient[i],s->rotate);
        packing_progress(s,20*(i+1)/count);
    }
    Nest candidate;
    const char *error=NULL;
    int best=MAX_ITEMS+1;
    nest->count=0;
    for(int mode=0;mode<(s->rotate?6:3);mode++){
        packing_progress(s,20+30*mode/(s->rotate?6:3));
        int failed=-1;
        const char *problem=trial(parts,count,s,&candidate,&failed,mode,orient,0);
        if(problem){error=problem;*bad=failed;continue;}
        if(prefer_layout(&candidate,nest)){
            *nest=candidate;best=candidate.sheets;
        }
    }
    packing_progress(s,50);
    contour_search(parts,count,s,nest,&best,0);
    if(best<=MAX_ITEMS)compact_left(parts,s,nest);
    if(best<=MAX_ITEMS && nest->sheets>1){
        unsigned long long budget=80000000;
        packing_progress(s,86);
        while(empty_last(parts,count,s,nest,&budget)){}
        int runs=total<=100?48:total<=400?16:4;
        for(int i=0;i<runs && nest->sheets>1;i++){
            int failed=-1;
            packing_progress(s,87+2*i/runs);
            unsigned seed=2654435761u*(unsigned)(i+1);
            if(trial(parts,count,s,&candidate,&failed,i%(s->rotate?6:3),orient,seed))continue;
            if(candidate.sheets<nest->sheets){
                compact_left(parts,s,&candidate);
                *nest=candidate;
                while(empty_last(parts,count,s,nest,&budget)){}
            }
        }
    }
    if(best<=MAX_ITEMS){
        /* Start the additional search with the previous version's completed
           layout. Rank full layouts before adopting a replacement. */
        best=nest->sheets;
        candidate=*nest;
        contour_search(parts,count,s,&candidate,&best,1);
        compact_left(parts,s,&candidate);
        unsigned long long extra=600000000ULL;
        while(empty_last(parts,count,s,&candidate,&extra)){}
        if(prefer_layout(&candidate,nest))*nest=candidate;
        int rounds=total<=100?2048:total<=400?512:64;
        for(int i=0;i<rounds;i++){
            if(i%16==0)packing_progress(s,95+4*i/rounds);
            int failed=-1;
            unsigned seed=2246822519u*(unsigned)(i+1);
            if(trial(parts,count,s,&candidate,&failed,i%(s->rotate?6:3),orient,seed))continue;
            if(candidate.sheets==nest->sheets && candidate.sheets>1 && i%64==0 && extra>COLUMNS){
                while(empty_last(parts,count,s,&candidate,&extra)){}
            }
            if(prefer_layout(&candidate,nest)){
                compact_left(parts,s,&candidate);
                if(prefer_layout(&candidate,nest))*nest=candidate;
            }
        }
    }
    if(best<=MAX_ITEMS && nest->sheets==1 && !s->clamp_count){
        double right=0,lower=0;
        for(int i=0;i<nest->count;i++)right=max(right,nest->placed[i].x+nest->placed[i].w);
        for(int i=0;i<count;i++){
            double width=DBL_MAX;
            for(int j=0;j<orient[i].n;j++){
                Rect b=orient[i].option[j].b;
                if(b.h<=s->height-2*s->margin+EPS)width=min(width,b.w);
            }
            lower=max(lower,min(width,right-s->margin));
        }
        Settings narrow=*s;
        narrow.progress=NULL;
        double upper=right-s->margin;
        /* Test vertical strips independently. A failed heuristic search
           only advances this search's trial width, never rejects a layout. */
        for(int pass=0;pass<7 && upper-lower>1;pass++){
            double width=(lower+upper)*.5;
            narrow.width=width+2*s->margin;
            int sheets=1;
            candidate=(Nest){0};
            contour_search(parts,count,&narrow,&candidate,&sheets,1);
            if(!candidate.count){
                lower=width;continue;
            }
            if(prefer_layout(&candidate,nest))*nest=candidate;
            upper=width;
        }
    }
    if(best<=MAX_ITEMS){
        refine_pockets(parts,s,nest);
        repack_pockets(parts,s,nest);
    }
    free(orient);
    if(best>MAX_ITEMS)return error;
    packing_progress(s,100);
    *bad=-1;return NULL;
}
Point transform(Point p,const Part *part,const Placement *pos){
    Point q=spin(p,part->box,pos->degrees?pos->c:1,pos->s);
    return (Point){q.x-pos->ox+pos->x,q.y-pos->oy+pos->y};
}

static void xy(FILE *f,Point p,int index){
    fprintf(f,"%d\r\n%.9f\r\n%d\r\n%.9f\r\n%d\r\n0.0\r\n",10+index,p.x,20+index,p.y,30+index);
}
#include "dxf_template.h"
int write_dxf(FILE *f,const Part *parts,const Nest *nest,int sheet,int legacy){
    // Keep the legacy Toolpath format and a complete modern model space.
    const char *layer[256]={"0"};
    int colors[256]={7},layers=1;
    for(int i=0;i<nest->count;i++){
        const Placement *pos=&nest->placed[i];
        if(pos->sheet!=sheet)continue;
        const Part *p=&parts[pos->part];
        for(int j=0;j<p->count;j++){
            const Entity *e=&p->e[j];
            int k=0;
            while(k<layers && strcmp(layer[k],e->layer))k++;
            if(k==layers){
                if(layers==256)return 0;
                layer[layers]=e->layer;colors[layers++]=e->color==256?7:e->color;
            }
        }
    }
    if(legacy){
        fputs("0\r\nSECTION\r\n2\r\nHEADER\r\n9\r\n$ACADVER\r\n1\r\nAC1009\r\n"
              "9\r\n$LUNITS\r\n70\r\n2\r\n0\r\nENDSEC\r\n0\r\nSECTION\r\n2\r\nTABLES\r\n"
              "0\r\nTABLE\r\n2\r\nLTYPE\r\n70\r\n1\r\n0\r\nLTYPE\r\n2\r\nCONTINUOUS\r\n"
              "70\r\n0\r\n3\r\nSolid line\r\n72\r\n65\r\n73\r\n0\r\n40\r\n0.0\r\n"
              "0\r\nENDTAB\r\n0\r\nTABLE\r\n2\r\nLAYER\r\n",f);
        fprintf(f,"70\r\n%d\r\n",layers);
        for(int j=0;j<layers;j++)
            fprintf(f,"0\r\nLAYER\r\n2\r\n%s\r\n70\r\n0\r\n62\r\n%d\r\n6\r\nCONTINUOUS\r\n",layer[j],colors[j]);
        fputs("0\r\nENDTAB\r\n0\r\nENDSEC\r\n0\r\nSECTION\r\n2\r\nBLOCKS\r\n"
              "0\r\nENDSEC\r\n0\r\nSECTION\r\n2\r\nENTITIES\r\n",f);
    }else{
        fputs(dxf_header,f);
        int count=2;
        for(int j=0;j<layers;j++)if(strcmp(layer[j],"0") && strcmp(layer[j],"Defpoints"))count++;
        fprintf(f,"70\r\n%d\r\n",count);
        fputs(dxf_layers,f);
        for(int j=0;j<layers;j++){
            if(!strcmp(layer[j],"0") || !strcmp(layer[j],"Defpoints"))continue;
            fprintf(f,"0\r\nLAYER\r\n5\r\n%X\r\n330\r\n1\r\n100\r\nAcDbSymbolTableRecord\r\n"
                      "100\r\nAcDbLayerTableRecord\r\n2\r\n%s\r\n70\r\n0\r\n62\r\n%d\r\n6\r\nCONTINUOUS\r\n"
                      "370\r\n-3\r\n390\r\n13\r\n",j+256,layer[j],colors[j]);
        }
        fputs(dxf_entities,f);
    }
    unsigned handle=1024;
    for(int i=0;i<nest->count;i++){
        const Placement *pos=&nest->placed[i];
        if(pos->sheet!=sheet)continue;
        const Part *p=&parts[pos->part];
        for(int j=0;j<p->count;j++){
            const Entity *e=&p->e[j];
            fprintf(f,"0\r\n%s\r\n",e->type=='L'?"LINE":e->type=='A'?"ARC":"CIRCLE");
            if(!legacy)fprintf(f,"5\r\n%X\r\n330\r\n" DXF_MODEL_OWNER "\r\n100\r\nAcDbEntity\r\n",handle++);
            fprintf(f,"8\r\n%s\r\n",e->layer);
            if(e->color!=256)fprintf(f,"62\r\n%d\r\n",e->color);
            if(!legacy)fprintf(f,"100\r\n%s\r\n",e->type=='L'?"AcDbLine":"AcDbCircle");
            xy(f,transform(e->a,p,pos),0);
            if(e->type=='L')xy(f,transform(e->b,p,pos),1);
            else{
                fprintf(f,"40\r\n%.9f\r\n",e->radius);
                if(e->type=='A'){
                    if(!legacy)fputs("100\r\nAcDbArc\r\n",f);
                    fprintf(f,"50\r\n%.9f\r\n51\r\n%.9f\r\n",angle(e->start+pos->degrees),angle(e->end+pos->degrees));
                }
            }
        }
    }
    fputs(legacy?"0\r\nENDSEC\r\n0\r\nEOF\r\n":dxf_trailer,f);
    return !ferror(f);
}

const char *fill_stock(const Part *parts,const int *selected,const Settings *s,Nest *n,int sheet){
    Column columns[COLUMNS]={0};
    Skyline occupied={columns,COLUMNS,0,0};
    double pitch=(s->width-2*s->margin)/COLUMNS;
    Shapes *sets=calloc(MAX_PARTS,sizeof(*sets));
    if(!sets)return "Insufficient memory for stock fill.";
    const char *error=NULL;
    for(int i=0;i<n->count;i++){
        Placement q=n->placed[i];if(q.sheet!=sheet)continue;
        Orientation o={{q.ox,q.oy,q.w,q.h},q.degrees,q.c,q.s};
        Silhouette v={0};silhouette(parts+q.part,o,pitch,&v);refine_sections(parts+q.part,&v,pitch);
        block_placed(&occupied,&v,q,pitch,s);free(v.sections);
    }
    int active[MAX_PARTS]={0},remaining=0;
    for(int i=0;i<MAX_PARTS;i++)if(selected[i]){
        if(!prepare_shapes(parts+i,s,pitch,0,sets+i)){
            if(!sets[i].v){error="Could not prepare stock part.";goto done;}
            continue;
        }
        active[i]=1;remaining++;
    }
    /* Cycle through the chosen parts while each can still fit. Occupancy
       only grows, so an exhausted part never needs another search. */
    while(remaining && n->count<MAX_ITEMS){
        for(int i=0;i<MAX_PARTS && n->count<MAX_ITEMS;i++)if(active[i]){
            int choice=-1,column=0;double bottom=0,best=DBL_MAX;
            for(int a=0;a<sets[i].n;a++){
                Silhouette *v=sets[i].v+a;
                for(int x=0;x+v->width<=COLUMNS;x++){
                    double limit=s->height-2*s->margin-v->o.b.h;
                    double y=lowest_free(&occupied,v,x,limit+EPS);
                    if(y<=limit+EPS && (y+v->o.b.h<best-EPS ||
                       (fabs(y+v->o.b.h-best)<=EPS && x<column))){
                        choice=a;column=x;bottom=y;best=y+v->o.b.h;
                    }
                }
            }
            if(choice<0){active[i]=0;remaining--;continue;}
            Silhouette *v=sets[i].v+choice;Orientation o=v->o;
            Placement q={i,sheet,o.deg!=0,s->margin+column*pitch,s->margin+bottom,o.deg,o.c,o.s,o.b.x,o.b.y,o.b.w,o.b.h};
            n->placed[n->count++]=q;block_placed(&occupied,v,q,pitch,s);
        }
    }
done:
    for(int i=0;i<MAX_PARTS;i++){
        for(int j=0;j<sets[i].n;j++)free(sets[i].v[j].sections);
        free(sets[i].v);
    }
    free(sets);return error;
}

/* Try independent purchase plans using the same clearance, rotation and
   rectangle placement rules as the regular nester. */
static int purchase_cost(const int counts[2]){
    return 16*counts[0]+25*counts[1];
}
static void consider_purchase(int best[2],const int candidate[2]){
    int cost=purchase_cost(candidate),prior=purchase_cost(best);
    if(!prior || cost<prior ||
       (cost==prior && candidate[0]+candidate[1]<best[0]+best[1])){
        best[0]=candidate[0];best[1]=candidate[1];
    }
}
static void mixed_purchase(const Part *parts,int count,const Settings size[2],
                           const Orientations *angles,const int *large_only,
                           int large_limit,int mode,unsigned seed,int best[2]){
    Item items[MAX_ITEMS];int total=0,opened=0,counts[2]={0};
    FreeRects *sheets=calloc(MAX_ITEMS,sizeof(*sheets));
    unsigned char sheet_size[MAX_ITEMS];
    if(!sheets)return;
    for(int p=0;p<count;p++){
        Rect b=parts[p].box;
        for(int j=0;j<parts[p].qty;j++){
            double score=mode%3==1?max(b.w,b.h):b.w*b.h;
            if(seed){seed=1664525u*seed+1013904223u;score*=.65+(seed>>8)/16777216.0;}
            items[total]=(Item){p,total,score+(large_only[p]?1e12:0),min(b.w,b.h)};
            total++;
        }
    }
    qsort(items,(size_t)total,sizeof(*items),compare);
    int done=0;
    for(;done<total;done++){
        int p=items[done].part,j;
        Candidate spot={0};
        for(j=0;j<opened;j++){
            if(large_only[p] && !sheet_size[j])continue;
            spot=choose(&sheets[j],&angles[p],&size[sheet_size[j]],3+mode%3);
            if(spot.ok)break;
        }
        if(j==opened){
            int big=counts[1]<large_limit;
            if(large_only[p] && !big)break;
            /* For this budget, open large sheets before small ones so that
               small parts can reuse the stock occupied by oversized parts. */
            counts[big]++;
            if(purchase_cost(best) && purchase_cost(counts)>purchase_cost(best))break;
            sheet_size[opened++]=(unsigned char)big;
            if(!init_sheet(&sheets[j],&size[big]))break;
            spot=choose(&sheets[j],&angles[p],&size[big],3+mode%3);
            if(!spot.ok)break;
        }
        if(!subtract(&sheets[j],spot.rect))break;
    }
    if(done==total)consider_purchase(best,counts);
    for(int i=0;i<opened;i++)free(sheets[i].r);
    free(sheets);
}
const char *stock_order(const Part *parts,int count,const Settings *base,int allow_large,int counts[2]){
    counts[0]=counts[1]=0;
    if(count<1)return NULL;
    if(count>MAX_PARTS)return "Too many DXFs in a stock group.";
    int total=0;
    for(int i=0;i<count;i++){
        if(parts[i].qty<1 || parts[i].qty>MAX_ITEMS-total)return "Invalid stock-group quantity.";
        total+=parts[i].qty;
    }
    Settings size[2]={*base,*base};
    size[0].width=2400;size[0].height=1200;
    size[1].width=3000;size[1].height=1500;
    for(int i=0;i<2;i++){
        size[i].progress_start=35*i;size[i].progress_span=allow_large?35:99;
    }
    Nest *layout=malloc(sizeof(*layout));
    if(!layout)return "Out of memory calculating stock.";
    int limit=allow_large?2:1;
    const char *error=NULL;
    for(int i=0;i<limit;i++){
        int bad=-1;
        const char *e=pack(parts,count,&size[i],layout,&bad);
        if(base->progress)base->progress(allow_large?(i+1)*35:99);
        if(e){error=e;continue;}
        int candidate[2]={0};
        candidate[i]=layout->sheets;
        consider_purchase(counts,candidate);
    }
    free(layout);
    if(allow_large && purchase_cost(counts)>25){
        Orientations *angles=calloc((size_t)count,sizeof(*angles));
        if(angles){
            int large_only[MAX_PARTS]={0};
            for(int i=0;i<count;i++){
                options(&parts[i],&angles[i],base->rotate);
                large_only[i]=1;
                for(int a=0;a<angles[i].n;a++){
                    Rect b=angles[i].option[a].b;
                    if(b.w+2*base->margin<=2400+EPS && b.h+2*base->margin<=1200+EPS){
                        large_only[i]=0;break;
                    }
                }
            }
            int max_large=purchase_cost(counts)/25;
            int stride=max_large>32?(max_large+31)/32:1;
            for(int big=1;big<=max_large;big+=stride){
                for(int run=0;run<12;run++)
                    mixed_purchase(parts,count,size,angles,large_only,big,run,
                                   run<3?0:2654435761u*(unsigned)run,counts);
                if(base->progress)base->progress(70+29*big/max_large);
            }
            free(angles);
        }
    }
    return counts[0] || counts[1]?NULL:error;
}
