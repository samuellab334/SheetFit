/* Build on Linux with -ffunction-sections -Wl,--gc-sections to omit Windows transport. */
#include "offline_send.c"
#include <assert.h>
#include <stdio.h>

static unsigned be32(const uint8_t *p){
    return (uint32_t)p[0]<<24 | (uint32_t)p[1]<<16 | (uint32_t)p[2]<<8 | p[3];
}
static int signed16(const uint8_t *p){
    unsigned value=(unsigned)p[0]<<8 | p[1];
    return value&0x8000?(int)value-65536:(int)value;
}
static void test_moves(void){
    /* One exact signed limit, a mixed-axis ramp over both limits, then a new section. */
    double xy=25.4/1609, z=25.4/6489;
    CamMove moves[]={
        {0,32768*xy,15,0,1}, {32767*xy,0,15,800,0},
        {0,65537*xy,15-65539*z,350,0}, {0,65537*xy,15,150,0},
        {1200,0,15,0,1}, {1200,0,15,800,0},
    };
    CamSim sim={.moves=moves,.count=sizeof(moves)/sizeof(moves[0])};
    int sections;
    int32_t bounds[2]={0};
    unsigned length;
    assert(!amc_layout(&sim,&sections,bounds,&length));
    assert(sections==2 && length==AMC_HEADER+2*AMC_SECTION+8*AMC_MOVE);
    uint8_t *job=calloc(1,length);
    assert(job && !encode_amc(job,&sim,sections,bounds));
    uint8_t *section=job+AMC_HEADER;
    assert(be32(section+8)==7);
    uint8_t *row=section+AMC_SECTION;
    assert(signed16(row)==32767 && signed16(row+2)==-32768 && signed16(row+4)==0);
    int32_t previous[3],target[3];
    assert(amc_point(&moves[1],previous));
    for(int move=2;move<=3;move++){
        assert(amc_point(&moves[move],target));
        int total[3]={0};
        for(int part=1;part<=3;part++){
            row+=AMC_MOVE;
            for(int axis=0;axis<3;axis++){
                total[axis]+=signed16(row+2*axis);
                assert(abs(3*total[axis]-part*(target[axis]-previous[axis]))<=1);
            }
        }
        memcpy(previous,target,sizeof(previous));
    }
    section=row+AMC_MOVE;
    assert(be32(section+8)==1 && be32(section+4)==0);
    assert(amc_point(&moves[4],target) && be32(section)==(unsigned)target[0]);
    row=section+AMC_SECTION;
    assert(!memcmp(row,(uint8_t[6]){0},AMC_MOVE) && row+AMC_MOVE==job+length);
    free(job);
}
static void test_size_limit(void){
    CamMove moves[5]={{0,0,15,0,1}};
    for(int i=1;i<5;i++)moves[i]=(CamMove){i%2?30000000:0,0,15,800,0};
    CamSim sim={.moves=moves,.count=5};
    int sections;
    int32_t bounds[2]={0};
    unsigned length;
    const char *error=amc_layout(&sim,&sections,bounds,&length);
    assert(error && strstr(error,"size limit"));
}
int main(void){
    test_moves();
    test_size_limit();
    puts("MultiCam encoder regressions passed");
}
