#include "update.h"
#include <stdint.h>
#include <stdlib.h>

typedef uint16_t W;
typedef uint32_t D;
typedef struct {
    D size;
    W *reserved, *desktop, *title;
    D x,y,width,height,x_chars,y_chars,fill,flags;
    uint16_t show,reserved_bytes;
    void *reserved_data,*input,*output,*error;
} Startup;
typedef struct { void *process,*thread; D pid,tid; } Process;

extern D GetModuleFileNameW(void *,W *,D);
extern unsigned GetSystemDirectoryW(W *,unsigned);
extern D GetCurrentProcessId(void);
extern int CreateProcessW(const W *,W *,void *,void *,int,D,void *,const W *,Startup *,Process *);
extern int CloseHandle(void *);

static const W updater[]=
#include "update_script.inc"
;

static W *append(W *out,const W *text){
    while(*text)*out++=*text++;
    return out;
}
static void base64(W *out,const W *text,size_t length){
    const char digits[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *bytes=(const unsigned char *)text;
    length*=2;
    for(size_t i=0;i<length;i+=3){
        unsigned first=bytes[i],second=i+1<length?bytes[i+1]:0,third=i+2<length?bytes[i+2]:0;
        *out++=digits[first>>2];*out++=digits[((first&3)<<4)|(second>>4)];
        *out++=i+1<length?digits[((second&15)<<2)|(third>>6)]:'=';
        *out++=i+2<length?digits[third&63]:'=';
    }
    *out=0;
}
void check_for_update(void){
    W path[1024],powershell[1024],digits[10];
    unsigned length=GetModuleFileNameW(NULL,path,1024);
    unsigned directory=GetSystemDirectoryW(powershell,1024);
    if(!length || length>=1024 || !directory || directory>=960)return;
    *append(powershell+directory,u"\\WindowsPowerShell\\v1.0\\powershell.exe")=0;
    W *script=malloc(sizeof(updater)+4600);
    if(!script)return;
    W *end=append(script,updater);
    end=append(end,u"\nUpdate-SheetFit '");
    for(unsigned i=0;i<length;i++){
        *end++=path[i];
        if(path[i]=='\'')*end++='\'';
    }
    end=append(end,u"' ");
    D pid=GetCurrentProcessId();
    unsigned n=0;
    do { digits[n++]=(W)('0'+pid%10);pid/=10; } while(pid);
    while(n)*end++=digits[--n];
    end=append(end,u" '" SHEETFIT_VERSION u"'\n");
    size_t encoded=4*((2*(size_t)(end-script)+2)/3);
    if(encoded<32000){
        W *command=malloc((encoded+80)*sizeof(*command));
        if(command){
            W *argument=append(command,u"powershell.exe -NoProfile -NonInteractive -EncodedCommand ");
            base64(argument,script,(size_t)(end-script));
            Startup startup={.size=sizeof(startup)};
            Process process={0};
            if(CreateProcessW(powershell,command,NULL,NULL,0,0x08000000u,NULL,NULL,&startup,&process)){
                CloseHandle(process.thread);CloseHandle(process.process);
            }
            free(command);
        }
    }
    free(script);
}
