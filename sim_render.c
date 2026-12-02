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
/* Draw a screen-space line with world-space depth, so stock can hide the tool tip. */
static void line(Scene *scene,Vertex a,Vertex b,double radius,uint32_t color){
    SimImage *im=scene->image;
    a=project(scene->view,a);b=project(scene->view,b);
    double dx=b.x-a.x,dy=b.y-a.y,length2=dx*dx+dy*dy;
    int x0=(int)max(0,floor(min(a.x,b.x)-radius)),x1=(int)min(im->width-1,ceil(max(a.x,b.x)+radius));
    int y0=(int)max(0,floor(min(a.y,b.y)-radius)),y1=(int)min(im->height-1,ceil(max(a.y,b.y)+radius));
    for(int y=y0;y<=y1;y++){
        int start=x0,end=x1;
        if(fabs(dy)>1e-9){
            double t0=min(1,max(0,(y+.5-radius-a.y)/dy));
            double t1=min(1,max(0,(y+.5+radius-a.y)/dy));
            double u=a.x+t0*dx,v=a.x+t1*dx;
            start=(int)max(x0,floor(min(u,v)-radius));
            end=(int)min(x1,ceil(max(u,v)+radius));
        }
        for(int x=start;x<=end;x++){
            double px=x+.5-a.x,py=y+.5-a.y;
            double t=length2>0?min(1,max(0,(px*dx+py*dy)/length2)):0;
            double u=px-t*dx,v=py-t*dy;
            size_t index=(size_t)y*im->width+x;
            double z=a.z+(b.z-a.z)*t;
            if(u*u+v*v<=radius*radius && z+1e-5>=im->depth[index]){
                im->depth[index]=(float)z;im->pixels[index]=color;
            }
        }
    }
}
static void worktable(Scene *scene,const CamSim *s,double pixel){
    double span=max(s->width,s->height);
    double grid=pow(10,ceil(log10(span/16)));
    double apron=grid*4, z=-s->stock-.2;
    plane(scene,-apron,-apron,s->width+apron,s->height+apron,z,COLOR(33,46,60));
    uint32_t minor=COLOR(48,63,78),major=COLOR(62,78,94);
    for(int i=-4;i<=(int)ceil(s->width/grid)+4;i++)
        line(scene,V(i*grid,-apron,z),V(i*grid,s->height+apron,z),pixel*.46,i%5?minor:major);
    for(int i=-4;i<=(int)ceil(s->height/grid)+4;i++)
        line(scene,V(-apron,i*grid,z),V(s->width+apron,i*grid,z),pixel*.46,i%5?minor:major);
    double inset=min(span*.012,grid*.45);
    plane(scene,-inset,-inset,s->width+2*inset,s->height+2*inset,-s->stock-.1,COLOR(19,28,38));
}
static uint32_t surface_color(double depth,double stock,double wall){
    double through=min(1,max(0,(1-wall)*(-depth-stock+min(.3,stock*.15))/min(.3,stock*.15)));
    /* Tint exposed floors even on shallow passes. Keep steep walls aluminum
       with a neutral dark edge so they read the same from either side. */
    double cut=min(1,max(0,-depth/min(.18,stock*.1)));
    double floor=cut*(1-wall);
    double shadow=wall*36;
    return COLOR((unsigned)((192-146*floor-shadow)*(1-through)+20*through),
                 (unsigned)((201-52*floor-shadow)*(1-through)+50*through),
                 (unsigned)((210-58*floor-shadow)*(1-through)+61*through));
}
static double z_at(const CamSim *s,int x,int y){
    return -s->stock*s->surface[(size_t)y*s->cols+x]/255.0;
}
/* Filter only the display mesh, including the lip of through cuts. */
static double edge_z(const CamSim *s,int x,int y,int last_x,int last_y,double center){
    int left=x>0?x-1:x,right=x<last_x?x+1:x;
    int down=y>0?y-1:y,up=y<last_y?y+1:y;
    double sides=z_at(s,left,y)+z_at(s,right,y)+z_at(s,x,down)+z_at(s,x,up);
    double corners=z_at(s,left,down)+z_at(s,left,up)+z_at(s,right,down)+z_at(s,right,up);
    return (4*center+2*sides+corners)/16;
}
/* Unproject both the stock top and bottom. Their combined bounds include
   every mesh cell that could be visible, even at a shallow orbit angle. */
static Rect visible_stock(const Scene *scene,double stock){
    SimProjection v=scene->view;
    double left=1e30,right=-1e30,bottom=1e30,top=-1e30;
    for(int i=0;i<8;i++){
        double z=i&4?-stock:0;
        double u=((i&1?scene->image->width:0)-v.x)/v.scale;
        double t=((v.y-(i&2?scene->image->height:0))/v.scale-v.lift*z)/v.tilt;
        double x=v.c*u+v.s*t,y=-v.s*u+v.c*t;
        left=min(left,x);right=max(right,x);bottom=min(bottom,y);top=max(top,y);
    }
    return (Rect){left,bottom,right-left,top-bottom};
}
static void stock_surface(Scene *scene,const CamSim *s,int samples){
    const uint32_t top=COLOR(192,201,210);
    if(!s->dirty_min || s->first_dirty>s->last_dirty){
        plane(scene,0,0,s->width,s->height,0,top);return;
    }
    int last_x=s->cols-1,last_y=s->rows-1;
    while(last_x>0 && (last_x+.5)*s->pitch>s->width)last_x--;
    while(last_y>0 && (last_y+.5)*s->pitch>s->height)last_y--;
    if(last_x<1 || last_y<1){plane(scene,0,0,s->width,s->height,0,top);return;}
    double p=s->pitch;
    int smooth=scene->view.scale*p>samples*.65;
    int start=(int)max(0,s->first_dirty-1-smooth);
    int end=(int)min(last_y-1,s->last_dirty+smooth);
    plane(scene,0,0,s->width,(start+.5)*p,0,top);
    plane(scene,0,(end+1.5)*p,s->width,s->height,0,top);
    Rect visible=visible_stock(scene,s->stock);
    int visible_left=(int)max(0,min(last_x,floor(visible.x/p)-1));
    int visible_right=(int)max(-1,min(last_x-1,ceil((visible.x+visible.w)/p)));
    int visible_bottom=(int)max(start,min(end+1,floor(visible.y/p)-1));
    int visible_top=(int)max(start-1,min(end,ceil((visible.y+visible.h)/p)));
    for(int y=visible_bottom;y<=visible_top;y++){
        int lo=(int)min(s->dirty_min[y],s->dirty_min[y+1]);
        int hi=(int)max(s->dirty_max[y],s->dirty_max[y+1]);
        if(smooth && y>0){
            lo=(int)min(lo,s->dirty_min[y-1]);hi=(int)max(hi,s->dirty_max[y-1]);
        }
        if(smooth && y+2<=last_y){
            lo=(int)min(lo,s->dirty_min[y+2]);hi=(int)max(hi,s->dirty_max[y+2]);
        }
        double a=(y+.5)*p,b=a+p;
        if(lo>hi){plane(scene,0,a,s->width,b,0,top);continue;}
        lo=(int)max(0,lo-1-smooth);hi=(int)min(last_x-1,hi+smooth);
        plane(scene,0,a,(lo+.5)*p,b,0,top);
        plane(scene,(hi+1.5)*p,a,s->width,b,0,top);
        int first=(int)max(lo,visible_left),last=(int)min(hi,visible_right);
        for(int x=first;x<=last;){
            double za=z_at(s,x,y),zb=z_at(s,x+1,y),zc=z_at(s,x+1,y+1),zd=z_at(s,x,y+1);
            double x0=(x+.5)*p,x1=x0+p;
            if(smooth){
                za=edge_z(s,x,y,last_x,last_y,za);zb=edge_z(s,x+1,y,last_x,last_y,zb);
                zc=edge_z(s,x+1,y+1,last_x,last_y,zc);zd=edge_z(s,x,y+1,last_x,last_y,zd);
            }
            if(za==zb && za==zc && za==zd){
                int stop=x+1;
                while(stop<=last){
                    double top_z=z_at(s,stop+1,y),bottom_z=z_at(s,stop+1,y+1);
                    if(smooth){
                        top_z=edge_z(s,stop+1,y,last_x,last_y,top_z);
                        bottom_z=edge_z(s,stop+1,y+1,last_x,last_y,bottom_z);
                    }
                    if(top_z!=za || bottom_z!=za)break;
                    stop++;
                }
                plane(scene,x0,a,(stop+.5)*p,b,za,surface_color(za,s->stock,0));
                x=stop;continue;
            }
            /* Interpolated triangles give continuous kerf walls and retain the actual depth. */
            Vertex A=V(x0,a,za),B=V(x1,a,zb),C=V(x1,b,zc),D=V(x0,b,zd);
            Vertex mid=V((x0+x1)*.5,(a+b)*.5,(za+zb+zc+zd)*.25);
            double rise=max(max(za,zb),max(zc,zd))-min(min(za,zb),min(zc,zd));
            double wall=rise/(rise+p*.7);
            uint32_t color=surface_color(mid.z,s->stock,wall);
            draw_triangle(scene,A,B,mid,color);draw_triangle(scene,B,C,mid,color);
            draw_triangle(scene,C,D,mid,color);draw_triangle(scene,D,A,mid,color);
            x++;
        }
    }
}
static void stock(Scene *scene,const CamSim *s,int samples){
    sides(scene,(Rect){0,0,s->width,s->height},-s->stock,0,COLOR(121,134,148));
    double scale=scene->view.scale;
    if(s->first_dirty<=s->last_dirty && s->pitch*scale>samples*1.35){
        Rect view=visible_stock(scene,s->stock);
        double pitch=max(.82*samples/scale,max(view.w,view.h)/2200);
        double pad=4*pitch;
        /* Anchor the detailed grid to the sheet so panning does not shift the samples. */
        double left=max(0,floor((view.x-pad)/pitch)*pitch);
        double bottom=max(0,floor((view.y-pad)/pitch)*pitch);
        double right=min(s->width,ceil((view.x+view.w+pad)/pitch)*pitch);
        double top=min(s->height,ceil((view.y+view.h+pad)/pitch)*pitch);
        CamSim detail;
        if(pitch<s->pitch && sim_detail_region(&detail,s,(Rect){left,bottom,right-left,top-bottom},pitch)){
            Scene local=*scene;
            local.view.x+=scale*(local.view.c*left-local.view.s*bottom);
            local.view.y-=scale*local.view.tilt*(local.view.s*left+local.view.c*bottom);
            stock_surface(&local,&detail,samples);
            sim_free(&detail);
            return;
        }
    }
    stock_surface(scene,s,samples);
}

static void cylinder(Scene *scene,CamMove m,double low,double high,double radius,uint32_t color){
    const int segments=40;
    Vertex a=V(m.x+radius,m.y,low);
    for(int i=1;i<=segments;i++){
        double t=i*6.283185307179586/segments;
        Vertex b=V(m.x+radius*cos(t),m.y+radius*sin(t),low);
        Vertex A=V(a.x,a.y,high),B=V(b.x,b.y,high);
        quad(scene,a,b,B,A,color);
        triangle(scene,V(m.x,m.y,high),A,B,color);
        a=b;
    }
}
static void cutter(Scene *scene,const CamSim *s,double pixel){
    CamMove m=s->current;
    double head=m.z+s->tool_length;
    uint32_t metal=s->collision?COLOR(244,83,76):COLOR(197,210,222);
    double shoulder=m.z+s->tool_length*.58;
    cylinder(scene,m,m.z,shoulder,s->radius,metal);
    cylinder(scene,m,shoulder,head,s->radius,shaded(metal,V(.7,0,.25)));
    double radius=5*pixel/scene->view.scale;
    uint32_t ring=s->collision?COLOR(255,129,120):COLOR(105,241,247);
    Vertex a=V(m.x+radius,m.y,head);
    for(int i=1;i<=32;i++){
        double t=i*6.283185307179586/32;
        Vertex b=V(m.x+radius*cos(t),m.y+radius*sin(t),head);
        line(scene,a,b,pixel*.7,ring);
        a=b;
    }
}
void sim_image_free(SimImage *im){free(im->pixels);free(im->depth);*im=(SimImage){0};}
int sim_render_scaled(SimImage *im,int width,int height,SimProjection view,const CamSim *s,int samples){
    if(width<1||height<1||width>12000||height>12000)return 0;
    size_t size=(size_t)width*height;
    if(size>im->capacity){
        sim_image_free(im);
        im->pixels=malloc(size*sizeof(*im->pixels));im->depth=malloc(size*sizeof(*im->depth));
        if(!im->pixels||!im->depth){sim_image_free(im);return 0;}
        im->capacity=size;
    }
    im->width=width;im->height=height;
    for(int y=0;y<height;y++){
        int tone=14+12*(height-1-y)/height;
        uint32_t background=COLOR(tone,tone+9,tone+19);
        for(int x=0;x<width;x++){
            size_t i=(size_t)y*width+x;im->pixels[i]=background;im->depth[i]=-1e20f;
        }
    }
    Scene scene={.image=im,.view=view};
    worktable(&scene,s,samples);
    stock(&scene,s,samples);
    for(int i=0;i<s->clamp_count;i++){
        SimClamp c=s->clamps[i];
        uint32_t rgb=s->collision==i+1?COLOR(251,74,78):COLOR(247,176,64);
        Rect r=c.base;
        sides(&scene,r,0,c.height,rgb);
        plane(&scene,r.x,r.y,r.x+r.w,r.y+r.h,c.height,rgb);
    }
    cutter(&scene,s,samples);
    return 1;
}

int sim_render(SimImage *im,int width,int height,SimProjection view,const CamSim *s){
    return sim_render_scaled(im,width,height,view,s,1);
}

/* Resolve supersampling explicitly so playback and still frames use the same filter. */
void sim_resolve(SimImage *im,int factor){
    int stride=im->width,width=stride/factor,height=im->height/factor;
    unsigned count=(unsigned)(factor*factor);
    for(int y=0;y<height;y++)for(int x=0;x<width;x++){
        size_t src=(size_t)(factor*y)*stride+factor*x;
        unsigned r=count/2,g=r,b=r;
        for(int row=0;row<factor;row++)for(int col=0;col<factor;col++){
            uint32_t c=im->pixels[src+(size_t)row*stride+col];
            r+=c>>16;g+=(c>>8)&255;b+=c&255;
        }
        im->pixels[(size_t)y*width+x]=COLOR(r/count,g/count,b/count);
    }
}