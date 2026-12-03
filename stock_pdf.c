#include "stock_pdf.h"

enum { ROWS_PER_PAGE=27, MAX_PAGES=8 };
static void pdf_text(FILE *f,int x,int y,int size,const char *text){
    fprintf(f,"BT /F1 %d Tf 1 0 0 1 %d %d Tm (",size,x,y);
    for(;*text;text++){
        unsigned char c=(unsigned char)*text;
        if(c=='(' || c==')' || c=='\\')fputc('\\',f);
        fputc(c>=32 && c<127?c:'?',f);
    }
    fputs(") Tj ET\n",f);
}
static void object(FILE *f,long *offset,int id){
    offset[id]=ftell(f);fprintf(f,"%d 0 obj\n",id);
}
int write_stock_pdf(FILE *f,const StockPdfRow *sheets,int ns,const StockPdfRow *lengths,int nl){
    if(!f || ns<0 || nl<0)return 0;
    int sheet_pages=(ns+ROWS_PER_PAGE-1)/ROWS_PER_PAGE;
    int pages=sheet_pages+(nl+ROWS_PER_PAGE-1)/ROWS_PER_PAGE;
    if(!pages || pages>MAX_PAGES)return 0;
    long offset[4+MAX_PAGES*2]={0};
    fputs("%PDF-1.4\n",f);
    object(f,offset,1);fputs("<< /Type /Catalog /Pages 2 0 R >>\nendobj\n",f);
    object(f,offset,2);fprintf(f,"<< /Type /Pages /Count %d /Kids [",pages);
    for(int page=0;page<pages;page++)fprintf(f,"%d 0 R ",4+page*2);
    fputs("] >>\nendobj\n",f);
    object(f,offset,3);fputs("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>\nendobj\n",f);
    for(int page=0;page<pages;page++){
        int id=4+page*2,linear=page>=sheet_pages;
        int start=(linear?page-sheet_pages:page)*ROWS_PER_PAGE;
        const StockPdfRow *rows=linear?lengths:sheets;
        int count=linear?nl:ns;
        const int sx[]={42,289,379,465,0}, lx[]={42,230,326,402,466};
        const int *x=linear?lx:sx;
        const char *const sh[]={"Material / thickness","1200 x 2400","1500 x 3000","Process"};
        const char *const lh[]={"Profile","Material","Stock (mm)","Cuts","Lengths to buy"};
        const char *const *head=linear?lh:sh;
        object(f,offset,id);
        fprintf(f,"<< /Type /Page /Parent 2 0 R /MediaBox [0 0 595 842] /Resources << /Font << /F1 3 0 R >> >> /Contents %d 0 R >>\nendobj\n",id+1);
        object(f,offset,id+1);
        fputs("<< /Length ",f);
        long length_at=ftell(f);
        fputs("0000000000 >>\nstream\n",f);
        long begin=ftell(f);
        fputs("0.04 0.24 0.23 rg\n",f);
        pdf_text(f,42,780,25,"SheetFit Stock Order");
        pdf_text(f,42,749,16,linear?"Structural lengths":"Sheet stock");
        fputs("0.18 0.25 0.28 rg\n",f);
        pdf_text(f,42,727,10,linear?"Estimates exclude saw kerf and end trims.":"Quantities shown together make up one recommended order per row.");
        int columns=linear?5:4;
        fputs("0.90 0.95 0.94 rg 36 683 523 25 re f 0.09 0.19 0.20 rg\n",f);
        for(int j=0;j<columns;j++)pdf_text(f,x[j],692,10,head[j]);
        for(int row=start;row<count && row<start+ROWS_PER_PAGE;row++){
            int y=669-20*(row-start);
            fputs("0.85 0.89 0.89 RG 0.4 w\n",f);
            fprintf(f,"36 %d m 559 %d l S\n",y-7,y-7);
            for(int j=0;j<columns;j++)pdf_text(f,x[j],y,10,rows[row].cell[j]);
        }
        char footer[48];
        snprintf(footer,sizeof(footer),"Page %d of %d",page+1,pages);
        pdf_text(f,42,55,9,footer);
        long end=ftell(f);
        if(length_at<0 || begin<0 || end<begin || fseek(f,length_at,SEEK_SET))return 0;
        fprintf(f,"%010ld",end-begin);
        if(fseek(f,end,SEEK_SET))return 0;
        fputs("endstream\nendobj\n",f);
    }
    long xref=ftell(f);int objects=4+pages*2;
    if(xref<0)return 0;
    fprintf(f,"xref\n0 %d\n0000000000 65535 f \n",objects);
    for(int id=1;id<objects;id++)fprintf(f,"%010ld 00000 n \n",offset[id]);
    fprintf(f,"trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%ld\n%%%%EOF\n",objects,xref);
    return !ferror(f);
}
