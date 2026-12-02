#include "sim.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define RAPID_PREVIEW 4000
#define MAX_PREVIEW_MOVES 5000000

static double min(double a,double b){return a<b?a:b;}
static double max(double a,double b){return a>b?a:b;}
static double clamp(double v,double lo,double hi){return min(hi,max(lo,v));}
static double square(double v){return v*v;}
static double duration(CamMove a,CamMove b){
    double d=sqrt(square(b.x-a.x)+square(b.y-a.y)+square(b.z-a.z));
    return 60*d/(b.rapid?RAPID_PREVIEW:b.feed);
}
static CamMove at(CamMove a,CamMove b,double t){
    b.x=a.x+(b.x-a.x)*t;b.y=a.y+(b.y-a.y)*t;b.z=a.z+(b.z-a.z)*t;
    return b;
}
static int record(const CamMove *m,void *context){
    CamSim *s=context;
    if(s->count==MAX_PREVIEW_MOVES)return 0;
    if(s->count==s->capacity){
        int n=s->capacity?2*s->capacity:1024;
        CamMove *moves=realloc(s->moves,(size_t)n*sizeof(*moves));
        if(!moves)return 0;
        s->moves=moves;s->capacity=n;
    }
    if(s->count)s->duration+=duration(s->moves[s->count-1],*m);
    s->moves[s->count++]=*m;
    return 1;
}
void sim_free(CamSim *s){free(s->moves);free(s->removed);free(s->surface);free(s->dirty_min);free(s->dirty_max);*s=(CamSim){0};}
void sim_reset(CamSim *s){
    if(!s->count)return;
    memset(s->removed,0,(size_t)s->rows*s->cols);
    if(s->surface)memset(s->surface,0,(size_t)s->rows*s->cols);
    s->first_dirty=s->rows;s->last_dirty=-1;
    if(s->dirty_min)for(int y=0;y<s->rows;y++){s->dirty_min[y]=s->cols;s->dirty_max[y]=-1;}
    s->current=s->moves[0];s->next=1;s->fraction=s->elapsed=0;s->collision=0;
}
int sim_build(CamSim *s,const CamPlan *plan,const CamSettings *cam,double width,double height){
    sim_free(s);
    if(!isfinite(width)||!isfinite(height)||width<=0||height<=0||
       !isfinite(cam->diameter)||cam->diameter<=0||!isfinite(cam->stock)||cam->stock<=0)return 0;
    s->width=width;s->height=height;s->stock=cam->stock;s->radius=cam->diameter*.5;
    s->tool_length=25;
    s->pitch=max(max(.06,cam->diameter/48),max(width/6000,height/4200));
    s->cols=(int)(width/s->pitch)+1;s->rows=(int)(height/s->pitch)+1;
    s->removed=calloc((size_t)s->cols*s->rows,1);
    s->surface=calloc((size_t)s->cols*s->rows,1);
    s->dirty_min=malloc((size_t)s->rows*sizeof(*s->dirty_min));
    s->dirty_max=malloc((size_t)s->rows*sizeof(*s->dirty_max));
    if(!s->removed || !s->surface || !s->dirty_min || !s->dirty_max || !cam_trace(plan,cam,record,s) || s->count<2){sim_free(s);return 0;}
    sim_reset(s);
    return 1;
}
int sim_add_clamp(CamSim *s,Rect b,double height){
    if(!s->count || s->clamp_count==SIM_MAX_CLAMPS || !isfinite(b.x)||!isfinite(b.y)||
       !isfinite(b.w)||!isfinite(b.h)||!isfinite(height)||b.w<1||b.h<1||height<1||height>250)return 0;
    s->clamps[s->clamp_count++]=(SimClamp){b,height};
    sim_reset(s);
    return 1;
}
/* Clip a segment parameter to a slab. */
static int clip(double a,double b,double lo,double hi,double *from,double *to){
    double d=b-a;
    if(fabs(d)<1e-12)return a>=lo && a<=hi;
    double t=(lo-a)/d,u=(hi-a)/d;
    *from=max(*from,min(t,u));*to=min(*to,max(t,u));
    return *from<=*to;
}
static double point_distance(double x,double y,Rect b){
    return square(x-clamp(x,b.x,b.x+b.w))+square(y-clamp(y,b.y,b.y+b.h));
}
static int collides(const CamSim *s,const CamMove a,const CamMove b,SimClamp c){
    double t=0,u=1;
    if(!clip(a.z,b.z,-s->tool_length,c.height,&t,&u))return 0;
    CamMove p=at(a,b,t),q=at(a,b,u);
    double r=s->radius,rr=r*r;
    Rect box=c.base;
    if(max(p.x,q.x)<box.x-r || min(p.x,q.x)>box.x+box.w+r ||
       max(p.y,q.y)<box.y-r || min(p.y,q.y)>box.y+box.h+r)return 0;
    if(point_distance(p.x,p.y,box)<=rr || point_distance(q.x,q.y,box)<=rr)return 1;
    t=0;u=1;
    if(clip(p.x,q.x,box.x,box.x+box.w,&t,&u) && clip(p.y,q.y,box.y,box.y+box.h,&t,&u))
        return 1;
    double dx=q.x-p.x,dy=q.y-p.y,d=dx*dx+dy*dy;
    if(d<1e-12)return 0;
    for(int j=0;j<4;j++){
        double x=box.x+(j&1?box.w:0)-p.x,y=box.y+(j&2?box.h:0)-p.y;
        double v=clamp((x*dx+y*dy)/d,0,1);
        if(square(x-dx*v)+square(y-dy*v)<=rr)return 1;
    }
    return 0;
}
const char *sim_check_job(const CamSim *s){
    if(s->count<2 || !s->moves || !s->moves[0].rapid || s->moves[0].z<=0)
        return "The generated job must start at clearance.";
    int cutting=0;
    for(int i=0;i<s->count;i++){
        CamMove move=s->moves[i];
        if(!isfinite(move.x) || !isfinite(move.y) || !isfinite(move.z))
            return "The generated job contains an invalid coordinate.";
        if(move.rapid){
            if(move.z<0 || (i && s->moves[i-1].z<0 &&
               (move.x!=s->moves[i-1].x || move.y!=s->moves[i-1].y)))
                return "The generated job contains a rapid move below stock top.";
        }else{
            if(move.feed<=0)return "The generated job contains an invalid feed.";
            cutting|=move.z<0;
        }
        for(int j=0;j<s->clamp_count;j++)
            if(collides(s,s->moves[i?i-1:0],move,s->clamps[j]))
                return "The generated job hits a modeled clamp. Change the setup before sending.";
    }
    return cutting?NULL:"The generated job contains no cutting moves below stock top.";
}
static void remove_stock(CamSim *s,CamMove a,CamMove b){
    if(b.rapid || (a.z>=0 && b.z>=0))return;
    double r=s->radius,p=s->pitch,dx=b.x-a.x,dy=b.y-a.y,d=dx*dx+dy*dy;
    double feather=s->surface?p*.65:0,reach=r+feather;
    int x0=(int)max(0,(int)((min(a.x,b.x)-reach)/p));
    int x1=(int)min(s->cols-1,(int)((max(a.x,b.x)+reach)/p));
    int y0=(int)max(0,(int)((min(a.y,b.y)-reach)/p));
    int y1=(int)min(s->rows-1,(int)((max(a.y,b.y)+reach)/p));
    for(int y=y0;y<=y1;y++){
        double yy=(y+.5)*p-a.y;
        if((y+.5)*p>s->height)break;
        int first=x0,last=x1;
        if(fabs(dy)>1e-12){
            double t0=clamp((yy-reach)/dy,0,1),t1=clamp((yy+reach)/dy,0,1);
            double u=a.x+t0*dx,v=a.x+t1*dx;
            first=(int)max(x0,((min(u,v)-reach)/p)-1);
            last=(int)min(x1,(max(u,v)+reach)/p);
        }
        for(int x=first;x<=last;x++){
            if((x+.5)*p>s->width)break;
            double xx=(x+.5)*p-a.x;
            double middle=d>1e-12?(xx*dx+yy*dy)/d:0;
            double nearest=clamp(middle,0,1);
            double dd=square(xx-dx*nearest)+square(yy-dy*nearest);
            if(dd>reach*reach)continue;
            size_t index=(size_t)y*s->cols+x;
            unsigned removed=0;
            if(dd<=r*r){
                double t=0,u=1;
                if(d>1e-12){
                    double perpendicular=square(xx-dx*middle)+square(yy-dy*middle);
                    double half=sqrt(max(0,r*r-perpendicular)/d);
                    t=clamp(middle-half,0,1);u=clamp(middle+half,0,1);
                }
                double cut=-min(a.z+(b.z-a.z)*t,a.z+(b.z-a.z)*u);
                removed=cut>=s->stock?255:(unsigned)max(0,cut*254/s->stock);
                if(removed>s->removed[index])s->removed[index]=(uint8_t)removed;
            }
            if(!s->surface)continue;
            unsigned display=removed;
            if(dd>square(r-feather)){
                /* Render partial coverage at the swept cutter edge. The stock
                   samples used by playback keep their exact radius and depth. */
                double coverage=clamp((reach-sqrt(dd))/(2*feather),0,1);
                double depth=removed?removed:clamp(-(a.z+(b.z-a.z)*nearest)*255/s->stock,0,255);
                display=(unsigned)(depth*coverage+.5);
            }
            if(display>s->surface[index]){
                s->surface[index]=(uint8_t)display;
                if(x<s->dirty_min[y])s->dirty_min[y]=x;
                if(x>s->dirty_max[y])s->dirty_max[y]=x;
                if(y<s->first_dirty)s->first_dirty=y;
                if(y>s->last_dirty)s->last_dirty=y;
            }
        }
    }
}
int sim_detail_region(CamSim *detail,const CamSim *source,Rect region,double pitch){
    *detail=(CamSim){.width=region.w,.height=region.h,.pitch=pitch,
                     .stock=source->stock,.radius=source->radius};
    if(region.w<=0 || region.h<=0 || region.w/pitch>2300 || region.h/pitch>2300)return 0;
    detail->cols=(int)(region.w/pitch)+1;
    detail->rows=(int)(region.h/pitch)+1;
    size_t cells=(size_t)detail->cols*detail->rows;
    detail->removed=calloc(cells,1);
    detail->surface=calloc(cells,1);
    detail->dirty_min=malloc((size_t)detail->rows*sizeof(*detail->dirty_min));
    detail->dirty_max=malloc((size_t)detail->rows*sizeof(*detail->dirty_max));
    if(!detail->removed || !detail->surface || !detail->dirty_min || !detail->dirty_max){
        sim_free(detail);return 0;
    }
    detail->first_dirty=detail->rows;detail->last_dirty=-1;
    for(int y=0;y<detail->rows;y++){detail->dirty_min[y]=detail->cols;detail->dirty_max[y]=-1;}
    double margin=detail->radius+pitch;
    int end=source->next<source->count?source->next:source->count-1;
    for(int i=1;i<=end;i++){
        CamMove a=source->moves[i-1],b=i==source->next?source->current:source->moves[i];
        if(b.rapid || (a.z>=0 && b.z>=0))continue;
        if(max(a.x,b.x)<region.x-margin || min(a.x,b.x)>region.x+region.w+margin ||
           max(a.y,b.y)<region.y-margin || min(a.y,b.y)>region.y+region.h+margin)continue;
        a.x-=region.x;a.y-=region.y;b.x-=region.x;b.y-=region.y;
        remove_stock(detail,a,b);
    }
    return 1;
}

int sim_advance(CamSim *s,double seconds){
    if(s->collision)return -1;
    while(seconds>0 && s->next<s->count){
        CamMove start=s->moves[s->next-1],end=s->moves[s->next];
        double time=duration(start,end),left=time*(1-s->fraction),step=min(seconds,left);
        double target=time>1e-10?min(1,s->fraction+step/time):1;
        if(1-target<1e-9)target=1;
        CamMove p=at(start,end,s->fraction),q=at(start,end,target);
        double first=target,safe=target;
        int hit=0;
        for(int i=0;i<s->clamp_count;i++){
            if(!collides(s,p,at(start,end,first),s->clamps[i]))continue;
            double lo=s->fraction,hi=first;
            for(int k=0;k<22;k++){
                double middle=(lo+hi)*.5;
                if(collides(s,p,at(start,end,middle),s->clamps[i]))hi=middle;
                else lo=middle;
            }
            first=hi;safe=lo;hit=i+1;
        }
        if(hit){
            s->current=at(start,end,first);
            remove_stock(s,p,at(start,end,safe));
            s->collision=hit;
            s->elapsed+=time*(first-s->fraction);
            return -1;
        }
        remove_stock(s,p,q);
        s->current=q;s->elapsed+=step;seconds-=step;
        s->fraction=target;
        if(target==1){s->next++;s->fraction=0;}
    }
    return s->next<s->count;
}
