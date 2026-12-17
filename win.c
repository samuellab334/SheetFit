#include "nest.h"
#include "cam.h"
#include "sim.h"
#include "offline_send.h"
#include "stock_pdf.h"
#include "update.h"
#include "sim_render.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define snprintf _snprintf
extern int _snprintf(char *,size_t,const char *,...);

typedef uint16_t W;
#define U(s) ((const W *)u##s)
typedef void *H;
typedef uintptr_t WP;
typedef intptr_t LP;
typedef unsigned UINT;
typedef uint32_t DWORD;
typedef int BOOL;
typedef struct {int x,y;} XY;
typedef struct {int l,t,r,b;} Box;
typedef struct {H window; UINT message;WP w;LP l;DWORD time;XY pt;DWORD private_;} Msg;
typedef struct {H dc;BOOL erase;Box area;BOOL restore,update;char reserved[32];} Paint;
typedef struct {
    UINT size;H owner,instance;const W *filter;W *custom;DWORD customMax,filterIndex;W *file;
    DWORD fileMax;W *fileTitle;DWORD titleMax;const W *dir,*title;DWORD flags;
    uint16_t offset,extension;const W *defaultExt;LP customData;H hook;const W *template_;
    H reserved;DWORD reservedInt,flagsEx;
} FileDialog;
typedef LP (*WindowProc)(H,UINT,WP,LP);
typedef struct {
    UINT size,style;WindowProc proc;int clsExtra,winExtra;H instance,icon,cursor,background;
    const W *menu,*name;H smallIcon;
} WindowClass;
typedef struct {XY reserved,maxSize,maxPosition,minTrack,maxTrack;} MinMax;

extern H GetModuleHandleW(const W *);
extern void ExitProcess(UINT);
extern unsigned short RegisterClassExW(const WindowClass *);
extern H CreateWindowExW(DWORD,const W *,const W *,DWORD,int,int,int,int,H,H,H,void *);
extern LP DefWindowProcW(H,UINT,WP,LP);
extern BOOL ShowWindow(H,int);
extern BOOL UpdateWindow(H);
extern BOOL GetMessageW(Msg *,H,UINT,UINT);
extern BOOL TranslateMessage(const Msg *);
extern LP DispatchMessageW(const Msg *);
extern void PostQuitMessage(int);
extern H LoadCursorW(H,const W *);
extern H LoadIconW(H,const W *);
extern LP SendMessageW(H,UINT,WP,LP);
extern BOOL SetWindowTextW(H,const W *);
extern int GetWindowTextW(H,W *,int);
extern BOOL EnableWindow(H,BOOL);
extern BOOL MoveWindow(H,int,int,int,int,BOOL);
extern BOOL InvalidateRect(H,const Box *,BOOL);
extern BOOL GetClientRect(H,Box *);
extern H BeginPaint(H,Paint *);
extern BOOL EndPaint(H,const Paint *);
extern int FillRect(H,const Box *,H);
extern int MessageBoxW(H,const W *,const W *,UINT);
extern BOOL GetOpenFileNameW(FileDialog *);
extern BOOL GetSaveFileNameW(FileDialog *);
extern DWORD CommDlgExtendedError(void);
extern void DragAcceptFiles(H,BOOL);
extern UINT DragQueryFileW(H,UINT,W *,UINT);
extern void DragFinish(H);
extern H GetStockObject(int);
extern H CreateSolidBrush(DWORD);
extern H CreatePen(int,int,DWORD);
extern H SelectObject(H,H);
extern BOOL DeleteObject(H);
extern BOOL MoveToEx(H,int,int,XY *);
extern BOOL LineTo(H,int,int);
extern FILE *_wfopen(const W *,const W *);
extern int _wremove(const W *);

enum { ADD=100, PARTS, QTY, APPLY, REMOVE_PART, WIDTH, HEIGHT, MARGIN, GAP,
       ROTATE, LEGACY, SHEETS,
       RUN, PREV, NEXT, STOCK, SAVE, CAM_MATERIAL, CAM_STOCK, CAM_THROUGH, CAM_TOOL,
       CAM_STEP, CAM_SAVE, SIM_PLAY, SIM_RESTART, SIM_SPEED,
       SIM_VIEW, SIM_CLAMP, SIM_HEIGHT, SIM_CLEAR, SIM_SEND_OFFLINE, SIM_AMC_TEST, SIM_ROUTER,
       FLOW_PARTS, FLOW_NEST, FLOW_SIMULATE, FLOW_SEND, FLOW_NEXT, PRESS_BRAKE, CUTLIST_GROUP, FLOW_ORDER, ORDER_RUN, ORDER_EXPORT, ORDER_RESULTS };
enum { WM_DESTROY=2, WM_SIZE=5, WM_PAINT=15, WM_GETMINMAXINFO=36,
       WM_COMMAND=273, WM_DROPFILES=563, LB_ADDSTRING=384, LB_SETCURSEL=390,
       LB_GETCURSEL=392, LB_RESETCONTENT=388, EM_SETLIMITTEXT=197,
       BM_GETCHECK=240, BM_SETCHECK=241 };
#define VISIBLE 0x50000000u
#define TAB 0x00010000u
#define EDGE 0x00000200u
#define RGB(r,g,b) ((DWORD)((r)|((g)<<8)|((b)<<16)))
#define PATHSIZE 32768
static const W *title=U("SheetFit");
static H instance,mainwin,view,font,heading,brand,status,page_label,controls[ORDER_RESULTS+1];
static H paper_brush,field_brush;
static const DWORD ink=RGB(24,42,57),muted=RGB(78,101,119),paper=RGB(255,255,255);
static const DWORD field=RGB(241,246,249),accent=RGB(0,101,96);
extern H CreateFontW(int,int,int,int,int,DWORD,DWORD,DWORD,DWORD,DWORD,DWORD,DWORD,DWORD,const W *);
extern H GetFocus(void);
static Part parts[MAX_PARTS];
static W paths[MAX_PARTS][260], path[PATHSIZE];
static int part_count,sheet,valid,show_sheet;
static Settings setup;
static Nest nest;
static CamPlan cam;
static CamSettings cam_settings;
static CamMaterial selected_material;
static int cutlist_unknown_material;
static H cutlist_process;
static W cutlist_result[260];
enum { MAX_CUT_GROUPS=64 };
static const int group_fields[]={WIDTH,HEIGHT,MARGIN,GAP,CAM_STOCK,CAM_THROUGH,CAM_TOOL,CAM_STEP};
typedef struct {
    Part parts[MAX_PARTS];
    W paths[MAX_PARTS][260],input[8][48],name[128];
    Nest nest;
    Settings setup;
    CamMaterial material;
    int count,sheet,valid,unknown,rotate,legacy;
    double thickness;
    char stock_material;
} CutGroup;
static CutGroup *cut_groups[MAX_CUT_GROUPS];
static int cut_group_count,active_group=-1,restoring_group;
static H order_worker,order_title,order_note,order_bar;
static int order_return=FLOW_PARTS,order_count,order_cached;
static StockPdfRow length_order[64];
static int length_order_count;
static int order_group_index,order_progress_value,order_last_percent;
static struct { int sheets[2],laser; const char *error; Settings setup; } order[MAX_CUT_GROUPS];
static int cam_sheet=-1;
static CamSim simulation;
static SimImage sim_image;
static int sim_visible,sim_top,sim_playing,clamp_mode,clamp_drag,sim_speed=49,orbit_drag,zoom_drag;
static double sim_yaw=-.42,sim_elevation=.65;
static XY clamp_start,clamp_end;
static const DWORD simulation_toolbar=RGB(225,236,241);
static H simulation_toolbar_brush;
static H clamp_label,speed_label,camera_label,stage_heading,send_info;
static H parts_labels[2],nest_labels[6],cam_labels[4];
static int workflow=FLOW_PARTS;
static void workflow_controls(void);
static int64_t sim_tick,sim_frequency;
extern BOOL QueryPerformanceCounter(int64_t *);
extern BOOL QueryPerformanceFrequency(int64_t *);
static void position(int width,int height);
static void simulation_controls(void);
static void close_simulation(void);
static H worker,bar;
static Nest filled;
static int filling,stock_import,extras,stock_selected[MAX_PARTS],required_count;
extern H CreatePopupMenu(void);
extern BOOL AppendMenuW(H,UINT,WP,const W *);
extern BOOL DestroyMenu(H);
extern int TrackPopupMenu(H,UINT,int,int,int,H,const Box *);
extern BOOL GetWindowRect(H,Box *);
static int percent,last_percent,failed_part;
static const char *job_error;
extern H CreateThread(void *,size_t,DWORD (*)(void *),void *,DWORD,DWORD *);
extern DWORD WaitForSingleObject(H,DWORD);
extern BOOL CloseHandle(H);
extern WP SetTimer(H,WP,UINT,void *);
extern BOOL KillTimer(H,WP);
extern BOOL InitCommonControlsEx(const DWORD *);
static void progress(int value){__atomic_store_n(&percent,value,__ATOMIC_RELEASE);}
static DWORD calculate(void *unused){
    (void)unused;
    if(filling){filled=nest;job_error=fill_stock(parts,stock_selected,&setup,&filled,sheet);return 0;}
    job_error=pack(parts,part_count,&setup,&nest,&failed_part);
    return 0;
}

static size_t length(const W *s){size_t n=0;while(s[n])n++;return n;}
static void copy(W *out,const W *s,size_t capacity){
    size_t n=length(s);
    if(n>=capacity)n=capacity-1;
    memcpy(out,s,n*sizeof(W));out[n]=0;
}
static void append(W *out,const W *s,size_t capacity){
    size_t n=length(out);
    if(n<capacity)copy(out+n,s,capacity-n);
}
static void ascii(W *out,const char *s,size_t capacity){
    size_t n=0;
    while(s[n] && n+1<capacity){out[n]=(unsigned char)s[n];n++;}
    out[n]=0;
}
static void message(const char *s,int error){
    W wide[512];ascii(wide,s,512);
    SetWindowTextW(status,wide);
    if(error)MessageBoxW(mainwin,wide,title,0x30);
}
static void part_error(const W *file,const char *error){
    W wide[512],reason[256];
    ascii(reason,error,256);
    copy(wide,file,512);append(wide,U("\r\n"),512);append(wide,reason,512);
    SetWindowTextW(status,reason);
    MessageBoxW(mainwin,wide,title,0x30);
}
static H control(const W *cls,const W *s,int id,int x,int y,int w,int h,DWORD style,DWORD ex){
    H win=CreateWindowExW(ex,cls,s,VISIBLE|style,x,y,w,h,mainwin,(H)(intptr_t)id,instance,NULL);
    if(id)controls[id]=win;
    SendMessageW(win,48,(WP)font,1);
    return win;
}
static H label(const W *s,int x,int y,int w){
    return control(U("STATIC"),s,0,x,y,w,20,0,0);
}
static void button(const W *s,int id,int x,int y,int w){
    control(U("BUTTON"),s,id,x,y,w,28,TAB|0x0bu,0);
}
static void edit(const W *s,int id,int x,int y,int w){
    H e=control(U("EDIT"),s,id,x,y,w,25,TAB|0x80u,0);
    SendMessageW(e,EM_SETLIMITTEXT,18,0);
    SendMessageW(e,0xd3,3,8|(6<<16));
}
static void check(const W *s,int id,int x,int y,int w,int checked){
    H c=control(U("BUTTON"),s,id,x,y,w,23,TAB|3u,0);
    SendMessageW(c,BM_SETCHECK,(WP)checked,0);
}
static int selected(void){return (int)SendMessageW(controls[PARTS],LB_GETCURSEL,0,0);}
static int input(int id,double *value){
    W w[24];char s[24],*end;
    int n=GetWindowTextW(controls[id],w,24);
    if(n<=0)return 0;
    for(int i=0;i<n;i++){if(w[i]>127)return 0;s[i]=(char)w[i];}
    s[n]=0;
    *value=strtod(s,&end);
    return end!=s && !*end && isfinite(*value) && *value>=0 && *value<=100000;
}
static void synchronize(void){
    char s[128];W w[128];
    int i=selected();
    if(i>=0 && i<part_count){snprintf(s,sizeof(s),"%d",parts[i].qty);ascii(w,s,128);}
    else w[0]=0;
    SetWindowTextW(controls[QTY],w);
    EnableWindow(controls[QTY],i>=0);
    EnableWindow(controls[APPLY],i>=0);
    EnableWindow(controls[REMOVE_PART],i>=0);
}
static void part_list(int select){
    SendMessageW(controls[PARTS],LB_RESETCONTENT,0,0);
    for(int i=0;i<part_count;i++){
        char suffix[96];W text[360],w[96];
        snprintf(suffix,sizeof(suffix),"   x%d   [%.1f x %.1f]",parts[i].qty,parts[i].box.w,parts[i].box.h);
        ascii(w,suffix,96);
        copy(text,paths[i],360);append(text,w,360);
        SendMessageW(controls[PARTS],LB_ADDSTRING,0,(LP)text);
    }
    SendMessageW(controls[PARTS],LB_SETCURSEL,(WP)select,0);
    synchronize();
}
static double zoom=1,pan_x,pan_y;
static XY drag_from;
static int dragging;
static void reset_camera(void){zoom=1;pan_x=pan_y=0;}
static void update_preview(void){
    reset_camera();
    char s[120];W w[120];
    if(valid && show_sheet){
        int count=0;
        
        for(int i=0;i<nest.count;i++)if(nest.placed[i].sheet==sheet){
            count++;
        }
        Rect used=nest_bounds(&nest,sheet);
        snprintf(s,sizeof(s),"Sheet %d/%d | %d parts | Used box %.0f x %.0f mm",
                 sheet+1,nest.sheets,count,used.w,used.h);
    }else {
        int part=selected();
        if(part>=0 && part<part_count)
            snprintf(s,sizeof(s),"Part preview   |   %.2f x %.2f mm",parts[part].box.w,parts[part].box.h);
        else strcpy(s,"Use Add Parts to get started");
    }
    ascii(w,s,120);SetWindowTextW(page_label,w);
    if(sim_visible && (!valid || !show_sheet || cam_sheet!=sheet))close_simulation();
    workflow_controls();
    EnableWindow(controls[CAM_SAVE],valid && show_sheet && cam_sheet==sheet);
    EnableWindow(controls[SAVE],valid && show_sheet);EnableWindow(controls[STOCK],valid && show_sheet);
    EnableWindow(controls[PREV],valid && show_sheet && sheet>0);
    EnableWindow(controls[NEXT],valid && show_sheet && sheet+1<nest.sheets);
    InvalidateRect(view,NULL,1);
}
static void clear_cam(void){close_simulation();sim_free(&simulation);cam_free(&cam);cam_sheet=-1;}
static void dirty(void){clear_cam();valid=show_sheet=0;SendMessageW(controls[SHEETS],LB_RESETCONTENT,0,0);update_preview();}
static const W *basename(const W *filename){
    const W *name=filename;
    for(const W *p=filename;*p;p++)if(*p=='\\' || *p=='/')name=p+1;
    return name;
}
#include "press_brake.inc"
static void add_file(const W *filename){
    const W *name=basename(filename);
    if(part_count+extras==MAX_PARTS){message("Limit of 100 part files per job.",1);return;}
    FILE *f=_wfopen(filename,U("rb"));
    if(!f){part_error(name,"Could not open file.");return;}
    Part part;
    const char *error=load_dxf(f,&part);
    fclose(f);
    if(error){part_error(name,error);return;}
    if(stock_import){
        int id=MAX_PARTS-1-extras++;
        parts[id]=part;copy(paths[id],name,260);stock_selected[id]=1;return;
    }
    attach_drawing(&part,filename);
    parts[part_count]=part;
    copy(paths[part_count],name,260);
    part_count++;order_cached=0;
    part_list(part_count-1);
    dirty();
    message("DXF added. Set its quantity or run the nest.",0);
}
#include "parts_picker.inc"
extern DWORD GetTempPathW(DWORD,W *);
extern UINT GetTempFileNameW(const W *,const W *,UINT,W *);
extern BOOL RemoveDirectoryW(const W *);

static void start_cutlist(const W *source){
    if(part_count || extras || cut_group_count){message("Start with an empty Parts list before importing a cut-list group.",1);return;}
    W temp[260];
    DWORD size=GetTempPathW(260,temp);
    if(!size || size>=240 || !GetTempFileNameW(temp,U("SFC"),0,cutlist_result)){
        message("Could not reserve a temporary cut-list file.",1);return;
    }
    /* Use the temporary manifest for the UTF-16 path too. It never becomes
       executable script text or increases the command line length. */
    FILE *request=_wfopen(cutlist_result,U("wb"));
    size_t n=length(source);
    int written=request && fwrite(source,sizeof(W),n,request)==n;
    if(request && fclose(request))written=0;
    if(!written){_wremove(cutlist_result);message("Could not pass the project path to the importer.",1);return;}
    if(!SetTimer(mainwin,3,100,NULL)){
        _wremove(cutlist_result);message("Could not start cut-list import.",1);return;
    }
    cutlist_process=start_cutlist_import(cutlist_result);
    if(!cutlist_process){
        KillTimer(mainwin,3);_wremove(cutlist_result);message("Could not open the cut-list importer.",1);return;
    }
    EnableWindow(mainwin,0);
}
static void free_cut_group(CutGroup *group){
    for(int i=0;i<group->count;i++)free_part(&group->parts[i]);
    free(group);
}
static void load_cut_group(int index){
    if(index==active_group || index<0 || index>=cut_group_count)return;
    if(active_group>=0){
        CutGroup *old=cut_groups[active_group];
        memcpy(old->parts,parts,sizeof(old->parts));
        memcpy(old->paths,paths,sizeof(old->paths));
        old->count=part_count;old->sheet=sheet;old->valid=valid;old->nest=nest;old->setup=setup;
        old->material=selected_material;old->unknown=cutlist_unknown_material;
        old->rotate=(int)SendMessageW(controls[ROTATE],BM_GETCHECK,0,0);
        old->legacy=(int)SendMessageW(controls[LEGACY],BM_GETCHECK,0,0);
        for(unsigned i=0;i<sizeof(group_fields)/sizeof(*group_fields);i++)
            GetWindowTextW(controls[group_fields[i]],old->input[i],48);
    }
    clear_cam();
    active_group=index;
    CutGroup *group=cut_groups[index];
    memcpy(parts,group->parts,sizeof(group->parts));
    memcpy(paths,group->paths,sizeof(group->paths));
    part_count=group->count;
    group->count=0; /* The active group is owned by the live Parts list. */
    sheet=group->sheet;valid=group->valid;nest=group->nest;setup=group->setup;
    required_count=valid?nest.count:0;
    selected_material=group->material;cutlist_unknown_material=group->unknown;
    restoring_group=1;
    SendMessageW(controls[CAM_MATERIAL],0x14e,cutlist_unknown_material?(WP)-1:(WP)selected_material,0);
    for(unsigned i=0;i<sizeof(group_fields)/sizeof(*group_fields);i++)
        SetWindowTextW(controls[group_fields[i]],group->input[i]);
    SendMessageW(controls[ROTATE],BM_SETCHECK,group->rotate,0);
    SendMessageW(controls[LEGACY],BM_SETCHECK,group->legacy,0);
    restoring_group=0;
    if(workflow==FLOW_SIMULATE || workflow==FLOW_SEND)workflow=FLOW_NEST;
    show_sheet=valid && workflow==FLOW_NEST;
    SendMessageW(controls[SHEETS],LB_RESETCONTENT,0,0);
    if(valid){
        int counts[MAX_ITEMS]={0};
        for(int i=0;i<nest.count;i++)counts[nest.placed[i].sheet]++;
        for(int i=0;i<nest.sheets;i++){
            W wide[80];char row[80];
            snprintf(row,sizeof(row),"Sheet %d    |    %d parts",i+1,counts[i]);
            ascii(wide,row,80);SendMessageW(controls[SHEETS],LB_ADDSTRING,0,(LP)wide);
        }
        SendMessageW(controls[SHEETS],LB_SETCURSEL,sheet,0);
    }
    part_list(show_sheet?-1:part_count?0:-1);update_preview();
}
static void finish_cutlist(void){
    extern BOOL CloseHandle(H);
    CloseHandle(cutlist_process);cutlist_process=NULL;KillTimer(mainwin,3);EnableWindow(mainwin,1);
    FILE *manifest=_wfopen(cutlist_result,U("rb"));
    W folder[270];
    copy(folder,cutlist_result,270);append(folder,U(".parts"),270);
    char line[256],*end;
    int total_pieces=0,total_dxfs=0;
    const char *error=NULL;
    if(manifest && fgets(line,sizeof(line),manifest)){
        long groups=strtol(line,&end,10);
        if(groups<1 || groups>MAX_CUT_GROUPS || (*end!='\r' && *end!='\n'))
            error="Could not read the cut-list group count.";
        for(int group=0;!error && group<groups;group++){
            if(!fgets(line,sizeof(line),manifest)){error="The cut-list group is incomplete.";break;}
            long count=strtol(line,&end,10);
            double thickness=*end=='|'?strtod(end+1,&end):0;
            char material=*end=='|'?end[1]:0;
            if(count<1 || count>MAX_PARTS || !isfinite(thickness) || thickness<=0 ||
               (material!='A' && material!='P' && material!='S' && material!='X') || end[2]!='|'){
                error="Could not read the cut-list group.";break;
            }
            CutGroup *batch=calloc(1,sizeof(*batch));
            if(!batch){error="Out of memory importing cut-list groups.";break;}
            cut_groups[cut_group_count++]=batch;
            batch->material=material=='P'?CAM_FORM_PLY:CAM_ALUMINIUM;batch->unknown=material=='X' || material=='S';batch->thickness=thickness;batch->stock_material=material;
            char *label=end+3;
            label[strcspn(label,"\r\n")]=0;
            char text[128];
            snprintf(text,sizeof(text),"%.3g mm %.95s",thickness,label);ascii(batch->name,text,128);
            for(unsigned i=0;i<sizeof(group_fields)/sizeof(*group_fields);i++)
                GetWindowTextW(controls[group_fields[i]],batch->input[i],48);
            snprintf(text,sizeof(text),"%.3f",thickness);ascii(batch->input[4],text,48);
            snprintf(text,sizeof(text),"%.1f",cam_preset(batch->material).stepdown);ascii(batch->input[7],text,48);
            batch->rotate=(int)SendMessageW(controls[ROTATE],BM_GETCHECK,0,0);
            batch->legacy=(int)SendMessageW(controls[LEGACY],BM_GETCHECK,0,0);
            int pieces=0;
            for(int i=0;i<count;i++){
                if(!fgets(line,sizeof(line),manifest)){error="The cut-list result is incomplete.";break;}
                long qty=strtol(line,&end,10);
                char *name=*end=='|'?end+1:end;
                size_t n=0;
                for(;name[n];n++){
                    char c=name[n];
                    if((c>='0' && c<='9') || (c>='A' && c<='Z') || (c>='a' && c<='z') || c=='-' || c=='_')continue;
                    break;
                }
                if(*end!='|' || !n || n>80 || (name[n]!='\r' && name[n]!='\n')){
                    error="The cut-list result has an invalid part number.";continue;
                }
                name[n]=0;
                W filename[90],full[380];
                ascii(filename,name,90);append(filename,U(".dxf"),90);
                copy(full,folder,380);append(full,U("\\"),380);append(full,filename,380);
                if(qty<1 || qty>MAX_ITEMS-pieces)error="A cut-list group exceeds the quantity limit.";
                if(!error){
                    FILE *dxf=_wfopen(full,U("rb"));
                    if(!dxf)error="Could not open an imported DXF.";
                    else{
                        Part part;
                        error=load_dxf(dxf,&part);fclose(dxf);
                        if(!error){
                            attach_drawing(&part,full);
                            part.qty=(int)qty;pieces+=part.qty;
                            batch->parts[batch->count]=part;
                            copy(batch->paths[batch->count++],filename,260);
                        }
                    }
                }
                remove_drawing_copy(full);_wremove(full);
            }
            total_dxfs+=batch->count;total_pieces+=pieces;
        }
        if(!error && fgets(line,sizeof(line),manifest)){
            long count=line[0]=='L' && line[1]=='|'?strtol(line+2,&end,10):-1;
            if(count<0 || count>64 || (*end!='\n' && *end!='\r'))error="Invalid assembly length summary.";
            for(int i=0;!error && i<count;i++){
                if(!fgets(line,sizeof(line),manifest)){error="Incomplete assembly length summary.";break;}
                line[strcspn(line,"\r\n")]=0;
                const int columns[]={3,2,4,0,1};
                char *value=line;
                for(int col=0;col<5;col++){
                    size_t n=strcspn(value,"|");
                    if(!n || n>=sizeof(length_order[i].cell[0]) || (col<4 && value[n]!='|')){
                        error="Invalid assembly length summary row.";break;
                    }
                    char *next=value+n+1;
                    value[n]=0;strcpy(length_order[i].cell[columns[col]],value);value=next;
                }
                if(!error){
                    if(!strcmp(length_order[i].cell[2],"0")){
                        strcpy(length_order[i].cell[2],"-");
                        strcpy(length_order[i].cell[4],"Review");
                    }
                    length_order_count++;
                }
            }
        }
        /* Remaining records can still name temporary copies after a DXF error. */
        if(error)while(fgets(line,sizeof(line),manifest)){
            strtol(line,&end,10);
            if(*end!='|')continue;
            char *name=end+1;
            size_t n=strspn(name,"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-");
            if(!n || n>80 || (name[n]!='\r' && name[n]!='\n'))continue;
            name[n]=0;
            W filename[90],full[380];
            ascii(filename,name,90);append(filename,U(".dxf"),90);
            copy(full,folder,380);append(full,U("\\"),380);append(full,filename,380);remove_drawing_copy(full);_wremove(full);
        }
    }
    if(manifest)fclose(manifest);
    _wremove(cutlist_result);RemoveDirectoryW(folder);
    if(error){
        for(int i=0;i<cut_group_count;i++)free_cut_group(cut_groups[i]);
        cut_group_count=0;length_order_count=0;message(error,1);return;
    }
    if(!cut_group_count)return;
    order_cached=0;
    for(int i=0;i<cut_group_count;i++)SendMessageW(controls[CUTLIST_GROUP],0x143,0,(LP)cut_groups[i]->name);
    SendMessageW(controls[CUTLIST_GROUP],0x14e,0,0);
    load_cut_group(0);
    char status_text[128];
    snprintf(status_text,sizeof(status_text),"Imported %d DXFs and %d pieces across %d material groups.",
             total_dxfs,total_pieces,cut_group_count?cut_group_count:1);
    message(status_text,0);
}
static int apply_qty(void){
    int i=selected();
    if(i<0)return 1;
    double qty;
    if(!input(QTY,&qty) || qty<1 || qty>MAX_ITEMS || qty!=(int)qty){
        message("Enter a whole quantity from 1 to 2,000.",1);return 0;
    }
    if(parts[i].qty!=(int)qty){
        parts[i].qty=(int)qty;order_cached=0;part_list(i);dirty();
    }
    return 1;
}
static void remove_part(void){
    int i=selected();
    if(i<0)return;
    free_part(&parts[i]);
    part_count--;order_cached=0;
    if(!part_count)cutlist_unknown_material=0;
    if(i<part_count){
        memmove(&parts[i],&parts[i+1],(size_t)(part_count-i)*sizeof(Part));
        memmove(&paths[i],&paths[i+1],(size_t)(part_count-i)*sizeof(paths[0]));
    }
    memset(stock_selected,0,sizeof(stock_selected));
    part_list(part_count?(i<part_count?i:part_count-1):-1);
    dirty();
}
static void start_worker(void){
    setup.progress=progress;
    progress(0);last_percent=-1;
    if(sim_visible)close_simulation();
    if(!SetTimer(mainwin,1,65,NULL)){message("Could not start nesting progress updates.",1);return;}
    worker=CreateThread(NULL,2*1024*1024,calculate,NULL,0,NULL);
    if(!worker){KillTimer(mainwin,1);message("Windows could not start the nesting task.",1);return;}
    for(int id=ADD;id<=CUTLIST_GROUP;id++)EnableWindow(controls[id],0);
    DragAcceptFiles(mainwin,0);
    SendMessageW(bar,1026,0,0);ShowWindow(bar,5);
    SetWindowTextW(controls[RUN],filling?U("Filling sheet..."):U("Nesting..."));
    SetWindowTextW(controls[FLOW_NEXT],filling?U("Filling sheet..."):U("Nesting..."));
    message(filling?"Placing extra stock parts on the selected sheet...":"Preparing part rotations...",0);
}
static void run(void){
    if(!apply_qty())return;
    if(!input(WIDTH,&setup.width) || !input(HEIGHT,&setup.height) ||
       !input(MARGIN,&setup.margin) || !input(GAP,&setup.gap)){
        message("Check all sheet and clearance fields. Use millimetres and a decimal point.",1);return;
    }
    setup.rotate=SendMessageW(controls[ROTATE],BM_GETCHECK,0,0)==1;
    dirty();
    filling=0;start_worker();
}
static void choose_stock(void){
    if(!valid || !show_sheet)return;
    Box button_rect;
    GetWindowRect(controls[STOCK],&button_rect);
    for(;;){
        H menu=CreatePopupMenu();
        if(!menu)return;
        int any=0,counts[MAX_PARTS]={0};
        for(int j=required_count;j<nest.count;j++)if(nest.placed[j].sheet==sheet)counts[nest.placed[j].part]++;
        for(int i=0;i<MAX_PARTS;i++)if(i<part_count || i>=MAX_PARTS-extras){
            W caption[340];copy(caption,paths[i],340);
            if(counts[i]){
                char buf[64];W suffix[64];snprintf(buf,64,"    (+%d stock)",counts[i]);
                ascii(suffix,buf,64);append(caption,suffix,340);
            }
            AppendMenuW(menu,stock_selected[i]?8:0,1000+i,caption);any|=stock_selected[i];
        }
        AppendMenuW(menu,0x800,0,NULL);
        AppendMenuW(menu,0,1,U("Import stock DXFs..."));
        AppendMenuW(menu,any?0:1,2,U("Fill selected sheet"));
        int cmd=TrackPopupMenu(menu,0x102,button_rect.l,button_rect.b,0,mainwin,NULL);
        DestroyMenu(menu);
        if(!cmd)return;
        if(cmd>=1000 && cmd<1000+MAX_PARTS){stock_selected[cmd-1000]^=1;continue;}
        if(cmd==1){stock_import=1;open_file();stock_import=0;continue;}
        if(cmd==2){filling=1;start_worker();if(!worker)filling=0;return;}
    }
}
static void finish_job(void){
    KillTimer(mainwin,1);CloseHandle(worker);worker=NULL;
    ShowWindow(bar,0);SetWindowTextW(controls[RUN],U("Run Nest"));
    DragAcceptFiles(mainwin,1);
    for(int id=ADD;id<=CUTLIST_GROUP;id++)EnableWindow(controls[id],1);
    synchronize();
    const char *err=job_error;
    int bad=failed_part;
    int was_fill=filling,added=0;
    filling=0;
    if(was_fill && err){update_preview();message(err,1);return;}
    if(was_fill){clear_cam();added=filled.count-nest.count;nest=filled;}
    if(err){
        dirty();
        if(bad>=0)part_error(paths[bad],err);else message(err,1);
        return;
    }
    valid=show_sheet=1;if(!was_fill){sheet=0;required_count=nest.count;}
    SendMessageW(controls[PARTS],LB_SETCURSEL,(WP)-1,0);synchronize();
    SendMessageW(controls[SHEETS],LB_RESETCONTENT,0,0);
    int quantities[MAX_ITEMS]={0},stock_qty[MAX_ITEMS]={0};
    for(int i=required_count;i<nest.count;i++)stock_qty[nest.placed[i].sheet]++;
    for(int i=0;i<nest.count;i++)quantities[nest.placed[i].sheet]++;
    for(int i=0;i<nest.sheets;i++){
        char row[80];W caption[80];
        snprintf(row,sizeof(row),"Sheet %d    |    %d parts",i+1,quantities[i]);
        if(stock_qty[i])snprintf(row,sizeof(row),"Sheet %d    |    %d job + %d stock",i+1,quantities[i]-stock_qty[i],stock_qty[i]);
        ascii(caption,row,80);SendMessageW(controls[SHEETS],LB_ADDSTRING,0,(LP)caption);
    }
    SendMessageW(controls[SHEETS],LB_SETCURSEL,sheet,0);update_preview();
    if(was_fill){char result[160];snprintf(result,sizeof(result),"Sheet %d: added %d stock parts.%s",sheet+1,added,nest.count==MAX_ITEMS?" Job limit of 2,000 placements reached.":"");message(result,0);return;}
    message("Nest ready. Choose Simulate to review the toolpath, or save the sheet DXF.",0);
}
static int prepare_cam(void){
    if(!valid || !show_sheet)return 0;
    clear_cam();
    if(cutlist_unknown_material){message("This cut-list material has no CAM preset. Choose the intended preset in Nest before simulating.",1);return 0;}
    cam_settings.material=selected_material;
    if(!input(CAM_STOCK,&cam_settings.stock) || !input(CAM_THROUGH,&cam_settings.breakthrough) ||
       !input(CAM_TOOL,&cam_settings.diameter) || !input(CAM_STEP,&cam_settings.stepdown)){
        update_preview();message("Enter CAM dimensions in millimetres.",1);return 0;
    }
    const char *error=cam_plan(parts,&nest,sheet,&setup,&cam_settings,&cam);
    if(error){update_preview();message(error,1);return 0;}
    cam_sheet=sheet;update_preview();
    return 1;
}
static void save_sheet(int cnc){
    if(!valid)return;
    if(cnc){
        if(cam_sheet!=sheet || !show_sheet)return;
        W review[850],ramp_review[120];
        char ramp_text[120];
        CamPreset preset=cam_preset(cam_settings.material);
        copy(review,U("Test NC for MultiCam ToolPath. XY zero is the sheet's lower-left corner and Z zero is stock top.\r\n"
            "Small holes use through-pocket clearing. Other profiles use tabs. Etch layers are omitted.\r\n"),850);
        snprintf(ramp_text,sizeof(ramp_text),"%d RPM | Feed %d | Plunge %d | Ramp %d mm/min\r\nFinal depth Z %.2f mm\r\n\r\n",
                 preset.rpm,preset.cut,preset.plunge,preset.ramp,-cam_settings.stock-cam_settings.breakthrough);
        ascii(ramp_review,ramp_text,120);
        append(review,ramp_review,850);
        if(cam.border_intrusion)
            append(review,U("The cutter enters the nesting border. Verify clearance from clamps.\r\n\r\n"),850);
        if(simulation.collision)
            append(review,U("Simulation stopped on a modeled clamp collision. Correct the setup before cutting.\r\n\r\n"),850);
        append(review,U("Verify in ToolPath and dry-run clear of the sheet and clamps before cutting. Save the test file?"),850);
        if(MessageBoxW(mainwin,review,U("Save CAM preview"),0x134)!=6)return;
    }
    char s[48];
    if(active_group>=0)snprintf(s,sizeof(s),cnc?"SF%02d%03d.cnc":"Group_%02d_Sheet_%03d.dxf",active_group+1,sheet+1);
    else snprintf(s,sizeof(s),cnc?"SF%03d.cnc":"Router_Sheet_%03d.dxf",sheet+1);
    ascii(path,s,PATHSIZE);
    FileDialog d={0};
    d.size=sizeof(d);d.owner=mainwin;d.filter=cnc?U("MultiCam NC file\0*.cnc\0"):U("DXF drawing\0*.dxf\0");
    d.file=path;d.fileMax=PATHSIZE;d.flags=0x0008080e;d.defaultExt=cnc?U("cnc"):U("dxf");
    if(!GetSaveFileNameW(&d)){
        if(CommDlgExtendedError())message("Windows could not open the save dialog.",1);
        return;
    }
    // Prepare the whole drawing in an adjacent temporary file before replacing anything.
    static W temp[PATHSIZE+4];
    copy(temp,path,PATHSIZE+4);
    append(temp,U(".tmp"),PATHSIZE+4);
    extern H CreateFileW(const W *,DWORD,DWORD,void *,DWORD,DWORD,H);
    extern BOOL CloseHandle(H);
    extern BOOL MoveFileExW(const W *,const W *,DWORD);
    H reservation=CreateFileW(temp,0x40000000u,0,NULL,1,0x80,NULL);
    if(reservation==(H)(intptr_t)-1){message("Could not reserve a temporary export beside the chosen file.",1);return;}
    CloseHandle(reservation);
    FILE *f=_wfopen(temp,U("wb"));
    if(!f){_wremove(temp);message("Could not open the temporary export.",1);return;}
    int legacy=SendMessageW(controls[LEGACY],BM_GETCHECK,0,0)==1;
    int ok=cnc?cam_write(f,&cam,&cam_settings):write_dxf(f,parts,&nest,sheet,legacy);
    if(fclose(f)!=0)ok=0;
    if(!ok || !MoveFileExW(temp,path,1|8)){
        _wremove(temp);message("The export could not be saved. Check the destination and free space.",1);return;
    }
    message(cnc?"Test NC saved. Verify the exported file in ToolPath.":
            "Sheet DXF saved. Only part geometry and its layers were exported.",0);
}

static double scale;
static int left,bottom;
static int px(double x){return left+(int)(x*scale+0.5);}
static int py(double y){return bottom-(int)(y*scale+0.5);}
static void fill(H dc,Box b,DWORD color){
    H brush=CreateSolidBrush(color);
    if(brush){FillRect(dc,&b,brush);DeleteObject(brush);}
}
static DWORD part_colour(int index){
    double hue=2.39996323*index+2.7;
    int r=(int)(173+82*cos(hue)),g=(int)(173+82*cos(hue-2.0944)),b=(int)(173+82*cos(hue+2.0944));
    return RGB(r,g,b);
}
typedef struct {UINT type,id,item,action,state;H window,dc;Box r;WP data;} DrawItem;
typedef struct {UINT type,id,item,width,height;WP data;} MeasureItem;
extern DWORD GetSysColor(int);
extern DWORD SetTextColor(H,DWORD);
extern int SetBkMode(H,int);
extern DWORD SetBkColor(H,DWORD);
extern BOOL DrawFocusRect(H,const Box *);
extern int DrawTextW(H,const W *,int,Box *,UINT);
static void draw_part_row(const DrawItem *row){
    int active=(row->state&1)!=0;
    DWORD background=active?RGB(218,240,237):(row->item%2==0?field:paper);
    fill(row->dc,row->r,background);
    if(row->item!=UINT32_MAX){
        int x=row->r.l+5,y=(row->r.t+row->r.b)/2-6;
        if(row->id==PARTS && row->item<(UINT)part_count){
            fill(row->dc,(Box){x,y,x+13,y+13},RGB(48,58,70));
            fill(row->dc,(Box){x+1,y+1,x+12,y+12},part_colour((int)row->item));
        }else if(active)fill(row->dc,(Box){x,y,x+3,y+13},accent);
        W text[512];
        LP n=SendMessageW(row->window,0x18a,row->item,0);
        if(n>=0 && n<512 && SendMessageW(row->window,0x189,row->item,(LP)text)>=0){
            Box bounds=row->r;bounds.l=x+19;
            DWORD old=SetTextColor(row->dc,(row->state&4)?muted:ink);
            int mode=SetBkMode(row->dc,1);
            DrawTextW(row->dc,text,-1,&bounds,0x8024|0x800);
            SetBkMode(row->dc,mode);SetTextColor(row->dc,old);
        }
    }
    if(row->state&16)DrawFocusRect(row->dc,&row->r);
}
static void draw_action(const DrawItem *row){
    int primary=row->id==FLOW_NEXT || row->id==(UINT)workflow || row->id==SIM_ROUTER || row->id==ORDER_RUN;
    int disabled=(row->state&4)!=0,pressed=(row->state&1)!=0;
    DWORD bg=disabled?field:primary?(pressed?RGB(0,78,74):accent):
        pressed?RGB(216,228,235):RGB(232,240,245);
    fill(row->dc,row->r,bg);
    Box r=row->r;
    if(!primary || disabled)
        fill(row->dc,(Box){r.l,r.b-1,r.r,r.b},RGB(206,221,230));
    W text[96];
    GetWindowTextW(row->window,text,96);
    DWORD prior=SetTextColor(row->dc,disabled?muted:primary?paper:ink);
    int mode=SetBkMode(row->dc,1);
    DrawTextW(row->dc,text,-1,&r,0x825);
    SetBkMode(row->dc,mode);SetTextColor(row->dc,prior);
    if(GetFocus()==row->window){
        Box focus={r.l+3,r.t+3,r.r-3,r.b-3};
        DrawFocusRect(row->dc,&focus);
    }
}
static void segment(H dc,Point a,Point b){
    MoveToEx(dc,px(a.x),py(a.y),NULL);
    LineTo(dc,px(b.x),py(b.y));
}
static int etch(const char *layer){
    for(const char *p=layer;*p;p++)
        if((p[0]=='E'||p[0]=='e') && (p[1]=='T'||p[1]=='t') &&
           (p[2]=='C'||p[2]=='c') && (p[3]=='H'||p[3]=='h'))return 1;
    return 0;
}
static void dotted_edge(H dc,int fixed,int start,int end,int horizontal,Box viewbox,H *brush){
    int axis=horizontal?viewbox.r:viewbox.b;
    int cross=horizontal?viewbox.b:viewbox.r;
    if(fixed<0 || fixed>=cross || end<0 || start>=axis)return;
    int skip=start<0?(-start)/6:0;
    for(int k=skip;start+6*k<=end && start+6*k<axis;k++){
        int at=start+6*k,stop=at+3<end+1?at+3:end+1;
        Box mark=horizontal?(Box){at,fixed,stop,fixed+2}:(Box){fixed,at,fixed+2,stop};
        FillRect(dc,&mark,brush[k%2]);
    }
}
static void draw_border(H dc,Box area,double width,double height){
    double m=setup.margin;
    int x0=px(m),x1=px(width-m),y0=py(height-m),y1=py(m);
    H brushes[]={CreateSolidBrush(RGB(255,76,84)),CreateSolidBrush(RGB(62,151,255))};
    dotted_edge(dc,y0,x0,x1,1,area,brushes);dotted_edge(dc,y1,x0,x1,1,area,brushes);
    dotted_edge(dc,x0,y0,y1,0,area,brushes);dotted_edge(dc,x1,y0,y1,0,area,brushes);
    DeleteObject(brushes[0]);DeleteObject(brushes[1]);
}
#include "sim_view.inc"
static void draw(H dc,Box area){
    if(sim_visible){draw_sim(dc,area);return;}
    fill(dc,area,RGB(31,40,51));
    int part=selected();
    if(!(valid && show_sheet) && (part<0 || part>=part_count))return;
    double width=(valid && show_sheet)?setup.width:parts[part].box.w;
    double height=(valid && show_sheet)?setup.height:parts[part].box.h;
    double sx=(area.r-32)/width,sy=(area.b-32)/height;
    scale=(sx<sy?sx:sy)*zoom;
    if(scale<=0)return;
    left=(int)((area.r-width*scale)*0.5+pan_x);bottom=(int)((area.b+height*scale)*0.5+pan_y);
    if((valid && show_sheet)){
        fill(dc,(Box){left,py(height),px(width)+1,bottom+1},RGB(85,105,120));
        fill(dc,(Box){px(setup.margin),py(height-setup.margin),px(width-setup.margin)+1,py(setup.margin)+1},RGB(20,29,40));
        draw_border(dc,area,width,height);
    }else fill(dc,area,RGB(20,29,40));
    Placement single={.part=part};
    H pens[MAX_PARTS+1]={0};
    for(int k=0;k<MAX_PARTS;k++)if(k<part_count || k>=MAX_PARTS-extras){
        pens[k]=CreatePen(0,2,part_colour(k));
    }
    pens[MAX_PARTS]=CreatePen(0,1,RGB(255,166,49));
    H old=SelectObject(dc,pens[0]);
    for(int i=0;i<((valid && show_sheet)?nest.count:1);i++){
        const Placement *pos=(valid && show_sheet)?&nest.placed[i]:&single;
        if((valid && show_sheet) && pos->sheet!=sheet)continue;
        const Part *p=&parts[pos->part];
        for(int j=0;j<p->count;j++){
            const Entity *e=&p->e[j];
            SelectObject(dc,pens[etch(e->layer)?MAX_PARTS:pos->part]);
            Point a=transform(e->a,p,pos);
            if(e->type=='L'){segment(dc,a,transform(e->b,p,pos));continue;}
            double start=(e->start+pos->degrees)*0.0174532925199433;
            double sweep=arc_sweep(e);
            int divisions=(int)(sweep/6)+1;
            Point previous={a.x+e->radius*cos(start),a.y+e->radius*sin(start)};
            for(int k=1;k<=divisions;k++){
                double t=start+sweep*0.0174532925199433*k/divisions;
                Point next={a.x+e->radius*cos(t),a.y+e->radius*sin(t)};
                segment(dc,previous,next);previous=next;
            }
        }
    }
    if(valid && show_sheet && cam_sheet==sheet){
        H cut=CreatePen(0,1,RGB(238,250,255)),tab=CreatePen(0,3,RGB(255,226,63));
        for(int j=0;j<cam.count;j++){
            const CamLoop *l=&cam.loops[j];
            SelectObject(dc,cut);
            Point previous=l->cut[0];
            for(int k=0;k<l->clearing_count;k++){
                segment(dc,previous,l->clearing[k]);previous=l->clearing[k];
            }
            if(l->clearing_count)segment(dc,previous,l->cut[0]);
            double at=0;
            for(int i=0;i<l->count;i++){
                Point a=l->cut[i],b=l->cut[(i+1)%l->count];
                SelectObject(dc,cut);segment(dc,a,b);
                double dx=b.x-a.x,dy=b.y-a.y,span=sqrt(dx*dx+dy*dy);
                if(span>0)for(int k=0;k<cam_tab_count(l);k++){
                    double center=cam_tab_center(l,k);
                    double lo=center-l->tab_span/2-at,hi=center+l->tab_span/2-at;
                    if(lo<0)lo=0;
                    if(hi>span)hi=span;
                    if(hi>lo){
                        SelectObject(dc,tab);
                        segment(dc,(Point){a.x+dx*lo/span,a.y+dy*lo/span},
                                   (Point){a.x+dx*hi/span,a.y+dy*hi/span});
                    }
                }
                at+=span;
            }
        }
        SelectObject(dc,old);DeleteObject(cut);DeleteObject(tab);
    }
    SelectObject(dc,old);
    for(int k=0;k<MAX_PARTS;k++)if(pens[k])DeleteObject(pens[k]);
    DeleteObject(pens[MAX_PARTS]);
}
extern BOOL ScreenToClient(H,XY *);
extern H SetCapture(H);
extern H SetFocus(H);
extern BOOL ReleaseCapture(void);
static double limit_pan(double v){return v>1000000?1000000:v< -1000000?-1000000:v;}
static void zoom_at(Box r,XY p,int delta){
    double next=zoom*pow(1.25,delta/120.0);
    if(next<1)next=1;
    if(next>64)next=64;
    if(next==1){reset_camera();return;}
    double factor=next/zoom;
    pan_x=limit_pan((p.x-r.r*.5)*(1-factor)+pan_x*factor);
    pan_y=limit_pan((p.y-r.b*.5)*(1-factor)+pan_y*factor);
    zoom=next;
}
static int wheel(WP w,LP l){
    XY p={(int16_t)l,(int16_t)(l>>16)};Box r;
    if(!view || !ScreenToClient(view,&p) || !GetClientRect(view,&r) ||
       p.x<0 || p.x>=r.r || p.y<0 || p.y>=r.b)return 0;
    zoom_at(r,p,(int16_t)(w>>16));InvalidateRect(view,NULL,0);return 1;
}
static double playback_speed(void){return pow(500,sim_speed/100.0);}
static void simulation_controls(void){
    int review=workflow==FLOW_SIMULATE && sim_visible;
    for(int id=SIM_PLAY;id<SIM_ROUTER;id++)ShowWindow(controls[id],review?5:0);
    EnableWindow(controls[SIM_SEND_OFFLINE],sim_visible && simulation.count>=2);
    EnableWindow(controls[SIM_AMC_TEST],sim_visible && simulation.count>=2);
    EnableWindow(controls[SIM_ROUTER],sim_visible && simulation.count>=2 && cam_settings.material==CAM_ALUMINIUM);
    ShowWindow(clamp_label,review?5:0);
    ShowWindow(speed_label,review?5:0);
    if(workflow==FLOW_NEST){
        CamPreset preset=cam_preset(selected_material);
        char text[140];W details[140];
        snprintf(text,sizeof(text),"%d RPM  |  Cut %d  |  Plunge %d  |  Ramp %d mm/min",
                 preset.rpm,preset.cut,preset.plunge,preset.ramp);
        ascii(details,text,140);SetWindowTextW(camera_label,details);
    }else if(workflow==PRESS_BRAKE){
        SetWindowTextW(camera_label,U("Double-click a part to open its bend simulation"));
    }else SetWindowTextW(camera_label,!sim_visible?U("Scroll to zoom / Middle drag to pan"):
        U("Scroll to zoom / Middle to pan / Shift + middle to orbit"));
    SetWindowTextW(controls[SIM_PLAY],sim_playing?U("Pause"):U("Play"));
    SetWindowTextW(controls[SIM_VIEW],sim_top?U("3D view"):U("Top view"));
    SetWindowTextW(controls[SIM_CLAMP],clamp_mode?U("Cancel"):U("Add clamp"));
    EnableWindow(controls[SIM_PLAY],!clamp_mode && !simulation.collision && simulation.next<simulation.count);
    W speed[24];char text[24];
    double rate=playback_speed();
    snprintf(text,sizeof(text),rate<10?"%.1fx":"%.0fx",rate);ascii(speed,text,24);
    SetWindowTextW(speed_label,speed);
}
static void pause_simulation(void){
    if(sim_playing){KillTimer(mainwin,2);sim_playing=0;}
}
static void close_simulation(void){
    if(!sim_visible)return;
    pause_simulation();
    sim_image_free(&sim_image);
    if(clamp_drag || dragging)ReleaseCapture();
    sim_visible=clamp_mode=clamp_drag=0;
    simulation_controls();
    Box box;GetClientRect(mainwin,&box);position(box.r,box.b);
    InvalidateRect(view,NULL,1);
}
static void simulation_status(void){
    char text[240];
    CamSim *s=&simulation;
    if(s->collision){
        snprintf(text,sizeof(text),"Clamp %d collision at X %.2f  Y %.2f  Z %.2f mm. Playback stopped.",
                 s->collision,s->current.x,s->current.y,s->current.z);
    }else if(clamp_mode){
        snprintf(text,sizeof(text),"Drag a rectangle for the clamp footprint in top view. Height is measured above stock.");
    }else{
        int percent=s->next>=s->count?100:s->duration>0?(int)(100*s->elapsed/s->duration):0;
        if(percent>99 && s->next<s->count)percent=99;
        snprintf(text,sizeof(text),
                 "Progress %d%%   |   Cutter Z %+.2f mm   |   Clamps %d%s",
                 percent,s->current.z,s->clamp_count,cam.border_intrusion?"   |   Cutter enters the sheet border":"");
    }
    message(text,0);
}
static void open_simulation(void){
    if(sim_visible)return;
    if(!valid || !show_sheet)return;
    if(cam_sheet!=sheet && !prepare_cam())return;
    if(!simulation.count && !sim_build(&simulation,&cam,&cam_settings,setup.width,setup.height)){
        message("Could not prepare the simulation. Try a smaller sheet.",1);return;
    }
    sim_top=0;sim_visible=1;sim_yaw=-.42;sim_elevation=.65;reset_camera();simulation_controls();
    Box box;GetClientRect(mainwin,&box);position(box.r,box.b);
    simulation_status();InvalidateRect(view,NULL,1);
}
static int has_current_simulation(void){
    return valid && cam_sheet==sheet && simulation.count>=2;
}
static void workflow_controls(void){
    if(!controls[FLOW_NEXT])return;
    int parts=workflow==FLOW_PARTS,nesting=workflow==FLOW_NEST,sending=workflow==FLOW_SEND;
    int ordering=workflow==FLOW_ORDER,brake=workflow==PRESS_BRAKE;
    if(workflow>=FLOW_SIMULATE && workflow<=FLOW_SEND && !valid){workflow=FLOW_NEST;workflow_controls();return;}
    for(int id=QTY;id<=REMOVE_PART;id++)ShowWindow(controls[id],parts?5:0);
    ShowWindow(controls[ADD],parts || brake?5:0);
    ShowWindow(controls[PARTS],parts || brake?5:0);
    EnableWindow(controls[PRESS_BRAKE],!worker && !order_worker);
    ShowWindow(controls[CUTLIST_GROUP],cut_group_count>1 && !ordering?5:0);
    ShowWindow(controls[ORDER_RUN],ordering?5:0);
    ShowWindow(controls[ORDER_EXPORT],ordering?5:0);
    EnableWindow(controls[ORDER_EXPORT],order_cached && !order_worker);
    ShowWindow(controls[ORDER_RESULTS],ordering?5:0);
    ShowWindow(order_title,ordering?5:0);ShowWindow(order_note,ordering?5:0);
    ShowWindow(order_bar,ordering && order_worker?5:0);
    ShowWindow(view,ordering?0:5);ShowWindow(page_label,ordering?0:5);
    ShowWindow(camera_label,ordering?0:5);ShowWindow(stage_heading,ordering?0:5);
    EnableWindow(controls[ADD],!cut_group_count);
    for(int id=WIDTH;id<RUN;id++)ShowWindow(controls[id],nesting?5:0);
    ShowWindow(controls[RUN],nesting && valid?5:0);
    for(int id=CAM_MATERIAL;id<=CAM_STEP;id++)ShowWindow(controls[id],nesting?5:0);
    ShowWindow(parts_labels[0],parts || brake?5:0);
    ShowWindow(parts_labels[1],parts?5:0);
    for(int i=0;i<6;i++)ShowWindow(nest_labels[i],nesting?5:0);
    for(int i=0;i<4;i++)ShowWindow(cam_labels[i],nesting?5:0);
    ShowWindow(controls[STOCK],nesting && !cut_group_count?5:0);
    ShowWindow(controls[PREV],nesting?5:0);
    ShowWindow(controls[NEXT],nesting?5:0);
    ShowWindow(controls[SAVE],nesting?5:0);
    ShowWindow(controls[CAM_SAVE],sending?5:0);
    ShowWindow(controls[SIM_ROUTER],sending?5:0);
    ShowWindow(send_info,sending?5:0);
    SetWindowTextW(stage_heading,brake?U("Press brake preview"):parts?U("Part preview"):nesting?U("Sheet preview"):
                       sending?U("Review this sheet"):U("Cut simulation"));
    SetWindowTextW(controls[FLOW_NEXT],brake?U("Open Bend Simulation"):parts?U("Continue to Nest"):nesting?
        (valid?U("Continue to Simulate"):U("Run Nest")):U("Continue to Send"));
    ShowWindow(controls[FLOW_NEXT],sending || ordering?0:5);
    EnableWindow(controls[FLOW_NEXT],brake?selected()>=0:parts?part_count>0:nesting?part_count>0:sim_visible);
    EnableWindow(controls[FLOW_NEST],part_count>0);
    EnableWindow(controls[FLOW_SIMULATE],valid);
    EnableWindow(controls[FLOW_SEND],has_current_simulation());
    for(int id=FLOW_PARTS;id<=FLOW_SEND;id++)InvalidateRect(controls[id],NULL,0);
    InvalidateRect(controls[PRESS_BRAKE],NULL,0);
    InvalidateRect(controls[FLOW_ORDER],NULL,0);
    simulation_controls();
    if(view){
        Box bounds;GetClientRect(mainwin,&bounds);position(bounds.r,bounds.b);
    }
}
static void set_workflow(int next){
    if(next==workflow)return;
    if(workflow==FLOW_ORDER)workflow=order_return;
    if(next==workflow){
        workflow_controls();
        if(next==PRESS_BRAKE)message("Select a part and click Open Bend Simulation, or double-click a part.",0);
        return;
    }
    if(workflow==FLOW_PARTS && !apply_qty())return;
    if(next==FLOW_NEST && !part_count)return;
    if((next==FLOW_SIMULATE || next==FLOW_SEND) && !valid)return;
    if(next==FLOW_SEND && !has_current_simulation())return;
    if(next<FLOW_SIMULATE || next==PRESS_BRAKE)close_simulation();
    int previous=workflow;
    workflow=next;
    if(next==FLOW_PARTS || next==PRESS_BRAKE){
        show_sheet=0;
        if(part_count && selected()<0){
            SendMessageW(controls[PARTS],LB_SETCURSEL,0,0);
            synchronize();
        }
    }
    else if(valid){
        show_sheet=1;
        SendMessageW(controls[SHEETS],LB_SETCURSEL,sheet,0);
        if(next>=FLOW_SIMULATE){
            pause_simulation();
            if(clamp_drag)ReleaseCapture();
            clamp_mode=clamp_drag=0;
            open_simulation();
            if(!sim_visible)workflow=previous;
        }
    }
    double saved_zoom=zoom,saved_x=pan_x,saved_y=pan_y;
    update_preview();
    if(sim_visible){zoom=saved_zoom;pan_x=saved_x;pan_y=saved_y;}
    if(workflow==FLOW_SEND)message(cam_settings.material==CAM_FORM_PLY?
        "Save NC for ToolPath. Direct upload does not yet support Form Ply feeds.":
        "Review this sheet, then send to the controller or save the NC file.",0);
    else if(workflow==FLOW_SIMULATE)simulation_status();
    else if(workflow==PRESS_BRAKE)message("Select a part and click Open Bend Simulation, or double-click a part.",0);
    else if(workflow==FLOW_PARTS)message("Add DXFs, a project ZIP, an order list or a folder.",0);
}
static void advance_workflow(void){
    if(workflow==PRESS_BRAKE)open_brake_view();
    else if(workflow==FLOW_NEST && !valid)run();
    else if(workflow<FLOW_SEND)set_workflow(workflow+1);
}

static int laser_stock(const CutGroup *group){
    return group->stock_material=='S' || (group->stock_material=='A' && group->thickness<=6);
}
static void stock_order_progress(int phase){
    __atomic_store_n(&order_progress_value,(order_group_index*100+phase)/order_count,__ATOMIC_RELEASE);
}
static DWORD estimate_stock(void *unused){
    (void)unused;
    for(int i=0;i<order_count;i++){
        const CutGroup *group=cut_groups[i];
        const Part *source=i==active_group?parts:group->parts;
        int count=i==active_group?part_count:group->count;
        order_group_index=i;
        order[i].error=stock_order(source,count,&order[i].setup,order[i].laser,order[i].sheets);
        stock_order_progress(100);
    }
    return 0;
}
static void export_stock_order(void){
    if(!order_cached || order_worker)return;
    copy(path,U("SheetFit Stock Order.pdf"),PATHSIZE);
    FileDialog dialog={0};
    dialog.size=sizeof(dialog);dialog.owner=mainwin;
    dialog.filter=U("PDF document\0*.pdf\0");dialog.defaultExt=U("pdf");
    dialog.file=path;dialog.fileMax=PATHSIZE;dialog.flags=0x0008080e;
    if(!GetSaveFileNameW(&dialog))return;
    static StockPdfRow sheets[MAX_CUT_GROUPS];
    for(int i=0;i<order_count;i++){
        StockPdfRow *row=&sheets[i];
        int n=0;
        for(;n<70 && cut_groups[i]->name[n];n++)row->cell[0][n]=(char)cut_groups[i]->name[n];
        row->cell[0][n]=0;
        for(int size=0;size<2;size++){
            if(order[i].error && (size==0 || order[i].laser))strcpy(row->cell[size+1],"Review");
            else snprintf(row->cell[size+1],sizeof(row->cell[0]),"%d",order[i].sheets[size]);
        }
        strcpy(row->cell[3],order[i].laser?"Laser":"Router");
    }
    static W temporary[PATHSIZE+4];
    copy(temporary,path,PATHSIZE+4);append(temporary,U(".tmp"),PATHSIZE+4);
    extern H CreateFileW(const W *,DWORD,DWORD,void *,DWORD,DWORD,H);
    extern BOOL CloseHandle(H);
    extern BOOL MoveFileExW(const W *,const W *,DWORD);
    H file=CreateFileW(temporary,0x40000000u,0,NULL,1,0x80,NULL);
    if(file==(H)(intptr_t)-1){message("Could not reserve a temporary PDF beside the chosen file.",1);return;}
    CloseHandle(file);
    FILE *pdf=_wfopen(temporary,U("wb"));
    int ok=0;
    if(pdf){ok=write_stock_pdf(pdf,sheets,order_count,length_order,length_order_count);if(fclose(pdf))ok=0;}
    if(!ok || !MoveFileExW(temporary,path,1|8)){
        _wremove(temporary);message("Could not save the stock order PDF.",1);return;
    }
    message("Stock order PDF saved.",0);
}
static void stock_order_finished(void){
    extern BOOL CloseHandle(H);
    CloseHandle(order_worker);order_worker=NULL;KillTimer(mainwin,4);
    order_cached=1;
    for(int id=ADD;id<=ORDER_EXPORT;id++)EnableWindow(controls[id],1);
    SendMessageW(controls[ORDER_RESULTS],LB_RESETCONTENT,0,0);
    SendMessageW(controls[ORDER_RESULTS],LB_ADDSTRING,0,(LP)U("Material and thickness\t1200 x 2400\t1500 x 3000\tProcess / gap"));
    for(int i=0;i<order_count;i++){
        W row[260],cells[128];char text[128],a[24],b[24];
        if(order[i].error)strcpy(a,"Can't nest");else snprintf(a,sizeof(a),"%d",order[i].sheets[0]);
        if(order[i].error && order[i].laser)strcpy(b,"Can't nest");else snprintf(b,sizeof(b),"%d",order[i].sheets[1]);
        copy(row,cut_groups[i]->name,260);
        snprintf(text,sizeof(text),"\t%s\t%s\t%s",a,b,order[i].laser?"Laser / 0 mm":"Router");
        ascii(cells,text,128);append(row,cells,260);
        SendMessageW(controls[ORDER_RESULTS],LB_ADDSTRING,0,(LP)row);
    }
    if(length_order_count){
        SendMessageW(controls[ORDER_RESULTS],LB_ADDSTRING,0,(LP)U(" "));
        SendMessageW(controls[ORDER_RESULTS],LB_ADDSTRING,0,(LP)U("Structural profile / material\tStock length\tCuts\tLengths to buy"));
        for(int i=0;i<length_order_count;i++){
            char line[410];W row[410];StockPdfRow *p=&length_order[i];
            snprintf(line,sizeof(line),"%s / %s\t%s mm\t%s\t%s",
                     p->cell[0],p->cell[1],p->cell[2],p->cell[3],p->cell[4]);
            ascii(row,line,410);SendMessageW(controls[ORDER_RESULTS],LB_ADDSTRING,0,(LP)row);
        }
        SendMessageW(controls[ORDER_RESULTS],LB_ADDSTRING,0,(LP)U("Length estimates exclude saw kerf and end trims."));
    }
    workflow_controls();
    message("Recommended quantities to buy. Plans are ranked by total sheet area.",0);
}
static void calculate_stock_order(void){
    if(!cut_group_count){message("Import a material cut list first, using Import All to include the whole job.",0);return;}
    order_cached=0;
    memset(order,0,sizeof(order));
    order_count=cut_group_count;
    for(int i=0;i<order_count;i++){
        CutGroup *g=cut_groups[i];
        Settings cfg={0};
        if(i==active_group){
            if(!input(MARGIN,&cfg.margin) || !input(GAP,&cfg.gap)){
                message("Check the border and part gap for the current group.",1);return;
            }
            cfg.rotate=SendMessageW(controls[ROTATE],BM_GETCHECK,0,0)==1;
        }else{
            char margin[48],gap[48];
            for(int c=0;c<48;c++){margin[c]=(char)g->input[2][c];gap[c]=(char)g->input[3][c];}
            char *end_margin,*end_gap;
            cfg.margin=strtod(margin,&end_margin);cfg.gap=strtod(gap,&end_gap);
            if(end_margin==margin || end_gap==gap || *end_margin || *end_gap ||
               !isfinite(cfg.margin) || !isfinite(cfg.gap) || cfg.margin<0 || cfg.gap<0){
                message("Check the border and part gap for each group before estimating stock.",1);return;
            }
            cfg.rotate=g->rotate==1;
        }
        order[i].laser=laser_stock(g);
        if(order[i].laser)cfg.gap=0;
        cfg.progress=stock_order_progress;
        order[i].setup=cfg;
    }
    if(!SetTimer(mainwin,4,100,NULL)){message("Could not start stock estimates.",1);return;}
    order_progress_value=order_last_percent=0;
    order_worker=CreateThread(NULL,2*1024*1024,estimate_stock,NULL,0,NULL);
    if(!order_worker){KillTimer(mainwin,4);message("Could not start stock estimates.",1);return;}
    for(int id=ADD;id<=ORDER_EXPORT;id++)EnableWindow(controls[id],0);
    SendMessageW(controls[ORDER_RESULTS],LB_RESETCONTENT,0,0);
    SendMessageW(order_bar,1026,0,0);ShowWindow(order_bar,5);
    message("Comparing stock combinations for each material group...",0);
}
static void show_stock_order(void){
    if(workflow==FLOW_ORDER)return;
    if(!apply_qty())return;
    order_return=workflow;workflow=FLOW_ORDER;pause_simulation();
    workflow_controls();
    if(order_cached)message("Recommended quantities to buy. Plans are ranked by total sheet area.",0);
    else if(cut_group_count)calculate_stock_order();
    else message("Import a material cut list first, using Import All to include the whole job.",0);
}
static void send_offline_simulation(int multicam){
    if(!sim_visible || simulation.count<2)return;
    pause_simulation();
    simulation_controls();
    const char *error=sim_check_job(&simulation);
    if(error){message(error,1);return;}
    error=multicam?offline_send_multicam(&simulation):offline_send(&simulation);
    if(error)message(error,1);
    else{
        char text[120];
        snprintf(text,sizeof(text),"Offline receiver confirmed %d %s points and the job checksum.",
                 simulation.count,multicam?"MultiCam test":"simulation");
        message(text,0);
    }
}
static void send_current_job(void){
    if(!sim_visible || simulation.count<2 || cam_settings.material!=CAM_ALUMINIUM)return;
    pause_simulation();
    simulation_controls();
    const char *error=sim_check_job(&simulation);
    if(error){message(error,1);return;}
    if(MessageBoxW(mainwin,
        U("Upload this simulated job to the idle MultiCam?\r\n\r\n"
          "This experimental transfer does not start the job. Verify the file, origin, Z clearance, "
          "and feed settings at the controller before running or dry-running it."),
        U("Send to Router"),0x134)!=6)return;
    char name[9],status_text[120];
    message("Uploading the job and waiting for MultiCam confirmation...",0);
    UpdateWindow(mainwin);
    error=send_to_router(&simulation,name);
    if(error){message(error,1);return;}
    snprintf(status_text,sizeof(status_text),"MultiCam confirmed job %s. Select it at the router when ready.",name);
    message(status_text,0);
}

static void toggle_playback(void){
    if(sim_playing)pause_simulation();
    else if(!clamp_mode && !simulation.collision && simulation.next<simulation.count){
        QueryPerformanceFrequency(&sim_frequency);
        QueryPerformanceCounter(&sim_tick);
        sim_playing=SetTimer(mainwin,2,16,NULL)!=0;
        if(!sim_playing){message("Windows could not start playback.",1);return;}
    }
    simulation_controls();
    InvalidateRect(view,NULL,0);
}
static void sim_frame(void){
    int64_t now;
    if(!QueryPerformanceCounter(&now) || sim_frequency<=0)return;
    double delta=(double)(now-sim_tick)/sim_frequency;
    sim_tick=now;
    if(delta<=0)return;
    if(delta>.1)delta=.1;
    int before=simulation.duration>0?(int)(100*simulation.elapsed/simulation.duration):0;
    int state=sim_advance(&simulation,delta*playback_speed());
    if(state<=0){pause_simulation();simulation_controls();}
    if(state<=0 || (simulation.duration>0 && (int)(100*simulation.elapsed/simulation.duration)!=before))
        simulation_status();
    InvalidateRect(view,NULL,0);
}
static void place_clamp(void){
    if(clamp_mode){
        clamp_mode=clamp_drag=0;
        ReleaseCapture();
    }else{
        double height;
        if(!input(SIM_HEIGHT,&height) || height<1 || height>250){
            message("Enter a clamp height from 1 to 250 mm.",1);return;
        }
        pause_simulation();sim_top=1;clamp_mode=1;
    }
    simulation_controls();simulation_status();InvalidateRect(view,NULL,0);
}
static void finish_clamp(XY p){
    clamp_end=p;clamp_drag=clamp_mode=0;ReleaseCapture();
    Box r;GetClientRect(view,&r);
    Point a=top_point(r,clamp_start),b=top_point(r,clamp_end);
    Rect footprint={a.x<b.x?a.x:b.x,a.y<b.y?a.y:b.y,fabs(b.x-a.x),fabs(b.y-a.y)};
    double height;
    if(!input(SIM_HEIGHT,&height) || !sim_add_clamp(&simulation,footprint,height))
        message("Use a footprint at least 1 mm wide and deep. Up to 24 clamps are supported.",1);
    else {
        char status_text[180];
        snprintf(status_text,sizeof(status_text),"Clamp %d placed at X %.1f Y %.1f. Footprint %.1f x %.1f mm, height %.1f mm. Press Play to check.",
                 simulation.clamp_count,footprint.x,footprint.y,footprint.w,footprint.h,height);
        message(status_text,0);
    }
    simulation_controls();InvalidateRect(view,NULL,0);
}
static LP view_proc(H hwnd,UINT msg,WP w,LP l){
    XY p={(int16_t)l,(int16_t)(l>>16)};
    switch(msg){
        case 0x20a:if(wheel(w,l))return 0;break;
        case 0x201:
            if(sim_visible && clamp_mode && !dragging){
                SetFocus(hwnd);SetCapture(hwnd);
                clamp_drag=1;clamp_start=clamp_end=p;
            }
            return 0;
        case 0x207:
            if(!clamp_drag){
                SetFocus(hwnd);SetCapture(hwnd);
                dragging=1;drag_from=p;
                const int shift=(w&4)!=0;
                zoom_drag=sim_visible && shift && (w&8);
                orbit_drag=sim_visible && !sim_top && !clamp_mode && !zoom_drag && shift;
            }
            return 0;
        case 0x200:if(clamp_drag){clamp_end=p;InvalidateRect(hwnd,NULL,0);return 0;}
        if(dragging){
            if(zoom_drag){
                Box bounds;GetClientRect(hwnd,&bounds);
                zoom_at(bounds,drag_from,(drag_from.y-p.y)*8);
            }else if(orbit_drag){
                sim_yaw=fmod(sim_yaw+(p.x-drag_from.x)*.00675,6.283185307179586);
                sim_elevation+=(p.y-drag_from.y)*.006;
                if(sim_elevation<.20)sim_elevation=.20;
                if(sim_elevation>1.48)sim_elevation=1.48;
            }else {
                pan_x=limit_pan(pan_x+p.x-drag_from.x);pan_y=limit_pan(pan_y+p.y-drag_from.y);
            }
            drag_from=p;InvalidateRect(hwnd,NULL,0);
        }return 0;
        case 0x202:
            if(clamp_drag)finish_clamp(p);
            return 0;
        case 0x208:
            if(dragging){dragging=0;ReleaseCapture();InvalidateRect(hwnd,NULL,0);}
            return 0;
        case 0x215:dragging=clamp_drag=orbit_drag=zoom_drag=0;return 0;
        case 0x100:if(w!='F' && w!=0x24)break;
            /* F and Home fit the current view. */
            reset_camera();InvalidateRect(hwnd,NULL,0);return 0;
        case 0x203:reset_camera();sim_yaw=-.42;sim_elevation=.65;InvalidateRect(hwnd,NULL,0);return 0;
    }
    if(msg==WM_PAINT){
        Paint p;Box r;
        H dc=BeginPaint(hwnd,&p);
        GetClientRect(hwnd,&r);draw(dc,r);
        EndPaint(hwnd,&p);return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
static void position(int width,int height){
    if(!view || width<760 || height<340)return;
    int preview_top=workflow==FLOW_SIMULATE && sim_visible?176:103;
    MoveWindow(view,377,preview_top,width-397,height-preview_top-85,1);
    MoveWindow(status,20,height-32,width-40,22,1);
    MoveWindow(controls[ORDER_RUN],width-302,70,138,30,1);
    MoveWindow(controls[ORDER_EXPORT],width-158,70,138,30,1);
    MoveWindow(order_bar,20,104,width-40,9,1);
    MoveWindow(controls[ORDER_RESULTS],20,141,width-40,height-198,1);
    MoveWindow(page_label,377,height-64,width-738,25,1);
    MoveWindow(controls[PREV],width-365,height-70,52,32,1);
    MoveWindow(controls[NEXT],width-307,height-70,52,32,1);
    MoveWindow(controls[CAM_SAVE],20,170,322,32,1);
    MoveWindow(controls[FLOW_NEXT],20,height-82,322,38,1);
    MoveWindow(controls[PARTS],20,106,322,workflow==PRESS_BRAKE?height-204:132,1);
    int tab_width=(width-397-30)/6;
    if(tab_width>110)tab_width=110;
    const int tabs[]={FLOW_PARTS,FLOW_NEST,FLOW_SIMULATE,FLOW_SEND,FLOW_ORDER,PRESS_BRAKE};
    for(int k=0;k<6;k++)MoveWindow(controls[tabs[k]],377+k*(tab_width+6),15,tab_width,28,1);
    MoveWindow(controls[SAVE],width-154,height-70,134,32,1);
    int list_height=height-394;
    if(list_height<58)list_height=58;
    MoveWindow(controls[SHEETS],20,302,322,list_height,1);
    InvalidateRect(mainwin,NULL,0);
}
static LP main_proc(H hwnd,UINT msg,WP w,LP l){
    switch(msg){
        case SHEETFIT_UPDATE_PROMPT:
        case SHEETFIT_UPDATE_INSTALL:
            if(part_count || extras || cut_group_count || worker || cutlist_process || order_worker)
                return msg==SHEETFIT_UPDATE_INSTALL?-1:0;
            if(msg==SHEETFIT_UPDATE_PROMPT)
                return MessageBoxW(hwnd,U("A SheetFit update is available. Download it, install it, and reopen SheetFit now?"),
                                   U("SheetFit Update"),0x10124)==6;
            if(!install_sheetfit_update())return 0;
            PostQuitMessage(0);
            return 1;
        case 0x20a:if(wheel(w,l))return 0;break;
        case WM_PAINT:{
            Paint paint;Box r;
            H dc=BeginPaint(hwnd,&paint);
            GetClientRect(hwnd,&r);
            fill(dc,r,paper);
            fill(dc,(Box){0,0,r.r,5},accent);
            fill(dc,(Box){359,69,360,r.b-42},RGB(218,229,236));
            if(workflow==FLOW_SIMULATE && sim_visible){
                fill(dc,(Box){377,100,r.r-20,171},simulation_toolbar);
                fill(dc,(Box){377,170,r.r-20,171},RGB(206,221,230));
            }
            fill(dc,(Box){20,r.b-39,r.r-20,r.b-38},RGB(218,229,236));
            EndPaint(hwnd,&paint);return 0;
        }
        case 0x133: /* WM_CTLCOLOREDIT */
        case 0x134: /* WM_CTLCOLORLISTBOX */
            SetTextColor((H)w,ink);SetBkColor((H)w,field);return (LP)field_brush;
        case 0x135: /* WM_CTLCOLORBTN */
        case 0x138: /* WM_CTLCOLORSTATIC */
            SetTextColor((H)w,(H)l==status?muted:ink);
            if(sim_visible && ((H)l==speed_label || (H)l==clamp_label)){
                SetBkColor((H)w,simulation_toolbar);return (LP)simulation_toolbar_brush;
            }
            SetBkColor((H)w,paper);return (LP)paper_brush;
        case 0x2c: /* WM_MEASUREITEM */
            if(w==PARTS || w==SHEETS){((MeasureItem *)l)->height=24;return 1;}break;
        case 0x2b: /* WM_DRAWITEM */
            if(w==PARTS || w==SHEETS){draw_part_row((const DrawItem *)l);return 1;}
            /* Use the control type so new buttons cannot fall outside an ID range. */
            if(((const DrawItem *)l)->type==4 /* ODT_BUTTON */){
                draw_action((const DrawItem *)l);return 1;
            }
            break;
        case WM_GETMINMAXINFO:{
            MinMax *m=(MinMax *)l;m->minTrack=(XY){965,733};return 0;
        }
        case WM_SIZE:position((int)(l&65535),(int)((l>>16)&65535));return 0;
        case 275: /* WM_TIMER */
            if(w==4 && order_worker){
                if(WaitForSingleObject(order_worker,0)==0){stock_order_finished();return 0;}
                int value=__atomic_load_n(&order_progress_value,__ATOMIC_ACQUIRE);
                if(value>order_last_percent){
                    order_last_percent=value;SendMessageW(order_bar,1026,value,0);
                    char caption[100];
                    snprintf(caption,sizeof(caption),"Stock Order: %d%%",value);
                    message(caption,0);
                }
                return 0;
            }
            if(w==3 && cutlist_process && WaitForSingleObject(cutlist_process,0)==0){finish_cutlist();return 0;}
            if(w==2 && sim_visible && sim_playing){sim_frame();return 0;}
            if(w==1 && worker){
                if(WaitForSingleObject(worker,0)==0){finish_job();return 0;}
                int value=__atomic_load_n(&percent,__ATOMIC_ACQUIRE);
                if(!filling && value!=last_percent){
                    last_percent=value;SendMessageW(bar,1026,value,0);
                    char caption[100];
                    _snprintf(caption,sizeof(caption),"Nesting %d%%   |   %s",value,
                              value<20?"Preparing rotations":value<50?"Comparing layouts":value<86?"Fitting part outlines":value<90?"Trying to empty the last sheet":"Refining layouts for material yield");
                    message(caption,0);
                }
            }
            return 0;
        case WM_DESTROY:
            cleanup_brake_views();
            if(worker || order_worker){ExitProcess(0);return 0;}
            clear_cam();
            for(int i=0;i<part_count;i++)free_part(&parts[i]);
            for(int i=0;i<cut_group_count;i++)free_cut_group(cut_groups[i]);
            for(int i=MAX_PARTS-extras;i<MAX_PARTS;i++)free_part(&parts[i]);
            DeleteObject(font);DeleteObject(heading);DeleteObject(brand);
            DeleteObject(paper_brush);DeleteObject(field_brush);DeleteObject(simulation_toolbar_brush);
            PostQuitMessage(0);return 0;
        case WM_DROPFILES:{
            if(worker || order_worker || cut_group_count){DragFinish((H)w);return 0;}
            import_drop((H)w);DragFinish((H)w);return 0;
        }
        case 0x114: /* WM_HSCROLL */
            if(sim_visible && (H)l==controls[SIM_SPEED]){
                sim_speed=(int)SendMessageW(controls[SIM_SPEED],0x400,0,0);
                simulation_controls();return 0;
            }
            break;
        case WM_COMMAND:{
            if(worker || order_worker || restoring_group)return 0;
            int id=(int)(w&65535),notification=(int)((w>>16)&65535);
            if(id==SHEETS && notification==1 && valid){
                int i=(int)SendMessageW(controls[SHEETS],LB_GETCURSEL,0,0);
                if(i>=0 && i<nest.sheets){sheet=i;show_sheet=1;SendMessageW(controls[PARTS],LB_SETCURSEL,(WP)-1,0);synchronize();update_preview();}return 0;
            }
            if(id==PARTS && notification==2 && workflow==PRESS_BRAKE){open_brake_view();return 0;}
            if(id==PARTS && notification==1){show_sheet=0;SendMessageW(controls[SHEETS],LB_SETCURSEL,(WP)-1,0);synchronize();update_preview();return 0;}
            if(notification==0x300 && id>=WIDTH && id<=GAP){
                if(id==MARGIN || id==GAP)order_cached=0;
                if(valid)dirty();
                return 0;
            }
            if(id==CUTLIST_GROUP && notification==1){
                int group=(int)SendMessageW(controls[CUTLIST_GROUP],0x147,0,0);
                if(apply_qty())load_cut_group(group);
                else SendMessageW(controls[CUTLIST_GROUP],0x14e,active_group,0);
                return 0;
            }
            if(id==CAM_MATERIAL && notification==1){
                cutlist_unknown_material=0;
                selected_material=SendMessageW(controls[CAM_MATERIAL],0x147,0,0)==1?CAM_FORM_PLY:CAM_ALUMINIUM;
                CamPreset preset=cam_preset(selected_material);
                W value[20];char text[20];
                snprintf(text,sizeof(text),"%.0f",preset.stock);ascii(value,text,20);
                SetWindowTextW(controls[CAM_STOCK],value);
                SetWindowTextW(controls[CAM_THROUGH],U("1.5"));
                snprintf(text,sizeof(text),"%.1f",preset.stepdown);ascii(value,text,20);
                SetWindowTextW(controls[CAM_STEP],value);
                clear_cam();update_preview();return 0;
            }
            if(notification==0x300 && id>=CAM_STOCK && id<=CAM_STEP && cam_sheet>=0){clear_cam();update_preview();return 0;}
            if(notification!=0)return 0;
            switch(id){
                case ADD:open_file();break;
                case PRESS_BRAKE:set_workflow(PRESS_BRAKE);break;
                case APPLY:if(apply_qty())message("Quantity applied.",0);break;
                case REMOVE_PART:remove_part();break;
                case ROTATE:order_cached=0;dirty();break;
                case RUN:run();break;
                case STOCK:choose_stock();break;
                case PREV:if(valid && sheet>0){sheet--;SendMessageW(controls[SHEETS],LB_SETCURSEL,sheet,0);update_preview();}break;
                case NEXT:if(valid && sheet+1<nest.sheets){sheet++;SendMessageW(controls[SHEETS],LB_SETCURSEL,sheet,0);update_preview();}break;
                case SAVE:if(apply_qty() && valid)save_sheet(0);break;
                case CAM_SAVE:if(apply_qty())save_sheet(1);break;
                case SIM_SEND_OFFLINE:send_offline_simulation(0);break;
                case SIM_AMC_TEST:send_offline_simulation(1);break;
                case SIM_ROUTER:send_current_job();break;
                case FLOW_ORDER:show_stock_order();break;
                case ORDER_RUN:calculate_stock_order();break;
                case ORDER_EXPORT:export_stock_order();break;
                case FLOW_PARTS:case FLOW_NEST:case FLOW_SIMULATE:case FLOW_SEND:set_workflow(id);break;
                case FLOW_NEXT:advance_workflow();break;
                case SIM_PLAY:toggle_playback();break;
                case SIM_RESTART:pause_simulation();sim_reset(&simulation);
                    simulation_controls();simulation_status();InvalidateRect(view,NULL,0);break;
                case SIM_VIEW:if(!clamp_mode){sim_top=!sim_top;reset_camera();
                    simulation_controls();InvalidateRect(view,NULL,0);}break;
                case SIM_CLAMP:place_clamp();break;
                case SIM_CLEAR:pause_simulation();simulation.clamp_count=0;sim_reset(&simulation);
                    simulation_controls();simulation_status();InvalidateRect(view,NULL,0);break;
            }
            return 0;
        }
    }
    return DefWindowProcW(hwnd,msg,w,l);
}
static void build_ui(void){
    H name=control(U("STATIC"),U("SheetFit"),0,20,18,322,35,0,0);
    SendMessageW(name,48,(WP)brand,1);
    control(U("COMBOBOX"),U(""),CUTLIST_GROUP,150,19,192,240,TAB|3|0x00200000u,0);
    parts_labels[0]=label(U("DXF parts"),20,75,170);
    SendMessageW(parts_labels[0],48,(WP)heading,1);
    button(U("Add Parts..."),ADD,217,69,125);
    control(U("LISTBOX"),U(""),PARTS,20,106,322,132,TAB|0x00200151u,0);
    parts_labels[1]=label(U("Qty"),20,250,30);edit(U(""),QTY,54,246,62);
    button(U("Apply"),APPLY,123,244,78);button(U("Remove"),REMOVE_PART,240,244,102);
    nest_labels[0]=label(U("Sheet setup (mm)"),20,75,280);
    SendMessageW(nest_labels[0],48,(WP)heading,1);
    nest_labels[1]=label(U("Width"),20,108,55);edit(U("2400"),WIDTH,78,104,77);
    nest_labels[2]=label(U("Height"),176,108,60);edit(U("1200"),HEIGHT,245,104,97);
    nest_labels[3]=label(U("Border"),20,140,55);edit(U("15"),MARGIN,78,136,77);
    nest_labels[4]=label(U("Part gap"),176,140,66);edit(U("12"),GAP,245,136,97);
    check(U("Allow free rotation"),ROTATE,20,168,310,1);
    check(U("Export legacy R12 DXF"),LEGACY,20,193,310,0);
    button(U("Run Nest"),RUN,20,224,322);
    MoveWindow(controls[RUN],20,448,322,34,1);
    bar=control(U("msctls_progress32"),U(""),0,20,260,322,7,1,0);
    ShowWindow(bar,0);
    nest_labels[5]=label(U("Nested sheets"),20,275,168);
    SendMessageW(nest_labels[5],48,(WP)heading,1);
    button(U("Fill with stock..."),STOCK,192,268,150);
    control(U("LISTBOX"),U(""),SHEETS,20,302,322,84,TAB|0x00200151u,0);
    stage_heading=label(U("Part preview"),20,52,322);
    SendMessageW(stage_heading,48,(WP)heading,1);
    camera_label=label(U("Scroll to zoom / Middle drag to pan"),377,49,540);
    button(U("Parts"),FLOW_PARTS,377,15,104);button(U("Nest"),FLOW_NEST,487,15,104);
    button(U("Simulate"),FLOW_SIMULATE,597,15,104);button(U("Send"),FLOW_SEND,707,15,104);
    button(U("Continue to Nest"),FLOW_NEXT,20,0,322);
    button(U("Stock Order"),FLOW_ORDER,817,15,108);
    button(U("Press Brake"),PRESS_BRAKE,931,15,108);
    order_title=label(U("Stock Order"),20,74,300);SendMessageW(order_title,48,(WP)heading,1);
    order_note=label(U("Order the quantities shown in both columns. Router groups use 1200 x 2400 only."),24,116,820);
    control(U("LISTBOX"),U(""),ORDER_RESULTS,20,141,900,350,TAB|0x00200081u,0);
    const int tabs[]={158,242,326};SendMessageW(controls[ORDER_RESULTS],0x192,3,(LP)tabs);
    button(U("Recalculate"),ORDER_RUN,655,70,138);
    button(U("Export PDF..."),ORDER_EXPORT,797,70,138);
    order_bar=control(U("msctls_progress32"),U(""),0,20,104,925,9,1,0);
    ShowWindow(order_bar,0);
    send_info=control(U("STATIC"),U("Choose the selected sheet for transfer, or save its NC file for ToolPath."),0,20,78,322,40,0,0);
    control(U("COMBOBOX"),U(""),CAM_MATERIAL,377,64,126,180,TAB|3|0x00200000u,0);
    SendMessageW(controls[CAM_MATERIAL],0x143,0,(LP)U("Aluminium"));
    SendMessageW(controls[CAM_MATERIAL],0x143,0,(LP)U("Form Ply"));
    SendMessageW(controls[CAM_MATERIAL],0x14e,0,0);
    cam_labels[0]=label(U("Stock"),514,70,38);edit(U("10"),CAM_STOCK,554,65,40);
    cam_labels[1]=label(U("Through"),603,70,56);edit(U("1.5"),CAM_THROUGH,660,65,39);
    cam_labels[2]=label(U("Cutter"),711,70,43);edit(U("4"),CAM_TOOL,755,65,39);
    cam_labels[3]=label(U("Stepdown"),807,70,63);edit(U("1.5"),CAM_STEP,872,65,42);
    button(U("Play"),SIM_PLAY,383,105,60);button(U("Restart"),SIM_RESTART,449,105,65);
    control(U("msctls_trackbar32"),U(""),SIM_SPEED,520,105,180,29,TAB|0x10,0);
    SendMessageW(controls[SIM_SPEED],0x406,1,100<<16);
    SendMessageW(controls[SIM_SPEED],0x405,1,sim_speed);
    speed_label=label(U(""),707,111,61);
    button(U("Top view"),SIM_VIEW,771,105,85);
    button(U("Add clamp"),SIM_CLAMP,383,137,88);
    clamp_label=label(U("Height mm"),475,143,70);edit(U("20"),SIM_HEIGHT,546,138,45);
    button(U("Clear clamps"),SIM_CLEAR,601,137,105);
    button(U("Test trace"),SIM_SEND_OFFLINE,717,137,114);
    button(U("Test MultiCam"),SIM_AMC_TEST,837,137,106);
    button(U("Send to Router"),SIM_ROUTER,20,126,322);
    simulation_controls();
    view=control(U("RouterNestPreview"),U(""),0,377,112,680,500,0,0);
    page_label=label(U(""),377,588,500);
    status=label(U("Use Add Parts or drop DXFs, a project ZIP, an order list or a folder here."),20,640,900);
    button(U("Prev"),PREV,0,0,52);button(U("Next"),NEXT,0,0,52);
    button(U("Save NC..."),CAM_SAVE,0,0,89);
    button(U("Save sheet DXF..."),SAVE,0,0,134);
    synchronize();update_preview();
    Box r;GetClientRect(mainwin,&r);position(r.r,r.b);
}
void entry(void){
    // Fixed geometry uses system scaling on high-DPI displays.
    const DWORD common[]={8,32|4};InitCommonControlsEx(common);
    instance=GetModuleHandleW(NULL);
    font=CreateFontW(-14,0,0,0,400,0,0,0,1,0,0,5,0,U("Segoe UI"));
    heading=CreateFontW(-15,0,0,0,600,0,0,0,1,0,0,5,0,U("Segoe UI"));
    brand=CreateFontW(-28,0,0,0,650,0,0,0,1,0,0,5,0,U("Segoe UI"));
    paper_brush=CreateSolidBrush(paper);field_brush=CreateSolidBrush(field);
    WindowClass klass={0};
    klass.size=sizeof(klass);klass.proc=main_proc;klass.instance=instance;
    klass.cursor=LoadCursorW(NULL,(const W *)32512);klass.background=paper_brush;
    klass.icon=LoadIconW(instance,(const W *)101);
    klass.name=U("RouterNestWindow");
    if(!RegisterClassExW(&klass))ExitProcess(1);
    klass.style=8;klass.name=U("RouterNestPreview");klass.proc=view_proc;klass.background=NULL;
    if(!RegisterClassExW(&klass))ExitProcess(1);
    mainwin=CreateWindowExW(0,U("RouterNestWindow"),title,0x06cf0000u,
        (int)0x80000000,0,1160,805,NULL,NULL,instance,NULL);
    if(!mainwin)ExitProcess(1);
    simulation_toolbar_brush=CreateSolidBrush(simulation_toolbar);
    build_ui();DragAcceptFiles(mainwin,1);
    ShowWindow(mainwin,5);UpdateWindow(mainwin);
    check_for_update(mainwin);
    Msg msg;int next;
    while((next=GetMessageW(&msg,NULL,0,0))>0){
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
    ExitProcess(next<0?1:(UINT)msg.w);
}
