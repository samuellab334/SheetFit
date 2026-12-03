#include "cam.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979323846
#define JOIN 0.015
#define PAD 0.025
#define TAB_WIDTH 4.0
#define TAB_HEIGHT 1.5
#define CLEARANCE 15.0
#define LOOP_LIMIT 3000
#define POINT_LIMIT 6000

static Point sub(Point a,Point b){return (Point){a.x-b.x,a.y-b.y};}
static Point sum(Point a,Point b){return (Point){a.x+b.x,a.y+b.y};}
static Point scale_point(Point a,double t){return (Point){a.x*t,a.y*t};}
static double dot(Point a,Point b){return a.x*b.x+a.y*b.y;}
static double cross(Point a,Point b){return a.x*b.y-a.y*b.x;}
static double magnitude(Point a){return sqrt(dot(a,a));}
static double distance(Point a,Point b){return magnitude(sub(a,b));}
static double lesser(double a,double b){return a<b?a:b;}
static double greater(double a,double b){return a>b?a:b;}
static Point along(Point a,Point b,double t){return sum(a,scale_point(sub(b,a),t));}
static int etch_layer(const char *s){
    for(;*s;s++)
        if((s[0]=='E'||s[0]=='e')&&(s[1]=='T'||s[1]=='t')&&
           (s[2]=='C'||s[2]=='c')&&(s[3]=='H'||s[3]=='h'))return 1;
    return 0;
}
static Point endpoint(const Entity *e,double t){
    if(e->type=='L')return t==0?e->a:e->b;
    double a=(e->start+arc_sweep(e)*t)*PI/180;
    return (Point){e->a.x+e->radius*cos(a),e->a.y+e->radius*sin(a)};
}
static int push(Point *points,int *n,Point p){
    if(*n && distance(points[*n-1],p)<0.00001)return 1;
    if(*n==POINT_LIMIT)return 0;
    points[(*n)++]=p;
    return 1;
}
static int sample_entity(Point *points,int *n,const Entity *e,int reverse){
    if(e->type=='L')return push(points,n,endpoint(e,reverse?0:1));
    double sweep=arc_sweep(e),rad=sweep*PI/180;
    /* Bound chord deviation to 0.01 mm and keep short-radius curves smooth. */
    double estimate=rad*sqrt(e->radius/.08);
    if(!isfinite(estimate) || estimate>POINT_LIMIT)return 0;
    int pieces=(int)estimate+1,angle_pieces=(int)(sweep/8)+1;
    if(pieces<angle_pieces)pieces=angle_pieces;
    for(int i=1;i<=pieces;i++){
        double t=(double)i/pieces;
        if(!push(points,n,endpoint(e,reverse?1-t:t)))return 0;
    }
    return 1;
}
static int add_loop(CamPlan *plan,Point *points,int n,const Part *part,const Placement *placed,int index,double diameter){
    if(plan->count==LOOP_LIMIT || plan->point_count+n>50000)return 0;
    if(plan->count==plan->capacity){
        int size=plan->capacity?plan->capacity*2:16;
        CamLoop *loops=realloc(plan->loops,(size_t)size*sizeof(*loops));
        if(!loops)return 0;
        plan->loops=loops;plan->capacity=size;
    }
    Point *drawing=malloc((size_t)n*sizeof(*drawing)),*cut=malloc((size_t)n*sizeof(*cut));
    if(!drawing || !cut){free(drawing);free(cut);return 0;}
    Rect b={0,0,0,0};
    Point low=points[0],high=points[0];
    for(int i=0;i<n;i++){
        low.x=lesser(low.x,points[i].x);low.y=lesser(low.y,points[i].y);
        high.x=greater(high.x,points[i].x);high.y=greater(high.y,points[i].y);
        Point p=transform(points[i],part,placed);
        drawing[i]=p;
        if(i==0)b=(Rect){p.x,p.y,p.x,p.y};
        else {b.x=lesser(b.x,p.x);b.y=lesser(b.y,p.y);b.w=greater(b.w,p.x);b.h=greater(b.h,p.y);}
    }
    plan->loops[plan->count++]=(CamLoop){.drawing=drawing,.cut=cut,.count=n,.placement=index,.bounds=b,
        .width=diameter>0?diameter:high.x-low.x,.height=diameter>0?diameter:high.y-low.y};
    plan->point_count+=n;
    return 1;
}
static const char *collect(CamPlan *plan,const Part *part,const Placement *placed,int index){
    if(part->count>4000)return "A part has too many segments for the CAM preview.";
    char *used=calloc((size_t)part->count,1);
    Point *points=malloc(POINT_LIMIT*sizeof(*points));
    const char *error=NULL;
    if(!used || !points){error="Out of memory preparing CAM.";goto finish;}
    for(int i=0;i<part->count;i++){
        const Entity *e=&part->e[i];
        if(etch_layer(e->layer)){used[i]=1;plan->ignored_etch++;}
    }
    for(int start=0;start<part->count;start++){
        if(used[start])continue;
        const Entity *e=&part->e[start];
        int n=0;
        Point first=endpoint(e,0);
        push(points,&n,first);
        if(!sample_entity(points,&n,e,0)){error="A curve is too detailed for CAM.";goto finish;}
        used[start]=1;
        while(e->type!='C' && distance(points[n-1],first)>JOIN){
            int match=-1,reverse=0;
            for(int j=0;j<part->count;j++){
                if(used[j] || part->e[j].type=='C')continue;
                int from=distance(points[n-1],endpoint(&part->e[j],0))<=JOIN;
                int to=distance(points[n-1],endpoint(&part->e[j],1))<=JOIN;
                if(!from && !to)continue;
                if(match>=0 || (from && to)){error="Cut edges branch or overlap.";goto finish;}
                match=j;reverse=to;
            }
            if(match<0){error="A cut outline is open. Close the DXF edges before generating NC.";goto finish;}
            used[match]=1;
            if(!sample_entity(points,&n,&part->e[match],reverse)){error="A curve is too detailed for CAM.";goto finish;}
        }
        if(n<4){error="A cut outline is too small or degenerate.";goto finish;}
        if(!add_loop(plan,points,n-1,part,placed,index,e->type=='C'?2*e->radius:0)){error="Could not store the CAM outline.";goto finish;}
    }
finish:
    free(used);free(points);return error;
}
static double point_to_segment(Point p,Point a,Point b){
    Point v=sub(b,a);
    double dd=dot(v,v);
    double t=dd>0?dot(sub(p,a),v)/dd:0;
    return distance(p,along(a,b,greater(0,lesser(1,t))));
}
static double segment_distance(Point a,Point b,Point c,Point d){
    Point ab=sub(b,a),cd=sub(d,c);
    double aa=cross(ab,sub(c,a)),bb=cross(ab,sub(d,a));
    double cc=cross(cd,sub(a,c)),dd=cross(cd,sub(b,c));
    if(((aa<0&&bb>0)||(aa>0&&bb<0))&&((cc<0&&dd>0)||(cc>0&&dd<0)))return 0;
    return lesser(lesser(point_to_segment(a,c,d),point_to_segment(b,c,d)),
                  lesser(point_to_segment(c,a,b),point_to_segment(d,a,b)));
}
static int boxes_close(Point a,Point b,Point c,Point d,double pad){
    return lesser(a.x,b.x)<=greater(c.x,d.x)+pad && lesser(c.x,d.x)<=greater(a.x,b.x)+pad &&
           lesser(a.y,b.y)<=greater(c.y,d.y)+pad && lesser(c.y,d.y)<=greater(a.y,b.y)+pad;
}
static int contains(const CamLoop *l,Point p){
    int inside=0;
    for(int i=0,j=l->count-1;i<l->count;j=i++){
        Point a=l->drawing[i],b=l->drawing[j];
        if((a.y>p.y)!=(b.y>p.y) && p.x<(b.x-a.x)*(p.y-a.y)/(b.y-a.y)+a.x)inside=!inside;
    }
    return inside;
}
static int simple(const Point *p,int n){
    for(int i=0;i<n;i++)
        for(int j=i+2;j<n;j++){
            if(i==0 && j==n-1)continue;
            Point a=p[i],b=p[(i+1)%n],c=p[j],d=p[(j+1)%n];
            if(boxes_close(a,b,c,d,0.001) && segment_distance(a,b,c,d)<0.001)return 0;
        }
    return 1;
}
static int offset_loop(CamLoop *l,double gap){
    int n=l->count;
    double area=0;
    for(int i=0;i<n;i++)area+=cross(l->drawing[i],l->drawing[(i+1)%n]);
    if(fabs(area)<JOIN)return 0;
    if((area>0)!=l->inside){
        for(int i=1,j=n-1;i<j;i++,j--){
            Point p=l->drawing[i];l->drawing[i]=l->drawing[j];l->drawing[j]=p;
        }
        area=-area;
    }
    /* Offset into waste. Through holes use the opposite side to outlines. */
    double sign=(area>0?1:-1)*(l->inside?-gap:gap);
    for(int i=0;i<n;i++){
        Point a=l->drawing[i];
        Point u=sub(a,l->drawing[(i+n-1)%n]),v=sub(l->drawing[(i+1)%n],a);
        double du=magnitude(u),dv=magnitude(v);
        if(du<0.001 || dv<0.001)return 0;
        u=scale_point(u,1/du);v=scale_point(v,1/dv);
        double d=1+dot(u,v);
        if(d<.125)return 0;
        Point q=sum(a,(Point){sign*(u.y+v.y)/d,-sign*(u.x+v.x)/d});
        l->cut[i]=q;
    }
    double cut_area=0;
    for(int i=0;i<n;i++){
        Point edge=sub(l->cut[(i+1)%n],l->cut[i]);
        if(dot(edge,sub(l->drawing[(i+1)%n],l->drawing[i]))<=0)return 0;
        l->perimeter+=magnitude(edge);
        cut_area+=cross(l->cut[i],l->cut[(i+1)%n]);
    }
    if(area*cut_area<=0 || l->perimeter<2 || !simple(l->cut,n))return 0;
    return contains(l,l->cut[0])==l->inside;
}
int cam_tab_count(const CamLoop *l){return !l->tab_span?0:l->perimeter<8*(l->tab_span/2+4)?2:4;}
double cam_tab_center(const CamLoop *l,int i){
    return l->perimeter*(i+.5)/cam_tab_count(l);
}
void cam_free(CamPlan *plan){
    for(int i=0;i<plan->count;i++){free(plan->loops[i].drawing);free(plan->loops[i].cut);free(plan->loops[i].clearing);}
    free(plan->loops);*plan=(CamPlan){0};
}
/* Convex pockets can link adjacent clearing passes inside the offset wall. */
static const char *pocket_path(CamLoop *l,double diameter){
    Point low=l->cut[0],high=low;
    for(int i=0;i<l->count;i++){
        Point a=l->cut[i],b=l->cut[(i+1)%l->count],c=l->cut[(i+2)%l->count];
        Point u=sub(b,a),v=sub(c,b);
        if(cross(u,v)<-1e-8*magnitude(u)*magnitude(v))
            return "A small non-convex hole needs a pocket path this build cannot generate.";
        low.x=lesser(low.x,a.x);low.y=lesser(low.y,a.y);
        high.x=greater(high.x,a.x);high.y=greater(high.y,a.y);
    }
    int swap=high.x-low.x<high.y-low.y;
    double start=swap?low.x:low.y,span=swap?high.x-low.x:high.y-low.y;
    int rows=(int)(span/(diameter/3))+1;
    l->clearing=malloc((size_t)rows*2*sizeof(*l->clearing));
    if(!l->clearing)return "Out of memory preparing a pocket.";
    for(int row=0;row<rows;row++){
        double y=start+(row+.5)*span/rows,x0=1e30,x1=-1e30;
        for(int i=0,j=l->count-1;i<l->count;j=i++){
            Point a=l->cut[j],b=l->cut[i];
            if(swap){a=(Point){a.y,a.x};b=(Point){b.y,b.x};}
            if((a.y>y)==(b.y>y))continue;
            double x=a.x+(b.x-a.x)*(y-a.y)/(b.y-a.y);
            x0=lesser(x0,x);x1=greater(x1,x);
        }
        if(x0>x1)return "Could not fill the small pocket.";
        Point a=swap?(Point){y,x0}:(Point){x0,y};
        Point b=swap?(Point){y,x1}:(Point){x1,y};
        l->clearing[l->clearing_count++]=row%2?b:a;
        l->clearing[l->clearing_count++]=row%2?a:b;
    }
    return NULL;
}
CamPreset cam_preset(CamMaterial material){
    if(material==CAM_FORM_PLY)return (CamPreset){16000,2500,500,1100,17,4};
    return (CamPreset){12000,800,150,350,10,1.5};
}
const char *cam_plan(const Part *parts,const Nest *nest,int sheet,const Settings *s,
                     const CamSettings *cam,CamPlan *plan){
    cam_free(plan);
    const char *err=NULL;
    if(!isfinite(cam->stock)||!isfinite(cam->diameter)||!isfinite(cam->stepdown)||!isfinite(cam->breakthrough)||
       cam->stock<=TAB_HEIGHT||cam->stock>30||cam->diameter<2||cam->diameter>12||
       cam->stepdown<.25||cam->stepdown>cam_preset(cam->material).stepdown||cam->breakthrough<0||cam->breakthrough>2){
        return "CAM settings are outside the supported range.";
    }
    for(int i=0;i<nest->count;i++){
        const Placement *p=&nest->placed[i];
        if(p->sheet!=sheet)continue;
        int previous=plan->count;
        err=collect(plan,&parts[p->part],p,i);
        if(err)goto fail;
        if(previous==plan->count){err="A nested part has no closed cutting outline.";goto fail;}
    }
    if(!plan->count)return "No cutting outlines on this sheet.";
    double radius=cam->diameter/2;
    for(int i=0;i<plan->count;i++){
        CamLoop *l=&plan->loops[i];
        if(!simple(l->drawing,l->count)){err="A DXF outline crosses or touches itself.";goto fail;}
        int depth=0;
        for(int j=0;j<plan->count;j++){
            if(i==j || plan->loops[j].placement!=l->placement)continue;
            if(contains(&plan->loops[j],l->drawing[0]))depth++;
        }
        if(depth>1){err="Nested islands require pocket machining.";goto fail;}
        l->inside=depth;
        int pocket=l->inside && l->width<50 && l->height<50;
        l->tab_span=pocket?0:TAB_WIDTH+cam->diameter;
        if(!offset_loop(l,radius+PAD) ||
           (pocket?l->perimeter<4:l->perimeter<32 || cam_tab_center(l,0)-l->tab_span/2<2)){
            err="A profile is too tight for the cutter or ramp, too short for tabs, or its offset crosses itself.";goto fail;
        }
        if(pocket){
            err=pocket_path(l,cam->diameter);
            if(err)goto fail;
        }
    }
    for(int i=0;i<plan->count;i++){
        CamLoop *l=&plan->loops[i];
        if(l->clearing_count)for(int j=0;j<plan->count;j++){
            CamLoop *o=&plan->loops[j];
            if(o->placement!=l->placement && !o->inside && contains(l,o->drawing[0])){
                err="A nested part occupies a hole that would be cleared as a pocket.";goto fail;
            }
        }
        for(int a=0;a<l->count;a++){
            Point u=l->cut[a],v=l->cut[(a+1)%l->count];
            if(u.x<radius+.005 || u.y<radius+.005 ||
               u.x>s->width-radius-.005 || u.y>s->height-radius-.005){
                err="The cutter would extend outside the sheet.";goto fail;
            }
            if(u.x<radius+s->margin || u.y<radius+s->margin ||
               u.x>s->width-radius-s->margin || u.y>s->height-radius-s->margin)
                plan->border_intrusion=1;
            for(int j=0;j<plan->count;j++){
                CamLoop *o=&plan->loops[j];
                if(!boxes_close(u,v,(Point){o->bounds.x,o->bounds.y},(Point){o->bounds.w,o->bounds.h},radius))continue;
                if(o->placement!=l->placement && !o->inside && contains(o,u)){
                    err="A toolpath enters another nested part.";goto fail;
                }
                for(int b=0;b<o->count;b++){
                    Point x=o->drawing[b],y=o->drawing[(b+1)%o->count];
                    if(boxes_close(u,v,x,y,radius) && segment_distance(u,v,x,y)<radius+.002){
                        err="The cutter would clip a nearby edge or inside corner.";goto fail;
                    }
                }
            }
        }
    }
    return NULL;
fail:
    cam_free(plan);return err;
}

typedef struct {
    FILE *file;
    CamMoveSink sink;
    void *context;
    CamMove state;
    int known_xy, known_z;
} CamWriter;

static double nc_round(double value){
    return (int)(value*1000+(value<0?-.5:.5))/1000.0;
}
static int command(CamWriter *out,const char *text){
    return !out->file || fputs(text,out->file)>=0;
}
static int move(CamWriter *out,Point *p,const double *z,int feed,int rapid){
    CamMove *s=&out->state;
    if(p){s->x=nc_round(p->x);s->y=nc_round(p->y);out->known_xy=1;}
    if(z){s->z=nc_round(*z);out->known_z=1;}
    s->feed=feed;s->rapid=rapid;
    if(out->file){
        FILE *f=out->file;
        int r;
        if(rapid && p)r=fprintf(f,"G00 X%.3f Y%.3f\r\n",s->x,s->y);
        else if(rapid)r=fprintf(f,"G00 Z%.3f\r\n",s->z);
        else if(p)r=fprintf(f,"G01 X%.3f Y%.3f Z%.3f F%d\r\n",s->x,s->y,s->z,feed);
        else r=fprintf(f,"G01 Z%.3f F%d\r\n",s->z,feed);
        if(r<0)return 0;
    }
    return !out->sink || !out->known_xy || !out->known_z || out->sink(s,out->context);
}
static int xy(CamWriter *out,Point p,double z,int feed){return move(out,&p,&z,feed,0);}
/* Follow the outline for a short distance at a shallow slope and return to
   its start before the profile pass. That stretch is clear of all tabs. */
static int ramp(CamWriter *out,const CamLoop *l,double from,double target,int feed){
    double length=lesser(32,l->clearing_count?l->perimeter*.45:cam_tab_center(l,0)-l->tab_span/2-.1);
    double z=from;
    int forward=1;
    while(z>target+.0004 || !forward){
        double at=0;
        for(int i=0;forward && i<l->count && at<length-.00001;i++){
            Point a=l->cut[i],b=l->cut[(i+1)%l->count];
            double span=distance(a,b),travel=lesser(span,length-at);
            z=greater(target,z-travel*.035);
            if(!xy(out,along(a,b,travel/span),z,feed))return 0;
            at+=travel;
        }
        if(forward){forward=0;continue;}
        int edge=0;
        while(edge<l->count-1 && at+distance(l->cut[edge],l->cut[edge+1])<length-.00001){
            at+=distance(l->cut[edge],l->cut[edge+1]);edge++;
        }
        double travel=length-at;
        for(int i=edge;i>=0;i--){
            z=greater(target,z-travel*.035);
            if(!xy(out,l->cut[i],z,feed))return 0;
            if(i)travel=distance(l->cut[i-1],l->cut[i]);
        }
        forward=1;
    }
    return 1;
}
/* Use the first pocket clearing lane for a contained zig-zag. Return to
   the start of that lane before running the full clearing pattern. */
static int pocket_entry(CamWriter *out,const CamLoop *l,double from,double target,CamPreset preset){
    if(lesser(l->width,l->height)<6)return move(out,NULL,&target,preset.plunge,0);
    Point a=l->clearing[0],b=l->clearing[1];
    double length=distance(a,b);
    if(length<.001)return 0;
    double z=from,drop=length*.035;
    do{
        z=greater(target,z-drop);
        if(!xy(out,b,z,preset.ramp))return 0;
        z=greater(target,z-drop);
        if(!xy(out,a,z,preset.ramp))return 0;
    }while(z>target+.0004);
    return 1;
}
static int profile(CamWriter *out,const CamLoop *l,double depth,double tab_z,CamPreset preset){
    for(int i=0;i<l->clearing_count;i++)if(!xy(out,l->clearing[i],depth,preset.cut))return 0;
    if(l->clearing_count && !xy(out,l->cut[0],depth,preset.cut))return 0;
    int tab=0,raised=0,tabs=depth<tab_z?cam_tab_count(l):0;
    double z=depth,at=0;
    for(int i=0;i<l->count;i++){
        Point a=l->cut[i],b=l->cut[(i+1)%l->count];
        double span=distance(a,b);
        while(tab<tabs){
            double t=cam_tab_center(l,tab)+(raised?l->tab_span/2:-l->tab_span/2);
            if(t>at+span)break;
            Point p=along(a,b,greater(0,(t-at)/span));
            if(!xy(out,p,z,preset.cut))return 0;
            z=raised?depth:tab_z;
            if(!move(out,NULL,&z,preset.plunge,0))return 0;
            if(raised)tab++;
            raised=!raised;
        }
        if(!xy(out,b,z,preset.cut))return 0;
        at+=span;
    }
    return 1;
}
static int generate(CamWriter *out,const CamPlan *plan,const CamSettings *cam){
    double clearance=CLEARANCE;
    CamPreset preset=cam_preset(cam->material);
    if(!plan->count || !command(out,"// SheetFit CAM preview - stock top Z0, mm\r\n"
                                    "G90\r\nG74\r\nG17\r\nG71\r\n") ||
       (out->file && fprintf(out->file,"G97 S%d\r\nG00 T1\r\n",preset.rpm)<0) ||
       !move(out,NULL,&clearance,0,1))return 0;
    double full=cam->stock+cam->breakthrough,tab_z=TAB_HEIGHT-cam->stock;
    int passes=(int)(full/cam->stepdown);
    if(passes*cam->stepdown<full-1e-8)passes++;
    for(int inside=1;inside>=0;inside--)
        for(int i=0;i<plan->count;i++){
            const CamLoop *l=&plan->loops[i];
            if(l->inside!=inside)continue;
            for(int p=1;p<=passes;p++){
                double from=.5-full*(p-1)/passes,depth=-full*p/passes;
                Point start=l->clearing_count?l->clearing[0]:l->cut[0];
                if(!move(out,&start,NULL,0,1) || !command(out,"M12\r\n") ||
                   !move(out,NULL,&from,preset.plunge,0))return 0;
                int entered=l->clearing_count?pocket_entry(out,l,from,depth,preset):
                    ramp(out,l,from,depth,preset.ramp);
                if(!entered || !profile(out,l,depth,tab_z,preset) ||
                   !move(out,NULL,&clearance,preset.cut,0) || !command(out,"M22\r\n"))return 0;
            }
        }
    return command(out,"M02\r\n");
}
int cam_write(FILE *f,const CamPlan *plan,const CamSettings *cam){
    CamWriter writer={.file=f};
    return f && generate(&writer,plan,cam) && !ferror(f);
}
int cam_trace(const CamPlan *plan,const CamSettings *cam,CamMoveSink sink,void *context){
    CamWriter writer={.sink=sink,.context=context};
    return sink && generate(&writer,plan,cam);
}
