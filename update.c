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
static void *launch_powershell(const W *script,size_t length){
    W powershell[1024];
    unsigned directory=GetSystemDirectoryW(powershell,1024);
    if(!directory || directory>=960)return NULL;
    *append(powershell+directory,u"\\WindowsPowerShell\\v1.0\\powershell.exe")=0;
    size_t encoded=4*((2*length+2)/3);
    if(encoded>=32000)return NULL;
    W *command=malloc((encoded+80)*sizeof(*command));
    if(!command)return NULL;
    W *argument=append(command,u"powershell.exe -NoProfile -NonInteractive -EncodedCommand ");
    base64(argument,script,length);
    Startup startup={.size=sizeof(startup)};
    Process process={0};
    int started=CreateProcessW(powershell,command,NULL,NULL,0,0x08000000u,NULL,NULL,&startup,&process);
    free(command);
    if(!started)return NULL;
    CloseHandle(process.thread);
    return process.process;
}
static W *quote(W *out,const W *path){
    *out++='\'';
    while(*path){
        *out++=*path;
        if(*path++=='\'')*out++='\'';
    }
    *out++='\'';
    return out;
}
void *start_cutlist_import(const uint16_t *path){
    static const W importer[]=
#include "cutlist_script.inc"
    ;
    size_t n=0;
    while(path[n])n++;
    W *script=malloc(sizeof(importer)+(2*n+64)*sizeof(W));
    if(!script)return NULL;
    W *end=append(script,importer);
    end=append(end,u"\nImport-CutList ");
    end=quote(end,path);
    end=append(end,u" 100 2000\n");
    void *process=launch_powershell(script,(size_t)(end-script));
    free(script);
    return process;
}
void check_for_update(void){
    W path[1024],digits[10];
    unsigned length=GetModuleFileNameW(NULL,path,1024);
    if(!length || length>=1024)return;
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
    void *process=launch_powershell(script,(size_t)(end-script));
    if(process)CloseHandle(process);
    free(script);
}