/* The drawing travels with its Part, including when material groups switch.
   The viewer only receives a copy of the geometry, never any CAM state. */
extern DWORD GetTempPathW(DWORD,W *);
extern UINT GetTempFileNameW(const W *,const W *,UINT,W *);
extern BOOL MoveFileExW(const W *,const W *,DWORD);
extern intptr_t ShellExecuteW(H,const W *,const W *,const W *,const W *,int);

static int pdf_name(W *out,const W *dxf){
    size_t n=length(dxf);
    if(n<5 || n>=PATHSIZE || dxf[n-4]!='.' || (dxf[n-3]|32)!='d' ||
       (dxf[n-2]|32)!='x' || (dxf[n-1]|32)!='f')return 0;
    copy(out,dxf,PATHSIZE);
    copy(out+n-3,U("pdf"),4);
    return 1;
}
static void remove_drawing_copy(const W *dxf){
    W pdf[PATHSIZE];
    if(pdf_name(pdf,dxf))_wremove(pdf);
}
static void attach_drawing(Part *part,const W *dxf){
    W pdf[PATHSIZE];
    if(!pdf_name(pdf,dxf))return;
    FILE *f=_wfopen(pdf,U("rb"));
    if(!f)return;
    long n=fseek(f,0,SEEK_END)?-1:ftell(f);
    if(n>5 && n<=4000000 && !fseek(f,0,SEEK_SET)){
        unsigned char *data=malloc((size_t)n);
        if(data && fread(data,1,(size_t)n,f)==(size_t)n && !memcmp(data,"%PDF-",5)){
            part->drawing=data;
            part->drawing_size=(size_t)n;
        }else free(data);
    }
    fclose(f);
}
static int write_brake_view(FILE *f,const Part *p,const W *name,double thickness){
    static const char view_html[]=
#include "brake_view.inc"
    ;
    fputs("<!doctype html><html lang=\"en\"><meta charset=\"utf-8\"><script>const job={name:\"",f);
    while(*name)fprintf(f,"\\u%04x",(unsigned)*name++);
    fprintf(f,"\",thickness:%.8g,pdf:\"",thickness);
    const char digits[]="0123456789abcdef";
    for(size_t i=0;i<p->drawing_size;i++){
        fputc(digits[p->drawing[i]>>4],f);
        fputc(digits[p->drawing[i]&15],f);
    }
    fputs("\",entities:[",f);
    for(int i=0;i<p->count;i++){
        const Entity *e=&p->e[i];
        fprintf(f,"%s[\"%c\",\"",i?",":"",e->type);
        for(const unsigned char *s=(const unsigned char *)e->layer;*s;s++)
            fprintf(f,"\\u%04x",(unsigned)*s);
        fprintf(f,"\",%.12g,%.12g,%.12g,%.12g,%.12g,%.12g,%.12g]",
                e->a.x,e->a.y,e->b.x,e->b.y,e->radius,e->start,e->type=='A'?arc_sweep(e):360.);
    }
    fputs("]};</script>\n",f);
    fputs(view_html,f);
    return !ferror(f);
}
typedef struct BrakeView { W path[260]; struct BrakeView *next; } BrakeView;
static BrakeView *brake_views;
static void cleanup_brake_views(void){
    while(brake_views){
        BrakeView *v=brake_views;
        brake_views=v->next;
        _wremove(v->path);
        free(v);
    }
}
static void open_brake_view(void){
    int i=selected();
    if(i<0 || i>=part_count){message("Select a part first.",1);return;}
    W folder[260],tmp[260];
    DWORD n=GetTempPathW(260,folder);
    BrakeView *v=calloc(1,sizeof(*v));
    if(!v || !n || n>=235 || !GetTempFileNameW(folder,U("SFB"),0,tmp)){
        free(v);message("Press Brake could not create a temporary file.",1);return;
    }
    copy(v->path,tmp,260);append(v->path,U(".html"),260);
    FILE *f=_wfopen(tmp,U("wb"));
    int ok=f && write_brake_view(f,&parts[i],paths[i],active_group>=0?cut_groups[active_group]->thickness:0);
    if(f && fclose(f))ok=0;
    if(!ok || !MoveFileExW(tmp,v->path,0)){
        _wremove(tmp);free(v);message("Could not write the press brake preview.",1);return;
    }
    v->next=brake_views;brake_views=v;
    if(ShellExecuteW(mainwin,U("open"),v->path,NULL,NULL,1)<=32)
        message("Could not open the local preview in the default browser.",1);
    else message("Press Brake opened in your browser. Close the preview before exiting SheetFit.",0);
}
