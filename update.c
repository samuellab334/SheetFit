#include "update.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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

extern unsigned GetSystemDirectoryW(W *,unsigned);
extern int CreateProcessW(const W *,W *,void *,void *,int,D,void *,const W *,Startup *,Process *);
extern int CloseHandle(void *);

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
extern void *WinHttpOpen(const W *,D,const W *,const W *,D);
extern void *WinHttpConnect(void *,const W *,uint16_t,D);
extern void *WinHttpOpenRequest(void *,const W *,const W *,const W *,const W *,const W *const *,D);
extern int WinHttpSetTimeouts(void *,int,int,int,int);
extern int WinHttpSendRequest(void *,const W *,D,void *,D,D,uintptr_t);
extern int WinHttpReceiveResponse(void *,void *);
extern int WinHttpReadData(void *,void *,D,D *);
extern int WinHttpQueryHeaders(void *,D,const W *,void *,D *,D *);
extern int WinHttpCloseHandle(void *);
extern void *CreateThread(void *,size_t,D (*)(void *),void *,D,D *);
extern int MessageBoxW(void *,const W *,const W *,D);
extern intptr_t ShellExecuteW(void *,const W *,const W *,const W *,const W *,int);

static int newer_release(const char *body){
    const char *tag=strstr(body,"\"tag_name\"");
    if(!tag)return 0;
    tag+=10;
    while(*tag==' ' || *tag=='\t')tag++;
    if(*tag++!=':')return 0;
    while(*tag==' ' || *tag=='\t')tag++;
    if(tag[0]!='"' || tag[1]!='v' || tag[2]<'0' || tag[2]>'9')return 0;
    char *end;
    long major=strtol(tag+2,&end,10);
    if(*end!='.' || end[1]<'0' || end[1]>'9')return 0;
    long minor=strtol(end+1,&end,10);
    long patch=0;
    if(*end=='.' && end[1]>='0' && end[1]<='9')patch=strtol(end+1,&end,10);
    return *end=='"' && (major>SHEETFIT_MAJOR || (major==SHEETFIT_MAJOR &&
          (minor>SHEETFIT_MINOR || (minor==SHEETFIT_MINOR && patch>0))));
}
static D check_release(void *unused){
    (void)unused;
    int update=0;
    void *session=WinHttpOpen(u"SheetFit",0,NULL,NULL,0);
    if(!session)return 0;
    WinHttpSetTimeouts(session,3000,3000,4000,4000);
    void *connection=WinHttpConnect(session,u"api.github.com",443,0);
    void *request=connection?WinHttpOpenRequest(connection,u"GET",
        u"/repos/samuellab334/SheetFit/releases/latest",NULL,NULL,NULL,0x00800000u):NULL;
    if(request && WinHttpSendRequest(request,NULL,0,NULL,0,0,0) && WinHttpReceiveResponse(request,NULL)){
        D status=0,size=sizeof(status);
        if(WinHttpQueryHeaders(request,0x20000000u|19u,NULL,&status,&size,NULL) && status==200){
            char body[8193];D read=0,total=0;
            do{
                if(!WinHttpReadData(request,body+total,8192-total,&read))break;
                total+=read;body[total]=0;
                update=newer_release(body);
            }while(!update && read && total<8192);
        }
    }
    if(request)WinHttpCloseHandle(request);
    if(connection)WinHttpCloseHandle(connection);
    WinHttpCloseHandle(session);
    if(update && MessageBoxW(NULL,u"A newer SheetFit version is available. Open its GitHub download page?",
                             u"SheetFit Update",0x10124)==6)
        ShellExecuteW(NULL,u"open",u"https://github.com/samuellab334/SheetFit/releases/latest",NULL,NULL,1);
    return 0;
}
void check_for_update(void){
    void *thread=CreateThread(NULL,0,check_release,NULL,0,NULL);
    if(thread)CloseHandle(thread);
}