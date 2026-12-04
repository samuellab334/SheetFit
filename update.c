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
extern intptr_t SendMessageW(void *,D,uintptr_t,intptr_t);
extern D GetModuleFileNameW(void *,W *,D);
extern void *CreateFileW(const W *,D,D,void *,D,D,void *);
extern int WriteFile(void *,const void *,D,D *,void *);
extern int DeleteFileW(const W *);
extern int ReplaceFileW(const W *,const W *,const W *,D,void *,void *);
extern int MoveFileExW(const W *,const W *,D);
extern D GetFileAttributesW(const W *);
extern D GetLastError(void);
extern unsigned GetTempFileNameW(const W *,const W *,unsigned,W *);
extern long BCryptOpenAlgorithmProvider(void **,const W *,const W *,D);
extern long BCryptHash(void *,unsigned char *,D,unsigned char *,D,unsigned char *,D);
extern long BCryptCloseAlgorithmProvider(void *,D);

enum { PATH_CAPACITY=260, MAX_UPDATE_BYTES=16*1024*1024 };
static void *const invalid_handle=(void *)(intptr_t)-1;
static const W update_title[]=u"SheetFit Update";

typedef struct {const char *start,*end;} Json;
typedef struct {D size; W url[160]; unsigned char digest[32];} Asset;
typedef struct {W target[PATH_CAPACITY],stage[PATH_CAPACITY],backup[PATH_CAPACITY];} Update;
static Update *pending_update;

static const char *skip_space(const char *p){
    while(*p && *p<=' ')p++;
    return p;
}
static const char *json_end(const char *p,unsigned depth){
    p=skip_space(p);
    if(depth>24 || !*p)return NULL;
    if(*p=='"'){
        for(++p;*p;p++){
            if(*p=='"')return p+1;
            if(*p=='\\' && !*++p)return NULL;
        }
        return NULL;
    }
    if(*p=='{' || *p=='['){
        char close=*p=='{'?'}':']';
        p=skip_space(p+1);
        while(*p && *p!=close){
            if(*p==',' || *p==':')p++;
            else if(!(p=json_end(p,depth+1)))return NULL;
            p=skip_space(p);
        }
        return *p?p+1:NULL;
    }
    const char *start=p;
    while(*p>' ' && *p!=',' && *p!='}' && *p!=']' && *p!=':')p++;
    return p==start?NULL:p;
}
static int json_equals(Json value,const char *text){
    size_t length=strlen(text);
    return value.start && (size_t)(value.end-value.start)==length &&
        strncmp(value.start,text,length)==0;
}
static Json json_member(Json object,const char *name){
    if(!object.start || *object.start!='{')return (Json){0};
    for(const char *p=skip_space(object.start+1);p<object.end && *p=='"';){
        const char *key_end=json_end(p,0);
        if(!key_end)break;
        const char *colon=skip_space(key_end);
        if(*colon!=':')break;
        Json value={skip_space(colon+1),NULL};
        value.end=json_end(value.start,0);
        if(!value.end || value.end>=object.end)break;
        if(json_equals((Json){p+1,key_end-1},name))return value;
        p=skip_space(value.end);
        if(*p!=',')break;
        p=skip_space(p+1);
    }
    return (Json){0};
}
static int parse_version(Json tag){
    if(!tag.start || tag.end-tag.start<6 || tag.end-tag.start>20 || tag.start[0]!='"' || tag.start[1]!='v')return 0;
    const char *p=tag.start+2;
    long version[3]={0};
    for(unsigned i=0;i<3;i++){
        if(*p<'0' || *p>'9')return 0;
        char *end;
        version[i]=strtol(p,&end,10);
        if(end-p>5)return 0;
        if(end==tag.end-1 && *end=='"' && i>=1)
            return version[0]>SHEETFIT_MAJOR || (version[0]==SHEETFIT_MAJOR &&
                (version[1]>SHEETFIT_MINOR || (version[1]==SHEETFIT_MINOR && version[2]>0)));
        if(*end!='.')return 0;
        p=end+1;
    }
    return 0;
}
static int hex_digit(char c){
    if(c>='0' && c<='9')return c-'0';
    if(c>='a' && c<='f')return c-'a'+10;
    return -1;
}
static int parse_asset(const char *body,Asset *asset){
    const char *start=skip_space(body);
    Json release={start,json_end(start,0)};
    if(!release.end || !json_equals(json_member(release,"draft"),"false") ||
       !json_equals(json_member(release,"prerelease"),"false"))return 0;
    Json tag=json_member(release,"tag_name");
    if(!parse_version(tag))return 0;
    Json assets=json_member(release,"assets");
    if(!assets.start || *assets.start!='[')return 0;
    W *out=append(asset->url,u"/samuellab334/SheetFit/releases/download/");
    for(const char *p=tag.start+1;p<tag.end-1;p++)*out++=(W)*p;
    *append(out,u"/SheetFit.exe")=0;
    int found=0;
    for(const char *p=skip_space(assets.start+1);p<assets.end && *p=='{';){
        Json item={p,json_end(p,0)};
        if(!item.end || item.end>=assets.end)return 0;
        if(json_equals(json_member(item,"name"),"\"SheetFit.exe\"")){
            Json digest=json_member(item,"digest"),size=json_member(item,"size");
            if(found || !json_equals(json_member(item,"state"),"\"uploaded\"") ||
               !digest.start || digest.end-digest.start!=73 || strncmp(digest.start,"\"sha256:",8) ||
               !size.start || *size.start<'1' || *size.start>'9')return 0;
            char *end;
            long bytes=strtol(size.start,&end,10);
            if(end!=size.end || bytes<4096 || bytes>MAX_UPDATE_BYTES)return 0;
            asset->size=(D)bytes;
            for(unsigned i=0;i<32;i++){
                int high=hex_digit(digest.start[8+2*i]),low=hex_digit(digest.start[9+2*i]);
                if(high<0 || low<0)return 0;
                asset->digest[i]=(unsigned char)(high*16+low);
            }
            found=1;
        }
        p=skip_space(item.end);
        if(*p!=',')break;
        p=skip_space(p+1);
    }
    return found;
}
static D download(void *session,const W *host,const W *path,void *buffer,D capacity){
    void *connection=WinHttpConnect(session,host,443,0);
    if(!connection)return 0;
    void *request=WinHttpOpenRequest(connection,u"GET",path,NULL,NULL,NULL,0x00800000u);
    D total=0,status=0,size=sizeof(status);
    if(request && WinHttpSendRequest(request,NULL,0,NULL,0,0,0) && WinHttpReceiveResponse(request,NULL) &&
       WinHttpQueryHeaders(request,0x20000000u|19u,NULL,&status,&size,NULL) && status==200){
        while(total<capacity){
            D read=0;
            if(!WinHttpReadData(request,(char *)buffer+total,capacity-total,&read)){total=0;break;}
            if(!read)break;
            total+=read;
        }
    }
    if(request)WinHttpCloseHandle(request);
    WinHttpCloseHandle(connection);
    return total<capacity?total:0;
}
static int verify_asset(unsigned char *bytes,const Asset *asset){
    void *algorithm=NULL;
    unsigned char digest[32];
    if(BCryptOpenAlgorithmProvider(&algorithm,u"SHA256",NULL,0)!=0)return 0;
    long status=BCryptHash(algorithm,NULL,0,bytes,asset->size,digest,sizeof(digest));
    BCryptCloseAlgorithmProvider(algorithm,0);
    return status==0 && memcmp(digest,asset->digest,sizeof(digest))==0;
}
static int start_updated_app(const W *path){
    Startup startup={.size=sizeof(startup)};
    Process process={0};
    if(!CreateProcessW(path,NULL,NULL,NULL,0,0,NULL,NULL,&startup,&process))return 0;
    CloseHandle(process.thread);
    CloseHandle(process.process);
    return 1;
}
static int replace_and_restart(const Update *update){
    if(!DeleteFileW(update->backup) && GetLastError()!=2)return 0;
    if(!ReplaceFileW(update->target,update->stage,update->backup,0,NULL,NULL)){
        if(GetFileAttributesW(update->target)==0xffffffffu)
            MoveFileExW(update->backup,update->target,8);
        return 0;
    }
    if(start_updated_app(update->target))return 1;
    MoveFileExW(update->backup,update->target,1|8);
    return 0;
}
int install_sheetfit_update(void){
    Update *update=__atomic_exchange_n(&pending_update,NULL,__ATOMIC_ACQ_REL);
    return update && replace_and_restart(update);
}
static int stage_update(Update *update,const unsigned char *bytes,D size){
    W directory[PATH_CAPACITY];
    W *end=append(directory,update->target);
    while(end>directory && end[-1]!='\\')end--;
    if(end==directory)return 0;
    *end=0;
    if(!GetTempFileNameW(directory,u"SFT",0,update->stage))return 0;
    void *file=CreateFileW(update->stage,0x40000000u,0,NULL,5,0x80,NULL);
    if(file==invalid_handle)return 0;
    D written=0;
    int saved=WriteFile(file,bytes,size,&written,NULL) && written==size;
    CloseHandle(file);
    return saved;
}
static D check_release(void *window){
    void *session=WinHttpOpen(u"SheetFit",0,NULL,NULL,0);
    if(!session)return 0;
    WinHttpSetTimeouts(session,3000,3000,5000,5000);
    const D metadata_limit=64*1024;
    char *body=malloc(metadata_limit);
    D length=body?download(session,u"api.github.com",u"/repos/samuellab334/SheetFit/releases/latest",body,metadata_limit):0;
    Asset asset={0};
    if(length)body[length]=0;
    int available=length && parse_asset(body,&asset);
    free(body);
    if(!available || !SendMessageW(window,SHEETFIT_UPDATE_PROMPT,0,0)){
        WinHttpCloseHandle(session);
        return 0;
    }
    Update update={0};
    D target_length=GetModuleFileNameW(NULL,update.target,PATH_CAPACITY);
    W lock_path[PATH_CAPACITY];
    void *lock=invalid_handle;
    if(target_length>0 && target_length+20<PATH_CAPACITY){
        *append(append(lock_path,update.target),u".sheetfit-update")=0;
        *append(append(update.backup,update.target),u".sheetfit-previous")=0;
        lock=CreateFileW(lock_path,0x40010000u,0,NULL,4,0x04000080u,NULL);
    }
    unsigned char *bytes=lock!=invalid_handle?malloc(asset.size+1):NULL;
    int saved=bytes && download(session,u"github.com",asset.url,bytes,asset.size+1)==asset.size &&
        verify_asset(bytes,&asset) && stage_update(&update,bytes,asset.size);
    free(bytes);
    WinHttpCloseHandle(session);
    intptr_t installed=0;
    if(saved){
        __atomic_store_n(&pending_update,&update,__ATOMIC_RELEASE);
        installed=SendMessageW(window,SHEETFIT_UPDATE_INSTALL,0,0);
        __atomic_store_n(&pending_update,NULL,__ATOMIC_RELEASE);
    }
    if(update.stage[0])DeleteFileW(update.stage);
    if(lock!=invalid_handle)CloseHandle(lock);
    if(installed<0)
        MessageBoxW(window,u"SheetFit kept your open job. Reopen the app when you are ready to install the update.",update_title,0x1040);
    else if(!installed)
        MessageBoxW(window,u"SheetFit could not finish the update. Check your connection and that the app is in a folder you can write to.",update_title,0x1010);
    return 0;
}
void check_for_update(void *window){
    void *thread=CreateThread(NULL,0,check_release,window,0,NULL);
    if(thread)CloseHandle(thread);
}
