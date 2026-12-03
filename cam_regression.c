#include "cam.h"
#include "nc_check.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void rectangle(Entity *edges){
    Point p[]={{0,0},{60,0},{60,40},{0,40}};
    for(int i=0;i<4;i++)edges[i]=(Entity){.type='L',.a=p[i],.b=p[(i+1)%4]};
}
int main(void){
    Entity e[5];rectangle(e);
    e[4]=(Entity){.type='C',.a={30,20},.radius=10};
    Part p={.e=e,.count=5,.qty=1,.box={0,0,60,40}};
    Settings s={.width=160,.height=100,.gap=12,.margin=15};
    CamSettings cfg={10,1.5,4,1.5,CAM_ALUMINIUM};
    Nest n={.count=1,.sheets=1};
    n.placed[0]=(Placement){.x=15,.y=15,.c=1};
    CamPlan plan={0};
    assert(!cam_plan(&p,&n,0,&s,&cfg,&plan));
    assert(plan.count==2 && !plan.loops[0].inside && plan.loops[1].inside);
    assert(plan.loops[1].clearing_count>2 && cam_tab_count(&plan.loops[1])==0);
    for(int i=0;i<plan.loops[1].clearing_count;i++){
        Point point=plan.loops[1].clearing[i];
        assert(hypot(point.x-45,point.y-35)<8);
    }
    assert(fabs(plan.loops[0].cut[0].x-12.975)<0.0001);
    FILE *f=tmpfile();assert(f && cam_write(f,&plan,&cfg));
    rewind(f);
    NcCheck check;
    assert(!check_multicam_nc(f,&check));
    assert(check.clearance==15 && check.deepest==-11.5 && !check.xy_before_lift && !check.rapid_below_top);
    assert(check.ramp_start==.5 && check.ramp_end<0);
    rewind(f);
    char line[128];
    unsigned releases=0,groups=0;
    double x=0,y=0;
    while(fgets(line,sizeof(line),f)){
        if(sscanf(line,"G00 X%lf Y%lf",&x,&y)==2 && !groups)
            assert(hypot(x-45,y-35)<8.1);
        if(!strncmp(line,"M12",3))groups++;
        if(!strncmp(line,"G01 Z-8.500 ",12))releases++;
    }
    assert(groups==16 && releases>0);
    fclose(f);
    for(int material=CAM_ALUMINIUM;material<=CAM_FORM_PLY;material++){
        CamPreset preset=cam_preset((CamMaterial)material);
        CamSettings selected={material==CAM_ALUMINIUM?preset.stock:20,1.5,4,preset.stepdown,(CamMaterial)material};
        assert(!cam_plan(&p,&n,0,&s,&selected,&plan));
        f=tmpfile();assert(f && cam_write(f,&plan,&selected));rewind(f);
        assert(!check_multicam_nc(f,&check));
        assert(check.deepest==(material==CAM_ALUMINIUM?-11.5:-21.5));
        assert(check.feed_min==(material==CAM_ALUMINIUM?150:500));
        assert(check.feed_max==(material==CAM_ALUMINIUM?800:2500));
        assert(check.has_ramp && !check.rapid_below_top && !check.xy_before_lift);
        rewind(f);
        char spindle[32],ramp_feed[24];
        snprintf(spindle,sizeof(spindle),"G97 S%d",material==CAM_ALUMINIUM?12000:16000);
        snprintf(ramp_feed,sizeof(ramp_feed)," F%d",material==CAM_ALUMINIUM?350:1100);
        int saw_spindle=0,saw_ramp=0;
        while(fgets(line,sizeof(line),f)){
            saw_spindle|=strncmp(line,spindle,strlen(spindle))==0;
            saw_ramp|=strstr(line,ramp_feed)!=NULL;
        }
        assert(saw_spindle && saw_ramp);
        fclose(f);
    }
    n.count=2;
    n.placed[1]=(Placement){.x=76,.y=15,.c=1};
    assert(cam_plan(&p,&n,0,&s,&cfg,&plan) && !plan.count);
    n.placed[1].x=88;
    assert(!cam_plan(&p,&n,0,&s,&cfg,&plan));
    assert(plan.count==4);
    n.count=1;
    n.placed[0].x=3;
    assert(cam_plan(&p,&n,0,&s,&cfg,&plan) && !plan.count);
    n.placed[0].x=15;
    e[0].b.x=58;
    assert(cam_plan(&p,&n,0,&s,&cfg,&plan) && !plan.count);
    rectangle(e);
    e[1].a.x=e[1].b.x=e[0].b.x=e[2].a.x=100;
    e[2].a.y=e[2].b.y=e[1].b.y=e[3].a.y=80;
    p.box=(Rect){0,0,100,80};s.height=130;
    e[4].a=(Point){50,40};
    e[4].radius=25;
    assert(!cam_plan(&p,&n,0,&s,&cfg,&plan));
    assert(plan.loops[1].width==50 && !plan.loops[1].clearing_count && cam_tab_count(&plan.loops[1])>0);
    e[4].radius=24.999;
    assert(!cam_plan(&p,&n,0,&s,&cfg,&plan));
    assert(plan.loops[1].clearing_count>0);
    cam_free(&plan);
    puts("CAM regressions passed");
}
