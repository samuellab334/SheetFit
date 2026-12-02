#include "sim_render.h"
#include <math.h>
#include <stdlib.h>

typedef struct {double x,y,z;} Vertex;
typedef struct {SimImage *image;SimProjection view;} Scene;
#define COLOR(r,g,b) ((uint32_t)((r)<<16|(g)<<8|(b)))
#define V(x,y,z) ((Vertex){x,y,z})

static double min(double a,double b){return a<b?a:b;}
static double max(double a,double b){return a>b?a:b;}
static Vertex project(SimProjection v,Vertex p){
    double y=v.s*p.x+v.c*p.y;
    return V(v.x+v.scale*(v.c*p.x-v.s*p.y), v.y-v.scale*(v.tilt*y+v.lift*p.z),
             v.tilt*p.z-v.lift*y);
}
static Vertex sub(Vertex a,Vertex b){return V(a.x-b.x,a.y-b.y,a.z-b.z);}
static Vertex normal(Vertex a,Vertex b,Vertex c){
    Vertex u=sub(b,a),v=sub(c,a);
    return V(u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x);
}
static uint32_t shaded(uint32_t rgb,Vertex n){
    double length=sqrt(n.x*n.x+n.y*n.y+n.z*n.z);
    if(length<1e-12)return rgb;
    double lit=.66+.34*max(0,(-.29*n.x-.39*n.y+.875*n.z)/length);
    unsigned r=(unsigned)((rgb>>16)*lit),g=(unsigned)(((rgb>>8)&255)*lit),b=(unsigned)((rgb&255)*lit);
    return COLOR(r,g,b);
}
static void draw_triangle(Scene *s,Vertex a,Vertex b,Vertex c,uint32_t rgb){
    SimImage *im=s->image;
    a=project(s->view,a);b=project(s->view,b);c=project(s->view,c);
    if(a.y>b.y){Vertex t=a;a=b;b=t;}
    if(b.y>c.y){Vertex t=b;b=c;c=t;}
    if(a.y>b.y){Vertex t=a;a=b;b=t;}
    double det=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
    if(fabs(det)<1e-8 || c.y<.5 || a.y>im->height-.5 ||
       max(a.x,max(b.x,c.x))<.5 || min(a.x,min(b.x,c.x))>im->width-.5)return;

    double dzdx=((b.z-a.z)*(c.y-a.y)-(c.z-a.z)*(b.y-a.y))/det;
    double dzdy=((b.x-a.x)*(c.z-a.z)-(c.x-a.x)*(b.z-a.z))/det;
    double long_slope=(c.x-a.x)/(c.y-a.y);
    for(int half=0;half<2;half++){
        Vertex start=half?b:a,end=half?c:b;
        if(end.y-start.y<1e-10)continue;
        int y0=(int)max(0,ceil(start.y-.5)),y1=(int)min(im->height-1,ceil(end.y-.5)-1);
        double short_slope=(end.x-start.x)/(end.y-start.y);
        double xl=a.x+(y0+.5-a.y)*long_slope,xs=start.x+(y0+.5-start.y)*short_slope;
        for(int y=y0;y<=y1;y++){
            double left=min(xl,xs),right=max(xl,xs);
            if(right>=.5 && left<=im->width-.5){
                int x0=(int)max(0,ceil(left-.50000001)),x1=(int)min(im->width-1,ceil(right-.49999999)-1);
                float *depth=im->depth+(size_t)y*im->width;
                uint32_t *pixels=im->pixels+(size_t)y*im->width;
                double z=a.z+(x0+.5-a.x)*dzdx+(y+.5-a.y)*dzdy;
                for(int x=x0;x<=x1;x++){
                    if(z>=depth[x]){depth[x]=(float)z;pixels[x]=rgb;}
                    z+=dzdx;
                }
            }
            xl+=long_slope;xs+=short_slope;
        }
    }
}
static void triangle(Scene *s,Vertex a,Vertex b,Vertex c,uint32_t rgb){
    draw_triangle(s,a,b,c,shaded(rgb,normal(a,b,c)));
}
static void quad(Scene *s,Vertex a,Vertex b,Vertex c,Vertex d,uint32_t rgb){
    triangle(s,a,b,c,rgb);triangle(s,a,c,d,rgb);
}
static void plane(Scene *s,double x,double y,double X,double Y,double z,uint32_t color){
    quad(s,V(x,y,z),V(X,y,z),V(X,Y,z),V(x,Y,z),color);
}
static void sides(Scene *s,Rect r,double low,double high,uint32_t rgb){
    double x=r.x,y=r.y,X=x+r.w,Y=y+r.h;
    quad(s,V(x,y,low),V(X,y,low),V(X,y,high),V(x,y,high),rgb);
    quad(s,V(X,y,low),V(X,Y,low),V(X,Y,high),V(X,y,high),rgb);
    quad(s,V(X,Y,low),V(x,Y,low),V(x,Y,high),V(X,Y,high),rgb);
    quad(s,V(x,Y,low),V(x,y,low),V(x,y,high),V(x,Y,high),rgb);
}
static uint32_t surface_color(double depth,double stock){
    unsigned dark=(unsigned)min(78,max(0,-depth*78/stock));
    return COLOR(194-dark,211-dark,222-dark);
}
static double z_at(const CamSim *s,int x,int y){
    return -s->stock*s->surface[(size_t)y*s->cols+x]/255.0;
}
static void stock(Scene *scene,const CamSim *s){
    const uint32_t top=COLOR(194,211,222);
    sides(scene,(Rect){0,0,s->width,s->height},-s->stock,0,COLOR(127,151,166));
    if(!s->dirty_min || s->first_dirty>s->last_dirty){
        plane(scene,0,0,s->width,s->height,0,top);return;
    }
    int last_x=s->cols-1,last_y=s->rows-1;
    while(last_x>0 && (last_x+.5)*s->pitch>s->width)last_x--;
    while(last_y>0 && (last_y+.5)*s->pitch>s->height)last_y--;
    if(last_x<1 || last_y<1){plane(scene,0,0,s->width,s->height,0,top);return;}
    double p=s->pitch;
    int start=s->first_dirty>0?s->first_dirty-1:0;
    int end=s->last_dirty<last_y?s->last_dirty:last_y-1;
    plane(scene,0,0,s->width,(start+.5)*p,0,top);
    plane(scene,0,(end+1.5)*p,s->width,s->height,0,top);
    for(int y=start;y<=end;y++){
        int lo=(int)min(s->dirty_min[y],s->dirty_min[y+1]);
        int hi=(int)max(s->dirty_max[y],s->dirty_max[y+1]);
        double a=(y+.5)*p,b=a+p;
        if(lo>hi){plane(scene,0,a,s->width,b,0,top);continue;}
        lo=(int)max(0,lo-1);hi=(int)min(last_x-1,hi);
        plane(scene,0,a,(lo+.5)*p,b,0,top);
        plane(scene,(hi+1.5)*p,a,s->width,b,0,top);
        for(int x=lo;x<=hi;){
            double za=z_at(s,x,y),zb=z_at(s,x+1,y),zc=z_at(s,x+1,y+1),zd=z_at(s,x,y+1);
            double x0=(x+.5)*p,x1=x0+p;
            if(za==zb && za==zc && za==zd){
                int stop=x+1;
                while(stop<=hi && z_at(s,stop+1,y)==za && z_at(s,stop+1,y+1)==za)stop++;
                plane(scene,x0,a,(stop+.5)*p,b,za,za<=-s->stock?COLOR(43,55,69):surface_color(za,s->stock));
                x=stop;continue;
            }
            /* Interpolated triangles give continuous kerf walls and retain the actual depth. */
            Vertex A=V(x0,a,za),B=V(x1,a,zb),C=V(x1,b,zc),D=V(x0,b,zd);
            Vertex mid=V((x0+x1)*.5,(a+b)*.5,(za+zb+zc+zd)*.25);
            uint32_t color=surface_color(mid.z,s->stock);
            triangle(scene,A,B,mid,color);triangle(scene,B,C,mid,color);
            triangle(scene,C,D,mid,color);triangle(scene,D,A,mid,color);
            x++;
        }
    }
}
static void cutter(Scene *scene,const CamSim *s){
    CamMove m=s->current;
    double head=m.z+s->tool_length;
    uint32_t metal=s->collision?COLOR(255,85,83):COLOR(100,222,245);
    Vertex a=V(m.x+s->radius,m.y,m.z);
    for(int i=1;i<=32;i++){
        double t=i*6.283185307179586/32;
        Vertex b=V(m.x+s->radius*cos(t),m.y+s->radius*sin(t),m.z);
        Vertex A=V(a.x,a.y,head),B=V(b.x,b.y,head);
        quad(scene,a,b,B,A,metal);
        triangle(scene,V(m.x,m.y,head),A,B,metal);
        a=b;
    }
}
void sim_image_free(SimImage *im){free(im->pixels);free(im->depth);*im=(SimImage){0};}
int sim_render(SimImage *im,int width,int height,SimProjection view,const CamSim *s){
    if(width<1||height<1||width>12000||height>12000)return 0;
    size_t size=(size_t)width*height;
    if(size>im->capacity){
        sim_image_free(im);
        im->pixels=malloc(size*sizeof(*im->pixels));im->depth=malloc(size*sizeof(*im->depth));
        if(!im->pixels||!im->depth){sim_image_free(im);return 0;}
        im->capacity=size;
    }
    im->width=width;im->height=height;
    for(size_t i=0;i<size;i++){im->pixels[i]=COLOR(24,33,45);im->depth[i]=-1e20f;}
    Scene scene={im,view};
    stock(&scene,s);
    for(int i=0;i<s->clamp_count;i++){
        SimClamp c=s->clamps[i];
        uint32_t rgb=s->collision==i+1?COLOR(251,74,78):COLOR(247,176,64);
        Rect r=c.base;
        sides(&scene,r,0,c.height,rgb);
        plane(&scene,r.x,r.y,r.x+r.w,r.y+r.h,c.height,rgb);
    }
    cutter(&scene,s);
    return 1;
}
