#include "sim.h"
#include "sim_render.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void check_export(CamSim *s,const CamPlan *plan,const CamSettings *cam){
    FILE *f=tmpfile();assert(f && cam_write(f,plan,cam));
    rewind(f);
    CamMove m={0};
    char line[160];
    int known_xy=0,index=0;
    while(fgets(line,sizeof(line),f)){
        double x,y,z;
        int feed;
        if(sscanf(line,"G00 X%lf Y%lf",&x,&y)==2){
            m.x=x;m.y=y;m.rapid=1;m.feed=0;known_xy=1;
        }else if(sscanf(line,"G00 Z%lf",&z)==1){
            m.z=z;m.rapid=1;m.feed=0;
        }else if(sscanf(line,"G01 X%lf Y%lf Z%lf F%d",&x,&y,&z,&feed)==4){
            m=(CamMove){x,y,z,feed,0};
        }else if(sscanf(line,"G01 Z%lf F%d",&z,&feed)==2){
            m.z=z;m.feed=feed;m.rapid=0;
        }else continue;
        if(!known_xy)continue;
        assert(index<s->count);
        CamMove expected=s->moves[index++];
        assert(expected.x==m.x && expected.y==m.y && expected.z==m.z &&
               expected.rapid==m.rapid && expected.feed==m.feed);
    }
    assert(index==s->count);
    fclose(f);
}

static unsigned cell(const CamSim *s,double x,double y){
    return s->removed[(int)(y/s->pitch)*s->cols+(int)(x/s->pitch)];
}
static void test_material(void){
    Point outline[]={{10,10},{70,10},{70,50},{10,50}};
    CamLoop loop={.cut=outline,.count=4,.perimeter=200,.tab_span=8};
    CamPlan plan={.loops=&loop,.count=1};
    CamSettings cam={10,1.5,4,1.5,CAM_ALUMINIUM};
    CamSim s={0};
    assert(sim_build(&s,&plan,&cam,90,70));
    check_export(&s,&plan,&cam);
    assert(!sim_check_job(&s));
    int good_feed=s.moves[1].feed, good_rapid=s.moves[1].rapid;
    s.moves[1].rapid=0;s.moves[1].feed=0;
    assert(sim_check_job(&s));
    s.moves[1].rapid=good_rapid;s.moves[1].feed=good_feed;
    assert(sim_advance(&s,0.25)==1);
    assert(cell(&s,10,10)==0);
    assert(sim_advance(&s,s.duration)==0);
    assert(cell(&s,13,10)==255);
    assert(cell(&s,35,10)>0 && cell(&s,35,10)<255);
    assert(cell(&s,45,25)==0);
    assert(s.current.z==15);
    SimImage image={0};
    SimProjection top={4,0,280,1,0,1,0};
    assert(sim_render(&image,360,280,top,&s));
    assert(image.depth[179*360+180]==0); /* uncut center of the part */
    assert(image.depth[239*360+52]<-9); /* through-cut in the kerf */
    assert(image.depth[239*360+140]>-9); /* material left for the tab */
    assert(sim_add_clamp(&s,(Rect){40,20,8,8},22));
    assert(sim_render(&image,360,280,top,&s));
    assert(image.depth[179*360+180]==22);
    SimProjection reverse={4,360,0,-1,0,1,0};
    assert(sim_render(&image,360,280,reverse,&s));
    assert(image.depth[100*360+179]==22);
    sim_image_free(&image);
    sim_reset(&s);
    assert(cell(&s,13,10)==0 && s.next==1 && s.elapsed==0);
    sim_free(&s);
}

static void test_collision(void){
    CamSim s={0};
    s.moves=malloc(2*sizeof(*s.moves));assert(s.moves);
    s.count=2;s.stock=10;s.pitch=1;s.width=s.height=100;s.radius=2;s.tool_length=25;
    s.cols=s.rows=100;s.removed=calloc(10000,1);assert(s.removed);
    s.moves[0]=(CamMove){0,10,15,0,1};
    s.moves[1]=(CamMove){80,10,15,0,1};
    assert(sim_add_clamp(&s,(Rect){60,9,3,3},20));
    assert(sim_add_clamp(&s,(Rect){30,9,3,3},20));
    assert(strstr(sim_check_job(&s),"modeled clamp"));
    assert(s.next==1 && s.elapsed==0 && !s.collision);
    assert(sim_advance(&s,5)==-1 && s.collision==2);
    assert(fabs(s.current.x-28)<.0001 && s.current.z==15);
    assert(cell(&s,15,10)==0);
    assert(sim_advance(&s,5)==-1);
    s.clamps[0].height=s.clamps[1].height=10;
    sim_reset(&s);
    assert(sim_advance(&s,5)==0 && !s.collision);
    sim_free(&s);
}

int main(void){
    test_material();
    test_collision();
    puts("Simulation regressions passed");
}
