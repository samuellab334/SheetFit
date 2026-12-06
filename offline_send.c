#include "offline_send.h"
#include "router_usb.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

extern void *CreateFileW(const uint16_t *,uint32_t,uint32_t,void *,uint32_t,uint32_t,void *);
extern int CloseHandle(void *);
extern int WriteFile(void *,const void *,uint32_t,uint32_t *,void *);
extern int ReadFile(void *,void *,uint32_t,uint32_t *,void *);
extern int PeekNamedPipe(void *,void *,uint32_t,uint32_t *,uint32_t *,uint32_t *);
extern uint32_t GetTickCount(void);
extern void Sleep(uint32_t);

enum { HEADER_SIZE = 12, MOVE_SIZE = 20, MAX_JOB_SIZE = 1024 * 1024 };

static void put32(uint8_t *p,uint32_t value){
    for(int i=0;i<4;i++)p[i]=(uint8_t)(value>>(8*i));
}
static unsigned sum(const uint8_t *p,unsigned length,unsigned mask){
    unsigned value=0;
    for(unsigned i=0;i<length;i++)value=(value+p[i])&mask;
    return value;
}
static unsigned crc16(const uint8_t *p,unsigned length){
    unsigned crc=0xffff;
    for(unsigned i=0;i<length;i++){
        crc^=p[i];
        for(int bit=0;bit<8;bit++)crc=(crc>>1)^((crc&1)?0x8408:0);
    }
    return crc^0xffff;
}
static void hex(uint8_t *dst,unsigned size,unsigned value){
    static const char digits[]="0123456789ABCDEF";
    while(size){dst[--size]=(uint8_t)digits[value&15];value>>=4;}
}
static unsigned frame(uint8_t *dst,unsigned command,const void *body,unsigned length){
    dst[0]=1;dst[1]=(uint8_t)command;dst[2]=3;
    if(length)memcpy(dst+3,body,length);
    dst[length+3]=0x17;
    hex(dst+length+4,2,sum(dst,length+4,255));
    dst[length+6]=4;
    return length+7;
}
typedef int (*Exchange)(void *,uint8_t *,unsigned,const uint8_t *,unsigned);
static int exchange_pipe(void *pipe,uint8_t *request,unsigned size,const uint8_t *expected,unsigned need){
    uint8_t reply[24];
    for(int copy=0;copy<2;copy++){
        uint32_t written=0;
        if(!WriteFile(pipe,request,size,&written,NULL) || written!=size)return 0;
    }
    unsigned got=0;
    uint32_t started=GetTickCount();
    while(got<need){
        uint32_t available=0,count=0;
        if(!PeekNamedPipe(pipe,NULL,0,NULL,&available,NULL) || GetTickCount()-started>=2000)return 0;
        if(!available){Sleep(1);continue;}
        uint32_t read_size=available<need-got?available:need-got;
        if(!ReadFile(pipe,reply+got,read_size,&count,NULL) || !count)return 0;
        got+=count;
    }
    return !memcmp(reply,expected,need);
}
static int encode(uint8_t *job,const CamSim *sim){
    memcpy(job,"SFTRACE1",8);put32(job+8,(uint32_t)sim->count);
    for(int i=0;i<sim->count;i++){
        const CamMove *m=&sim->moves[i];
        const double xyz[3]={m->x,m->y,m->z};
        uint8_t *row=job+HEADER_SIZE+(size_t)i*MOVE_SIZE;
        for(int axis=0;axis<3;axis++){
            double scaled=xyz[axis]*1000;
            if(!isfinite(scaled) || scaled<INT32_MIN || scaled>INT32_MAX)return 0;
            put32(row+4*axis,(uint32_t)(int32_t)(scaled<0?scaled-.5:scaled+.5));
        }
        put32(row+12,(uint32_t)m->feed);put32(row+16,(uint32_t)m->rapid);
    }
    return 1;
}
static int exchange(void *connection,Exchange io,unsigned command,const void *body,
                    unsigned length,const void *ack,unsigned ack_length){
    uint8_t request[524],expected[24];
    unsigned size=frame(request,command,body,length),need=frame(expected,'A',ack,ack_length);
    return io(connection,request,size,expected,need);
}
static int send_job(void *pipe,Exchange io,const uint8_t *job,unsigned length,const char *name,unsigned first_capacity){
    if(!exchange(pipe,io,'O',name,8,"W",1))return 0;
    for(unsigned at=0,ordinal=0;at<length;ordinal++){
        uint8_t block[517];
        unsigned capacity=ordinal?511:first_capacity;
        unsigned payload=length-at<capacity?length-at:capacity,size=payload+6;
        block[0]=(uint8_t)size;block[1]=(uint8_t)(size>>8);
        block[2]=(uint8_t)ordinal;block[3]=(uint8_t)(ordinal>>8);
        memcpy(block+4,job+at,payload);
        unsigned crc=crc16(block,size-2);
        block[size-2]=(uint8_t)crc;block[size-1]=(uint8_t)(crc>>8);
        if(!exchange(pipe,io,'w',block,size,"W",1))return 0;
        at+=payload;
    }
    uint8_t status[17]={'S'};
    hex(status+1,8,length);hex(status+9,8,sum(job,length,65535));
    return exchange(pipe,io,'C',NULL,0,NULL,0) && exchange(pipe,io,'F',name,8,status,17);
}
static const char *deliver(const uint8_t *job,unsigned length,const char *name,unsigned first_capacity,
                           const uint16_t *path){
    /* This endpoint is a software test receiver. There is no serial or USB path. */
    void *pipe=CreateFileW(path,0xc0000000u,0,NULL,3,0,NULL);
    if(pipe==(void *)(intptr_t)-1)return "Offline simulation receiver is unavailable.";
    int confirmed=send_job(pipe,exchange_pipe,job,length,name,first_capacity);
    CloseHandle(pipe);
    return confirmed?NULL:"Offline receiver did not confirm the whole simulation job.";
}
const char *offline_send(const CamSim *sim){
    if(sim->count<2 || sim->count>(MAX_JOB_SIZE-HEADER_SIZE)/MOVE_SIZE)
        return "Simulation trace is empty or too large for the offline receiver.";
    unsigned length=HEADER_SIZE+(unsigned)sim->count*MOVE_SIZE;
    uint8_t *job=malloc(length);
    if(!job)return "Could not allocate the offline simulation job.";
    const char *error=NULL;
    if(!encode(job,sim))error="A simulation coordinate is outside the offline format range.";
    else error=deliver(job,length,"SFTRACE ",511,u"\\\\.\\pipe\\SheetFitSimulationReceiver");
    free(job);
    return error;
}

enum { AMC_HEADER = 48, AMC_SECTION = 30, AMC_MOVE = 6 };

static void put_be16(uint8_t *p,int32_t value){
    uint16_t encoded=(uint16_t)value;
    p[0]=(uint8_t)(encoded>>8);p[1]=(uint8_t)encoded;
}
static void put_be32(uint8_t *p,uint32_t value){
    for(int i=0;i<4;i++)p[i]=(uint8_t)(value>>(24-8*i));
}
static int amc_point(const CamMove *m,int32_t point[3]){
    const double scaled[3]={m->x*(1609.0/25.4),m->y*(1609.0/25.4),m->z*(6489.0/25.4)};
    for(int axis=0;axis<3;axis++){
        if(!isfinite(scaled[axis]) || scaled[axis]<INT32_MIN || scaled[axis]>INT32_MAX)return 0;
        point[axis]=(int32_t)(scaled[axis]+(scaled[axis]<0?-.5:.5));
    }
    return point[0]>=0 && point[1]>=0;
}
static int amc_section_start(const CamMove *move,const CamMove *previous){
    return move->rapid && (move->x!=previous->x || move->y!=previous->y);
}
static int amc_move_parts(const int32_t from[3],const int32_t to[3]){
    int parts=1;
    for(int axis=0;axis<3;axis++){
        int64_t delta=(int64_t)to[axis]-from[axis];
        int limit=delta<0?-(int)INT16_MIN:INT16_MAX;
        int64_t distance=delta<0?-delta:delta;
        int needed=(int)((distance+limit-1)/limit);
        if(needed>parts)parts=needed;
    }
    return parts;
}
static const char *amc_layout(const CamSim *sim,int *sections,int32_t bounds[2],unsigned *length){
    *sections=1;
    *length=AMC_HEADER+AMC_SECTION;
    int32_t previous_point[3]={0};
    if(!sim->moves || sim->count<2)return "The job needs a start and at least one move.";
    if(sim->count>(MAX_JOB_SIZE-AMC_HEADER)/AMC_MOVE)return "The MultiCam job exceeds the upload size limit.";
    for(int i=0;i<sim->count;i++){
        const CamMove *m=&sim->moves[i];
        int32_t point[3];
        if(!amc_point(m,point))return "The MultiCam job needs finite coordinates and nonnegative XY.";
        for(int axis=0;axis<2;axis++)if(point[axis]>bounds[axis])bounds[axis]=point[axis];
        if(i){
            const CamMove *previous=&sim->moves[i-1];
            if(m->rapid && m->z!=previous->z)return "This MultiCam transfer format cannot encode an explicit rapid Z move.";
            if(amc_section_start(m,previous)){
                (*sections)++;
                *length+=AMC_SECTION;
            }else{
                *length+=(unsigned)amc_move_parts(previous_point,point)*AMC_MOVE;
            }
            if(*length>MAX_JOB_SIZE)return "The MultiCam job exceeds the upload size limit.";
        }
        memcpy(previous_point,point,sizeof(point));
    }
    if(*sections>UINT16_MAX)return "The job exceeds the MultiCam section-count limit.";
    return NULL;
}
static const char *encode_amc(uint8_t *job,const CamSim *sim,int sections,const int32_t bounds[2]){
    put_be32(job+8,(uint32_t)bounds[0]);put_be32(job+12,(uint32_t)bounds[1]);
    put_be16(job+16,1);put_be16(job+18,1);put_be16(job+22,sections);put_be16(job+24,3);
    uint8_t *section=job+AMC_HEADER;
    for(int first=0;first<sim->count;){
        int end=first+1;
        while(end<sim->count && !amc_section_start(&sim->moves[end],&sim->moves[end-1]))end++;
        int count=end-first-1;
        int32_t previous[3];
        if(count<1 || !sim->moves[first].rapid || !amc_point(&sim->moves[first],previous) ||
           previous[2]<0 || previous[2]>INT16_MAX)
            return "The offline MultiCam section needs a valid start at clearance.";
        put_be32(section,(uint32_t)previous[0]);put_be32(section+4,(uint32_t)previous[1]);
        /* Mode words from ToolPath's conversion of the SheetFit sample.
           Feed/plunge words from the controlled 800/150 TEST5 upload. */
        put_be16(section+12,1);put_be16(section+14,1);put_be16(section+16,50);
        put_be16(section+20,previous[2]);put_be16(section+26,48);put_be16(section+28,-1);
        uint8_t *row=section+AMC_SECTION;
        uint32_t rows=0;
        for(int i=first+1;i<end;i++){
            int32_t point[3];
            if(!amc_point(&sim->moves[i],point))return "Invalid offline MultiCam coordinate.";
            if(!sim->moves[i].rapid && sim->moves[i].feed!=150 && sim->moves[i].feed!=350 && sim->moves[i].feed!=800)
                return "The offline MultiCam profile supports the standard SheetFit feeds.";
            int parts=amc_move_parts(previous,point);
            int64_t emitted[3]={0};
            for(int part=1;part<=parts;part++,row+=AMC_MOVE){
                for(int axis=0;axis<3;axis++){
                    /* Round cumulative travel in controller ticks so all axes
                       follow the same line and land on the original endpoint. */
                    int64_t delta=(int64_t)point[axis]-previous[axis];
                    int64_t travel=(delta*part+(delta<0?-(parts/2):parts/2))/parts;
                    put_be16(row+2*axis,(int32_t)(travel-emitted[axis]));
                    emitted[axis]=travel;
                }
            }
            rows+=(uint32_t)parts;
            memcpy(previous,point,sizeof(point));
        }
        put_be32(section+8,rows);
        section=row;first=end;
    }
    return NULL;
}
static const char *send_multicam(const CamSim *sim,int live,char name[9]){
    int sections;
    int32_t bounds[2]={0};
    unsigned length;
    const char *error=amc_layout(sim,&sections,bounds,&length);
    if(error)return error;
    uint8_t *job=calloc(length,1);
    if(!job)return "Could not allocate the offline MultiCam job.";
    error=encode_amc(job,sim,sections,bounds);
    if(!error && live){
        RouterUsb router={0};
        if(!router_usb_open(&router)){
            error="Could not open the AXYZ converter with WinUSB. Check the USB cable and release it from VirtualBox.";
        }else{
            if(!send_job(&router,router_usb_exchange,job,length,name,491))
                error="The router did not confirm the complete upload. Check its job list for a partial file before trying again.";
            router_usb_close(&router);
        }
    }else if(!error)error=deliver(job,length,"MCTEST  ",491,u"\\\\.\\pipe\\SheetFitMultiCamReceiver");
    free(job);
    return error;
}

const char *offline_send_multicam(const CamSim *sim){
    return send_multicam(sim,0,NULL);
}
const char *send_to_router(const CamSim *sim,char name[9]){
    name[0]='S';name[1]='F';
    hex((uint8_t *)name+2,6,GetTickCount()&0xffffffu);
    name[8]=0;
    return send_multicam(sim,1,name);
}
