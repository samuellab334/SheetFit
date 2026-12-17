/* One picker for loose DXFs or a single cut-list project. Use the same
   routing for Explorer drops. Never partially import a mixed selection. */
extern DWORD GetFileAttributesW(const W *);
extern H GetParent(H);
extern H GetDlgItem(H,int);
extern BOOL PostMessageW(H,UINT,WP,LP);
static void start_cutlist(const W *source);
static W picked_folder[PATHSIZE];

static int extension_is(const W *name,const char *extension){
    size_t n=length(name),k=strlen(extension);
    if(n<=k || name[n-k-1]!='.')return 0;
    for(size_t j=0;j<k;j++)if((name[n-k+j]|32)!=(unsigned)extension[j])return 0;
    return 1;
}
static void import_source(const W *name){
    DWORD attr=GetFileAttributesW(name);
    if(attr==0xffffffffu){part_error(basename(name),"Cannot access this file or folder.");return;}
    if(!(attr&16) && extension_is(name,"dxf")){add_file(name);return;}
    if(stock_import){message("Select DXF files to fill a sheet.",1);return;}
    if((attr&16) || extension_is(name,"zip") || extension_is(name,"pdf")){
        start_cutlist(name);return;
    }
    message("Choose DXFs, one project ZIP, a sheet metal order list PDF or a project folder.",1);
}

/* Explorer-style common dialogs provide a reserved help button and a
   CDN_HELP notification. Reuse that space to select the current directory. */
static WP picker_hook(H child,UINT msg,WP w,LP l){
    (void)w;
    if(msg!=0x4e || !l)return 0; /* WM_NOTIFY */
    typedef struct {H from;WP id;UINT code;} Notice;
    UINT code=((const Notice *)l)->code;
    H dialog=GetParent(child);
    if(code==(UINT)-601){
        H folder=GetDlgItem(dialog,0x40e);
        if(folder)SetWindowTextW(folder,U("Use folder"));
    }else if(code==(UINT)-605){
        LP n=SendMessageW(dialog,0x466,PATHSIZE,(LP)picked_folder); /* CDM_GETFOLDERPATH */
        DWORD attr=n>0 && n<PATHSIZE?GetFileAttributesW(picked_folder):0xffffffffu;
        if(attr!=0xffffffffu && (attr&16))PostMessageW(dialog,WM_COMMAND,2,0);
        else{
            picked_folder[0]=0;
            MessageBoxW(dialog,U("Open a project folder first, or select a ZIP file."),title,0x30);
        }
        return 1;
    }
    return 0;
}
static void import_selection(const W *buffer,unsigned offset){
    size_t dirlen=length(buffer);
    if(offset<=dirlen){import_source(buffer);return;}
    const W *list=buffer+dirlen+1;
    for(const W *name=list;*name;name+=length(name)+1){
        if(!extension_is(name,"dxf")){
            message("Select one project at a time, or select several DXFs together.",1);return;
        }
        if(dirlen+length(name)+2>PATHSIZE){part_error(name,"Path too long.");return;}
    }
    static W full[PATHSIZE];
    for(const W *name=list;*name;name+=length(name)+1){
        copy(full,buffer,PATHSIZE);append(full,U("\\"),PATHSIZE);
        append(full,name,PATHSIZE);add_file(full);
    }
}
static void open_file(void){
    path[0]=path[1]=picked_folder[0]=0;
    FileDialog d={0};
    d.size=sizeof(d);d.owner=mainwin;
    d.file=path;d.fileMax=PATHSIZE;d.flags=0x00081808 | 0x200;
    if(stock_import){
        d.title=U("Add stock DXFs");d.filter=U("DXF drawings\0*.dxf\0");
    }else{
        d.title=U("Add Parts - select DXFs, a ZIP or an order list, or open a project folder and click Use folder");
        d.filter=U("Parts and cut lists\0*.dxf;*.zip;*Sheet Metal*Order List.pdf\0DXF drawings\0*.dxf\0Project ZIP\0*.zip\0Sheet metal order list\0*Sheet Metal*Order List.pdf\0");
        d.flags|=0x30; /* OFN_ENABLEHOOK | OFN_SHOWHELP */
        d.hook=(H)picker_hook;
    }
    if(GetOpenFileNameW(&d))import_selection(path,d.offset);
    else if(picked_folder[0])import_source(picked_folder);
    else if(CommDlgExtendedError())message("Windows could not open the file picker.",1);
}
static void import_drop(H drop){
    UINT count=DragQueryFileW(drop,0xffffffffu,NULL,0);
    for(UINT i=0;i<count;i++){
        UINT n=DragQueryFileW(drop,i,path,PATHSIZE);
        if(!n || n>=PATHSIZE-1){message("Cannot read the dropped path.",1);return;}
        if(count>1 && (!extension_is(path,"dxf") || (GetFileAttributesW(path)&16))){
            message("Drop one project at a time, or several DXFs together.",1);return;
        }
    }
    for(UINT i=0;i<count;i++)if(DragQueryFileW(drop,i,path,PATHSIZE))import_source(path);
}
