#include <stddef.h>
#include <string.h>
#include "router_usb.h"
#include <stdint.h>

typedef uint16_t W;
typedef void *Handle;
typedef uint32_t Dword;
typedef struct { uint32_t a; uint16_t b, c; uint8_t d[8]; } Guid;
typedef struct { Dword size; Guid class_id; Dword devinst; uintptr_t reserved; } DeviceInfo;
typedef struct { uint8_t bytes[9]; } InterfaceDescriptor;
typedef struct { int type; uint8_t address; uint16_t packet_size; uint8_t interval; } Pipe;
typedef struct {
    uint8_t request_type, request;
    uint16_t value, index, length;
} SetupPacket;
typedef struct { uint8_t bytes[32]; unsigned length; } VersionFrame;

#define U(s) ((const W *)u##s)
#define INVALID ((Handle)(intptr_t)-1)
#define COUNT(a) (sizeof(a)/sizeof(*(a)))

_Static_assert(sizeof(DeviceInfo)==32, "SetupAPI device data must match Win64 ABI");
_Static_assert(sizeof(SetupPacket)==8, "WinUSB setup packet layout");
_Static_assert(sizeof(Pipe)==12 && offsetof(Pipe,packet_size)==6, "WinUSB pipe layout");

extern void ExitProcess(Dword);
extern Dword GetLastError(void);
extern Dword GetTickCount(void);
extern Handle CreateFileW(const W *,Dword,Dword,Handle,Dword,Dword,Handle);
extern int CloseHandle(Handle);
extern int MessageBoxW(Handle,const W *,const W *,Dword);

extern Handle SetupDiGetClassDevsW(const Guid *,const W *,Handle,Dword);
extern int SetupDiEnumDeviceInfo(Handle,Dword,DeviceInfo *);
extern int SetupDiGetDeviceInstanceIdW(Handle,DeviceInfo *,W *,Dword,Dword *);
extern int SetupDiGetDeviceRegistryPropertyW(Handle,DeviceInfo *,Dword,Dword *,void *,Dword,Dword *);
extern int SetupDiDestroyDeviceInfoList(Handle);
extern Handle SetupDiOpenDevRegKey(Handle,DeviceInfo *,Dword,Dword,Dword,Dword);
extern long RegQueryValueExW(Handle,const W *,Dword *,Dword *,void *,Dword *);
extern long RegCloseKey(Handle);
extern long CLSIDFromString(const W *,Guid *);
extern Dword CM_Get_Device_Interface_List_SizeW(Dword *,const Guid *,const W *,Dword);
extern Dword CM_Get_Device_Interface_ListW(const Guid *,const W *,W *,Dword,Dword);
extern int WinUsb_Initialize(Handle,Handle *);
extern int WinUsb_QueryInterfaceSettings(Handle,uint8_t,InterfaceDescriptor *);
extern int WinUsb_QueryPipe(Handle,uint8_t,uint8_t,Pipe *);
extern int WinUsb_Free(Handle);
extern int WinUsb_ControlTransfer(Handle,SetupPacket,uint8_t *,Dword,Dword *,void *);
extern int WinUsb_SetPipePolicy(Handle,uint8_t,Dword,Dword,void *);
extern int WinUsb_WritePipe(Handle,uint8_t,uint8_t *,Dword,Dword *,void *);
extern int WinUsb_ReadPipe(Handle,uint8_t,uint8_t *,Dword,Dword *,void *);

static size_t length(const W *text){
    size_t n=0;
    while(text[n])n++;
    return n;
}

static int starts_with(const W *text,const W *prefix){
    while(*prefix){
        W a=*text++, b=*prefix++;
        if(a>='a' && a<='z')a-=('a'-'A');
        if(b>='a' && b<='z')b-=('a'-'A');
        if(a!=b)return 0;
    }
    return 1;
}

static int configure_converter(Handle usb){
    /* Match the converter setup immediately preceding the captured V query. */
    static const SetupPacket steps[]={
        {0x40,0,0,0,0},
        {0x40,9,16,0,0},
        {0xc0,5,0,0,2},
        {0x40,3,0x809c,0,0},
        {0x40,1,0x0200,0,0},
        {0x40,1,0x0100,0,0},
        {0x40,4,8,0,0},
        {0x40,2,0,0,0},
    };
    for(unsigned i=0;i<COUNT(steps);i++){
        Dword transferred=0;
        uint8_t status[2];
        if(!WinUsb_ControlTransfer(usb,steps[i],steps[i].length?status:0,
                                   steps[i].length,&transferred,0) ||
           transferred!=steps[i].length)return 0;
    }
    return 1;
}

static int open_interface(const W *path,RouterUsb *router){
    Handle device=CreateFileW(path,0xc0000000u,0,NULL,3,0x40000000u,NULL);
    if(device==INVALID)return 0;
    Handle usb=NULL;
    if(!WinUsb_Initialize(device,&usb)){CloseHandle(device);return 0;}
    router->device=device;router->usb=usb;
    InterfaceDescriptor descriptor;
    int in_found=0,out_found=0;
    if(WinUsb_QueryInterfaceSettings(usb,0,&descriptor)){
        for(unsigned i=0;i<descriptor.bytes[4];i++){
            Pipe pipe;
            if(!WinUsb_QueryPipe(usb,0,(uint8_t)i,&pipe) || pipe.type!=2 || pipe.packet_size!=64)continue;
            in_found|=pipe.address==0x81;
            out_found|=pipe.address==0x02;
        }
    }
    Dword read_timeout=75,write_timeout=1000;
    if(in_found && out_found &&
       WinUsb_SetPipePolicy(usb,0x81,3,sizeof(read_timeout),&read_timeout) &&
       WinUsb_SetPipePolicy(usb,0x02,3,sizeof(write_timeout),&write_timeout) &&
       configure_converter(usb))return 1;
    router_usb_close(router);
    return 0;
}
static int find_interface(const W *id,Handle devices,DeviceInfo *info,RouterUsb *router){
    W guids[512]={0};
    Handle key=SetupDiOpenDevRegKey(devices,info,1,0,1,1);
    if(key==INVALID){
        return 0;
    }
    Dword bytes=sizeof(guids)-2*sizeof(W),type=0;
    long status=RegQueryValueExW(key,U("DeviceInterfaceGUIDs"),0,&type,guids,&bytes);
    if(status!=0 || (type!=1 && type!=7)){
        bytes=sizeof(guids)-2*sizeof(W);
        status=RegQueryValueExW(key,U("DeviceInterfaceGUID"),0,&type,guids,&bytes);
    }
    RegCloseKey(key);
    if(status!=0 || (type!=1 && type!=7) || !guids[0]){
        return 0;
    }
    guids[bytes/sizeof(W)]=0;
    guids[bytes/sizeof(W)+1]=0;

    for(W *text=guids;*text;text+=length(text)+1){
        Guid guid;
        if(CLSIDFromString(text,&guid)!=0)continue;
        Dword size=0;
        static W paths[4096];
        if(CM_Get_Device_Interface_List_SizeW(&size,&guid,id,0)!=0 || size<=1 || size>COUNT(paths))
            continue;
        if(CM_Get_Device_Interface_ListW(&guid,id,paths,size,0)!=0)continue;
        for(W *path=paths;*path;path+=length(path)+1){

            if(open_interface(path,router))return 1;
        }
    }
    return 0;
}


int router_usb_open(RouterUsb *router){
    Handle devices=SetupDiGetClassDevsW(NULL,U("USB"),NULL,6);
    if(devices==INVALID)return 0;
    int opened=0;
    DeviceInfo info={.size=sizeof(info)};
    for(Dword index=0;SetupDiEnumDeviceInfo(devices,index,&info);index++){
        W id[512],service[256]={0};
        if(!SetupDiGetDeviceInstanceIdW(devices,&info,id,COUNT(id),NULL) ||
           !starts_with(id,U("USB\\VID_1905&PID_1956\\")))continue;
        if(SetupDiGetDeviceRegistryPropertyW(devices,&info,4,NULL,service,sizeof(service),NULL) &&
           starts_with(service,U("WINUSB")) && service[6]==0)
            opened=find_interface(id,devices,&info,router);
        break;
    }
    SetupDiDestroyDeviceInfoList(devices);
    return opened;
}
void router_usb_close(RouterUsb *router){
    WinUsb_Free(router->usb);
    CloseHandle(router->device);
    *router=(RouterUsb){0};
}

int router_usb_exchange(void *context,uint8_t *request,unsigned size,const uint8_t *reply,unsigned need){
    RouterUsb *router=context;
    /* ToolPath's captured transfer uses two identical writes per exchange. */
    for(int copy=0;copy<2;copy++){
        Dword written=0;
        if(!WinUsb_WritePipe(router->usb,0x02,request,size,&written,NULL) || written!=size)return 0;
    }
    unsigned got=0;
    Dword start=GetTickCount();
    while(GetTickCount()-start<3500){
        uint8_t packet[64];Dword length=0;
        if(!WinUsb_ReadPipe(router->usb,0x81,packet,sizeof(packet),&length,NULL)){
            Dword error=GetLastError();
            if(error==121 || error==1460)continue;
            return 0;
        }
        if(length<=2)continue;
        /* Each FTDI packet prefixes two modem-status bytes. */
        unsigned payload=length-2;
        if(payload>need-got || memcmp(packet+2,reply+got,payload))return 0;
        got+=payload;
        if(got==need)return 1;
    }
    return 0;
}