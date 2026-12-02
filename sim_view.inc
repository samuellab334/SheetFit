/* Presentation and input mapping for the depth-buffered simulation scene. */
typedef struct {
    DWORD size;
    int width,height;
    uint16_t planes,bits;
    DWORD compression,image_size;
    int x_density,y_density;
    DWORD colors,important;
} SimBitmapHeader;

extern int StretchDIBits(H,int,int,int,int,int,int,int,int,const void *,
                         const SimBitmapHeader *,UINT,DWORD);
extern BOOL Polygon(H,const XY *,int);

static SimProjection projection(Box area){
    double c=sim_top?1:cos(sim_yaw),s=sim_top?0:sin(sim_yaw);
    double tilt=sim_top?1:sin(sim_elevation),lift=sim_top?0:cos(sim_elevation);
    double w=simulation.width,h=simulation.height;
    double sx=(area.r-38)/(fabs(c)*w+fabs(s)*h);
    double sy=(area.b-34)/(tilt*(fabs(s)*w+fabs(c)*h)+lift*(simulation.stock+45));
    double scale=(sx<sy?sx:sy)*zoom;
    return (SimProjection){scale,area.r*.5+pan_x-scale*(c*w-s*h)*.5,
        area.b*.5+pan_y+scale*(tilt*(s*w+c*h)*.5+lift*(40-simulation.stock)*.5),
        c,s,tilt,lift};
}
static Point top_point(Box area,XY p){
    SimProjection v=projection(area);
    return (Point){(p.x-v.x)/v.scale,(v.y-p.y)/v.scale};
}
static void draw_sim(H dc,Box area){
    if(area.r<40 || area.b<36)return;
    double pixels=(double)area.r*area.b;
    int factor=pixels<=450000 && !sim_playing && !dragging ? 3 : pixels<=2100000 ? 2 : 1;
    int width=area.r*factor,height=area.b*factor;
    SimProjection v=projection(area);
    v.scale*=factor;v.x*=factor;v.y*=factor;
    if(!sim_render_scaled(&sim_image,width,height,v,&simulation,factor)){
        fill(dc,area,RGB(24,33,45));return;
    }
    if(factor>1)sim_resolve(&sim_image,factor);
    SimBitmapHeader header={.size=sizeof(header),.width=area.r,.height=-area.b,.planes=1,.bits=32};
    StretchDIBits(dc,0,0,area.r,area.b,0,0,area.r,area.b,sim_image.pixels,&header,0,0x00cc0020u);

    if(clamp_drag){
        H line=CreatePen(0,1,RGB(255,230,160));
        H previous_pen=SelectObject(dc,line),previous_brush=SelectObject(dc,GetStockObject(5));
        Polygon(dc,(XY[]){clamp_start,{clamp_end.x,clamp_start.y},
                         clamp_end,{clamp_start.x,clamp_end.y}},4);
        SelectObject(dc,previous_brush);SelectObject(dc,previous_pen);
        DeleteObject(line);
    }
}
