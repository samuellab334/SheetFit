#define COLUMNS 192
#define POCKET_COLUMNS (3*COLUMNS)
#define ANGLES 34
#define BANDS 12
typedef struct {double lo,hi;} Band;
typedef struct {Band band[BANDS];int n;} Column;
typedef struct {
    Orientation o;
    int width;
    Column *sections;
    double low[POCKET_COLUMNS],high[POCKET_COLUMNS];
} Silhouette;
typedef struct {Silhouette *v;int n;} Shapes;
typedef struct {Column *columns;int count;double height,right;} Skyline;

/* Reserve the smallest intervening gap if a column runs out of bands. */
static void occupy(Column *col,double lo,double hi){
    int first=0;
    while(first<col->n && col->band[first].hi<lo)first++;
    int end=first;
    while(end<col->n && col->band[end].lo<=hi){
        lo=min(lo,col->band[end].lo);hi=max(hi,col->band[end].hi);end++;
    }
    if(end==first && col->n==BANDS){
        int k=0;
        for(int i=1;i<BANDS-1;i++)
            if(col->band[i+1].lo-col->band[i].hi<col->band[k+1].lo-col->band[k].hi)k=i;
        col->band[k].hi=col->band[k+1].hi;
        memmove(col->band+k+1,col->band+k+2,(BANDS-k-2)*sizeof(Band));col->n--;
        occupy(col,lo,hi);return;
    }
    memmove(col->band+first+1,col->band+end,(col->n-end)*sizeof(Band));
    col->n+=1-(end-first);col->band[first]=(Band){lo,hi};
}
static double free_above(const Skyline *line,const Silhouette *v,int x,double y,double limit){
    while(y<=limit){
        double next=y;
        for(int z=0;z<v->width;z++){
            if(v->high[z]==-DBL_MAX)continue;
            const Column *col=&line->columns[x+z];
            Band envelope={v->low[z],v->high[z]};
            const Column *section=v->sections?&v->sections[z]:NULL;
            for(int i=0;i<(section?section->n:1);i++){
                Band part=section?section->band[i]:envelope;
                for(int k=0;k<col->n;k++){
                    Band b=col->band[k];
                    if(y+part.hi<=b.lo)break;
                    if(y<b.hi-part.lo)next=max(next,b.hi-part.lo);
                }
            }
        }
        if(next==y)break;
        y=next;
    }
    return y;
}
static double lowest_free(const Skyline *line,const Silhouette *v,int x,double limit){
    return free_above(line,v,x,0,limit);
}
static void cover_segment(Silhouette *shape,Point a,Point b,double pitch,double pad){
    if(a.x>b.x){Point t=a;a=b;b=t;}
    int first=(int)(max(0,a.x-pad)/pitch);
    int last=(int)(max(0,b.x+pad)/pitch);
    if(first>=shape->width)first=shape->width-1;
    if(last>=shape->width)last=shape->width-1;
    for(int k=first;k<=last;k++){
        double y0=a.y,y1=b.y;
        if(b.x>a.x+1e-12){
            double t0=max(0,(k*pitch-pad-a.x)/(b.x-a.x));
            double t1=min(1,((k+1)*pitch+pad-a.x)/(b.x-a.x));
            y0=a.y+(b.y-a.y)*t0;y1=a.y+(b.y-a.y)*t1;
        }
        shape->low[k]=min(shape->low[k],min(y0,y1)-pad);
        shape->high[k]=max(shape->high[k],max(y0,y1)+pad);
    }
}
static void silhouette(const Part *p,Orientation o,double pitch,Silhouette *shape){
    shape->o=o;
    shape->width=(int)(o.b.w/pitch);
    if(shape->width*pitch<o.b.w)shape->width++;
    if(shape->width<1)shape->width=1;
    if(shape->width>POCKET_COLUMNS)shape->width=POCKET_COLUMNS;
    for(int k=0;k<shape->width;k++){shape->low[k]=DBL_MAX;shape->high[k]=-DBL_MAX;}
    for(int i=0;i<p->count;i++){
        Entity e=p->e[i];Point a=spin(e.a,p->box,o.c,o.s);
        a.x-=o.b.x;a.y-=o.b.y;
        if(e.type=='L'){
            Point b=spin(e.b,p->box,o.c,o.s);b.x-=o.b.x;b.y-=o.b.y;
            cover_segment(shape,a,b,pitch,1e-8);
        }else{
            double sweep=arc_sweep(&e),start=e.start+o.deg;
            int steps=(int)(sweep/5)+1;
            double pad=e.radius*(1-cos(sweep*PI/(360*steps)))+1e-8;
            Point prior=polar(a,e.radius,start);
            for(int j=1;j<=steps;j++){
                Point next=polar(a,e.radius,start+sweep*j/steps);
                cover_segment(shape,prior,next,pitch,pad);prior=next;
            }
        }
    }
}
/* Intersect conservative outlines taken across perpendicular axes. */
static void refine_sections(const Part *p,Silhouette *shape,double pitch){
    if(shape->width<2 || shape->o.b.h<=0)return;
    Orientation o=shape->o;
    Orientation cross={{-o.b.y-o.b.h,o.b.x,o.b.h,o.b.w},o.deg+90,-o.s,o.c};
    double row_pitch=max(pitch,o.b.h/(POCKET_COLUMNS-0.000001));
    Silhouette rows={0};
    silhouette(p,cross,row_pitch,&rows);
    Column *columns=calloc(shape->width,sizeof(*columns));
    if(!columns)return;
    int split=0;
    for(int x=0;x<shape->width;x++){
        for(int r=0;r<rows.width;r++){
            if(rows.high[r]<x*pitch-1e-7 || rows.low[r]>(x+1)*pitch+1e-7)continue;
            double lo=max(shape->low[x],o.b.h-(r+1)*row_pitch-1e-7);
            double hi=min(shape->high[x],o.b.h-r*row_pitch+1e-7);
            if(hi>=lo)occupy(columns+x,lo,hi);
        }
        if(columns[x].n>1)split=1;
    }
    if(split)shape->sections=columns;else free(columns);
}
static int prepare_shapes(const Part *p,const Settings *s,double pitch,double seed,Shapes *set){
    if(!p->count)return 0;
    set->v=calloc(ANGLES,sizeof(*set->v));
    if(!set->v)return 0;
    for(int i=0;i<(s->rotate?28:1);i++){
        double deg=i<24?i*15:angle(seed+(i-24)*90);
        int duplicate=0;
        for(int j=0;j<set->n;j++)if(fabs(set->v[j].o.deg-deg)<EPS)duplicate=1;
        if(duplicate)continue;
        Orientation o=orientation(p,deg);
        if(o.b.w>s->width-2*s->margin+EPS || o.b.h>s->height-2*s->margin+EPS)continue;
        Silhouette *v=&set->v[set->n++];
        silhouette(p,o,pitch,v);refine_sections(p,v,pitch);
    }
    return set->n>0;
}
static void block_placed(Skyline *line,const Silhouette *v,Placement q,double pitch,const Settings *s){
    for(int z=0;z<v->width;z++){
        double left=q.x-s->margin+z*pitch,right=left+pitch;
        int first=(int)max(0,(left-s->gap)/pitch-1);
        int last=(int)min(line->count-1,(right+s->gap)/pitch+1);
        Band envelope={v->low[z],v->high[z]};
        const Column *sections=v->sections?&v->sections[z]:NULL;
        for(int col=first;col<=last;col++){
            double dx=max(0,max(left-(col+1)*pitch,col*pitch-right));
            if(dx>s->gap)continue;
            double dy=sqrt(max(0,s->gap*s->gap-dx*dx))+1e-7;
            for(int n=0;n<(sections?sections->n:1);n++){
                Band band=sections?sections->band[n]:envelope;
                if(band.lo<=band.hi)occupy(&line->columns[col],q.y-s->margin+band.lo-dy,q.y-s->margin+band.hi+dy);
            }
        }
    }
}
static void contour_search(const Part *p,int count,const Settings *s,Nest *best,int *sheet_count,int deep){
    if(s->clamp_count || *sheet_count>MAX_ITEMS)return;
    double pitch=(s->width-2*s->margin)/COLUMNS;
    Shapes *sets=calloc(count,sizeof(*sets));
    Skyline *lines=calloc(*sheet_count,sizeof(*lines));
    Nest *test=calloc(1,sizeof(*test));
    Column *storage=calloc((size_t)*sheet_count*COLUMNS,sizeof(*storage));
    if(!sets || !lines || !test || !storage)goto done;
    int order[MAX_PARTS];
    for(int k=0;k<count;k++){
        double seed=0;
        for(int j=0;j<best->count;j++)if(best->placed[j].part==k){seed=best->placed[j].degrees;break;}
        if(!prepare_shapes(&p[k],s,pitch,seed,&sets[k]))goto done;
        order[k]=k;
        if(!deep && s->progress)s->progress(50+10*(k+1)/count);
    }
    unsigned long long budget=deep?1800000000ULL:180000000ULL;
    int passes=deep?24:4;
    unsigned state=180701u;
    for(int pass=0;pass<passes;pass++){
        if(deep && s->progress)s->progress(90+5*pass/passes);
        double weights[MAX_PARTS];
        for(int k=0;k<count;k++){
            state=1664525u*state+1013904223u;
            Rect b=p[k].box;
            weights[k]=deep?b.w*b.h*(0.10+(state>>8)/16777216.0):pass==1?b.w:pass==2?b.h:b.w*b.h;
        }
        for(int k=1;k<count;k++){
            int v=order[k],j=k;
            while(j>0 && weights[order[j-1]]<weights[v]){order[j]=order[j-1];j--;}
            order[j]=v;
        }
        memset(storage,0,sizeof(*storage)*(size_t)*sheet_count*COLUMNS);
        for(int j=0;j<*sheet_count;j++)lines[j]=(Skyline){storage+j*COLUMNS,COLUMNS,0,0};
        test->count=test->sheets=0;
        for(int k=0;k<count;k++)for(int copy=0;copy<p[order[k]].qty;copy++){
            if(!deep && s->progress)s->progress(60+(25*(pass*best->count+test->count))/(4*best->count));
            int part=order[k],chosen=-1,column=0,j=0;
            double bottom=0;
            for(;j<*sheet_count;j++){
                double height=DBL_MAX,tie=DBL_MAX,last=DBL_MAX;
                for(int index=0;index<sets[part].n;index++){
                    int a=deep?(index+pass*7)%sets[part].n:index;
                    Silhouette *v=&sets[part].v[a];
                    for(int x=0;x+v->width<=COLUMNS;x++){
                        if(budget<(unsigned)v->width)goto done;
                        budget-=v->width;
                        double y=lowest_free(&lines[j],v,x,s->height-2*s->margin-v->o.b.h+EPS);
                        double top=y+v->o.b.h;
                        if(top>s->height-2*s->margin+EPS)continue;
                        double score=max(top,lines[j].height),second=max(lines[j].right,x*pitch+v->o.b.w),third=top+0.00001*x;
                        if(deep && pass%4==2){double swap=score;score=second;second=swap;}
                        if(deep && pass%4==3){score*=second;second=top;}
                        if((deep && pass%3==0) || pass==3)third=x*pitch+v->o.b.w+0.00001*top;
                        if(pass==1 && j==test->sheets)score=v->o.deg;
                        if(score<height-EPS || (fabs(score-height)<EPS && (second<tie-EPS || (fabs(second-tie)<=EPS && third<last)))){
                            chosen=a;column=x;bottom=y;height=score;tie=second;last=third;
                        }
                    }
                }
                if(chosen>=0)break;
                if(j==test->sheets)break;
            }
            if(chosen<0)goto next_pass;
            Silhouette *v=&sets[part].v[chosen];Orientation o=v->o;
            Placement q={part,j,o.deg!=0,s->margin+column*pitch,s->margin+bottom,o.deg,o.c,o.s,o.b.x,o.b.y,o.b.w,o.b.h};
            test->placed[test->count++]=q;
            if(j>=test->sheets)test->sheets=j+1;
            lines[j].height=max(lines[j].height,bottom+o.b.h);
            lines[j].right=max(lines[j].right,column*pitch+o.b.w);
            int reach=(int)min(COLUMNS,s->gap/pitch+1);
            for(int z=0;z<v->width;z++)if(v->high[z]>-DBL_MAX){
                int center=column+z;
                for(int t=(int)max(0,center-reach);t<=(int)min(COLUMNS-1,center+reach);t++){
                    double dx=max(0,(abs(t-center)-1)*pitch);
                    if(dx>s->gap)continue;
                    double dy=sqrt(max(0,s->gap*s->gap-dx*dx));
                    Band envelope={v->low[z],v->high[z]};
                    Column *sections=v->sections?&v->sections[z]:NULL;
                    for(int b=0;b<(sections?sections->n:1);b++){
                        Band part=sections?sections->band[b]:envelope;
                        occupy(&lines[j].columns[t],bottom+part.lo-dy-1e-7,bottom+part.hi+dy+1e-7);
                    }
                }
            }
        }
        if(prefer_layout(test,best)){*best=*test;*sheet_count=test->sheets;}
        next_pass:;
    }
done:
    if(sets)for(int i=0;i<count;i++){
        for(int j=0;j<sets[i].n;j++)free(sets[i].v[j].sections);
        free(sets[i].v);
    }
    free(sets);free(lines);free(test);free(storage);
}
static void compact_left(const Part *parts,const Settings *s,Nest *nest){
    if(s->clamp_count)return;
    double pitch=(s->width-2*s->margin)/COLUMNS;
    unsigned long long budget=60000000;
    for(int sh=0;sh<nest->sheets;sh++){
        int members[MAX_ITEMS],n=0;
        for(int i=0;i<nest->count;i++)if(nest->placed[i].sheet==sh)members[n++]=i;
        if(n<2 || n>100)continue;
        Silhouette *shapes=calloc(n,sizeof(*shapes));
        if(!shapes)return;
        double top=0;
        for(int i=0;i<n;i++){
            Placement q=nest->placed[members[i]];
            if(!parts[q.part].count)goto cleanup;
            Orientation o={{q.ox,q.oy,q.w,q.h},q.degrees,q.c,q.s};
            silhouette(&parts[q.part],o,pitch,&shapes[i]);
            refine_sections(&parts[q.part],&shapes[i],pitch);
            top=max(top,q.y+q.h-s->margin);
        }
        for(int i=n-1;i>=0;i--){
            Placement *q=&nest->placed[members[i]];
            if(q->x<=s->margin+pitch)continue;
            Column columns[COLUMNS]={0};
            Skyline line={columns,COLUMNS,0,0};
            Rect other={0};
            for(int k=0;k<n;k++)if(k!=i){
                Placement fixed=nest->placed[members[k]];
                block_placed(&line,&shapes[k],fixed,pitch,s);
                other=add_to_bounds(other,fixed);
            }
            Rect original=add_to_bounds(other,*q);
            Silhouette *v=&shapes[i];
            for(int x=0;x+v->width<=COLUMNS && s->margin+x*pitch<q->x-EPS;x++){
                if(budget<(unsigned)v->width)goto cleanup;
                budget-=v->width;
                double y=lowest_free(&line,v,x,top-q->h+EPS);
                if(y+q->h<=top+EPS){
                    Placement moved=*q;
                    moved.x=s->margin+x*pitch;moved.y=s->margin+y;
                    Rect box=add_to_bounds(other,moved);
                    if(box.w*box.h<=original.w*original.h+EPS){*q=moved;break;}
                }
            }
        }
cleanup:
        for(int i=0;i<n;i++)free(shapes[i].sections);
        free(shapes);
        if(budget<COLUMNS)return;
    }
}
/* Only commit a relocation if every part leaves the last sheet. */
static int empty_last(const Part *parts,int count,const Settings *s,Nest *nest,
                      unsigned long long *budget){
    if(nest->sheets<2 || s->clamp_count)return 0;
    Shapes *choices=calloc(count,sizeof(*choices));
    Nest *plan=malloc(sizeof(*plan));
    if(!choices || !plan){free(choices);free(plan);return 0;}
    *plan=*nest;
    int source=plan->sheets-1,remaining=0;
    double pitch=(s->width-2*s->margin)/COLUMNS;
    for(int i=0;i<plan->count;i++)if(plan->placed[i].sheet==source)remaining++;
    int success=0;
    for(int sheet=0;sheet<source && remaining;sheet++){
        Column columns[COLUMNS]={0};
        Skyline occupied={columns,COLUMNS,0,0};
        for(int i=0;i<plan->count;i++){
            Placement q=plan->placed[i];if(q.sheet!=sheet)continue;
            if(!parts[q.part].count)goto done;
            Orientation o={{q.ox,q.oy,q.w,q.h},q.degrees,q.c,q.s};
            Silhouette shape={0};
            silhouette(&parts[q.part],o,pitch,&shape);refine_sections(&parts[q.part],&shape,pitch);
            block_placed(&occupied,&shape,q,pitch,s);free(shape.sections);
        }
        for(int i=0;i<plan->count;i++){
            Placement *q=&plan->placed[i];if(q->sheet!=source)continue;
            Shapes *set=&choices[q->part];
            if(!set->v && !prepare_shapes(&parts[q->part],s,pitch,q->degrees,set))goto done;
            int selected=-1,col=0;double bottom=0,rank=DBL_MAX;
            for(int a=0;a<set->n;a++){
                Silhouette *v=&set->v[a];
                for(int x=0;x+v->width<=COLUMNS;x++){
                    if(*budget<(unsigned)v->width)goto done;
                    *budget-=v->width;
                    double ceiling=s->height-2*s->margin-v->o.b.h;
                    double y=lowest_free(&occupied,v,x,ceiling+EPS);
                    if(y<=ceiling+EPS && y+v->o.b.h<rank-EPS){
                        selected=a;col=x;bottom=y;rank=y+v->o.b.h;
                    }
                }
            }
            if(selected>=0){
                Silhouette *v=&set->v[selected];Orientation o=v->o;
                *q=(Placement){q->part,sheet,o.deg!=0,s->margin+col*pitch,s->margin+bottom,o.deg,o.c,o.s,o.b.x,o.b.y,o.b.w,o.b.h};
                block_placed(&occupied,v,*q,pitch,s);remaining--;
            }
        }
    }
    if(!remaining){plan->sheets--;*nest=*plan;success=1;}
done:
    for(int i=0;i<count;i++){
        for(int j=0;j<choices[i].n;j++)free(choices[i].v[j].sections);
        free(choices[i].v);
    }
    free(choices);free(plan);return success;
}
static double pocket_cover(const Skyline *line,int x,int width,double top,double reach){
    int roof=0;
    for(int i=0;i<width && x+i<line->count;i++){
        const Column *col=&line->columns[x+i];
        for(int j=0;j<col->n;j++){
            double underside=col->band[j].lo;
            if(underside>=top-EPS && underside<=top+reach){roof++;break;}
        }
    }
    return (double)roof/width;
}
static void refine_pockets(const Part *parts,const Settings *s,Nest *nest){
    if(s->clamp_count)return;
    double pitch=(s->width-2*s->margin)/POCKET_COLUMNS;
    unsigned long long budget=45000000;
    for(int sheet=0;sheet<nest->sheets && budget;sheet++){
        int members[MAX_ITEMS],count=0;
        double longest=0;
        for(int i=0;i<nest->count;i++)if(nest->placed[i].sheet==sheet){
            Placement q=nest->placed[i];
            longest=max(longest,max(q.w,q.h));members[count++]=i;
        }
        if(count<2)continue;
        Silhouette *fixed=calloc(count,sizeof(*fixed));
        if(!fixed)return;
        for(int i=0;i<count;i++){
            Placement q=nest->placed[members[i]];
            const Part *p=parts+q.part;
            if(!p->count){budget=0;break;}
            silhouette(p,(Orientation){{q.ox,q.oy,q.w,q.h},q.degrees,q.c,q.s},pitch,fixed+i);
            refine_sections(p,fixed+i,pitch);
        }
        for(int i=count-1;i>=0 && budget;i--){
            Placement *target=&nest->placed[members[i]];
            if(max(target->w,target->h)>longest*.6)continue;
            Column columns[POCKET_COLUMNS]={0};
            Skyline line={columns,POCKET_COLUMNS,0,0};
            Rect other={0};
            for(int j=0;j<count;j++)if(i!=j){
                Placement q=nest->placed[members[j]];
                block_placed(&line,fixed+j,q,pitch,s);
                other=add_to_bounds(other,q);
            }
            Shapes choices={0};
            prepare_shapes(parts+target->part,s,pitch,target->degrees,&choices);
            Placement chosen=*target;
            Rect box=add_to_bounds(other,chosen);
            double area=box.w*box.h,reach=max(target->w,target->h)*.55+s->gap;
            double roof=pocket_cover(&line,(int)((chosen.x-s->margin)/pitch+EPS),
                                     fixed[i].width,chosen.y+chosen.h-s->margin,reach);
            int angle_index=-1;
            for(int a=0;a<choices.n && budget;a++){
                const Silhouette *v=choices.v+a;
                Orientation o=v->o;
                double limit=s->height-2*s->margin-o.b.h;
                for(int x=0;x+v->width<=POCKET_COLUMNS && budget;x++){
                    double start=0;
                    const Column *center=&columns[x+v->width/2];
                    for(int z=-1;z<center->n && budget;z++){
                        if(z>=0)start=max(start,center->band[z].hi-v->low[v->width/2]);
                        if(start>limit+EPS)break;
                        if(budget<(unsigned)v->width){budget=0;break;}
                        budget-=v->width;
                        double y=free_above(&line,v,x,start,limit+EPS);
                        if(y>limit+EPS)continue;
                        Placement q={target->part,sheet,o.deg!=0,s->margin+x*pitch,s->margin+y,
                                     o.deg,o.c,o.s,o.b.x,o.b.y,o.b.w,o.b.h};
                        Rect candidate=add_to_bounds(other,q);
                        double cost=candidate.w*candidate.h;
                        if(cost>area+EPS)continue;
                        double cover=pocket_cover(&line,x,v->width,y+o.b.h,reach);
                        if(cost<area-EPS || cover>roof+EPS ||
                           (fabs(cover-roof)<=EPS && (q.x<chosen.x-EPS ||
                            (fabs(q.x-chosen.x)<=EPS && q.y<chosen.y-EPS)))){
                            chosen=q;area=cost;roof=cover;angle_index=a;
                        }
                    }
                }
            }
            if(angle_index>=0){
                *target=chosen;
                free(fixed[i].sections);
                fixed[i]=choices.v[angle_index];
                choices.v[angle_index].sections=NULL;
            }
            for(int j=0;j<choices.n;j++)free(choices.v[j].sections);
            free(choices.v);
        }
        for(int i=0;i<count;i++)free(fixed[i].sections);
        free(fixed);
    }
}
static double box_spill(Rect b,Placement q){
    return max(0,q.x+q.w-b.x-b.w)+max(0,q.y+q.h-b.y-b.h)
        +max(0,b.x-q.x)+max(0,b.y-q.y);
}
static int columns_clear(const Column *upper,const Column *lower){
    for(int x=0;x<POCKET_COLUMNS;x++){
        const Column *a=upper+x,*b=lower+x;
        int i=0,j=0;
        while(i<a->n && j<b->n){
            if(a->band[i].hi<=b->band[j].lo)i++;
            else if(b->band[j].hi<=a->band[i].lo)j++;
            else return 0;
        }
    }
    return 1;
}

/* Prepare a trial gap between rows. The moving parts are translated
   together, so only clearance against the fixed group needs rechecking. */
static int lift_trial(const Settings *s,double pitch,const Placement *anchors,
                      const Silhouette *profiles,int count,double cut,double lift,
                      Placement *moved,Column *grid,Rect *bounds){
    Column lower[POCKET_COLUMNS]={0},upper[POCKET_COLUMNS]={0};
    Skyline below={lower,POCKET_COLUMNS,0,0},above={upper,POCKET_COLUMNS,0,0};
    Skyline all={grid,POCKET_COLUMNS,0,0};
    Settings no_gap=*s;
    no_gap.gap=0;
    *bounds=(Rect){0};
    memset(grid,0,POCKET_COLUMNS*sizeof(*grid));
    for(int i=0;i<count;i++){
        Placement q=anchors[i];
        int raised=lift>0 && q.y>=cut-EPS;
        if(raised)q.y+=lift;
        if(q.y+q.h>s->height-s->margin+EPS)return 0;
        if(lift>0)
            block_placed(raised?&above:&below,&profiles[i],q,pitch,raised?&no_gap:s);
        block_placed(&all,&profiles[i],q,pitch,s);
        *bounds=add_to_bounds(*bounds,q);
        moved[i]=q;
    }
    return !lift || columns_clear(upper,lower);
}

static void repack_pockets(const Part *parts,const Settings *s,Nest *nest){
    if(s->clamp_count)return;
    double pitch=(s->width-2*s->margin)/POCKET_COLUMNS;
    unsigned long long budget=320000000;
    Shapes *shapes=calloc(MAX_PARTS,sizeof(*shapes));
    if(!shapes)return;
    for(int sheet=0;sheet<nest->sheets && budget;sheet++){
        double longest=0;
        for(int i=0;i<nest->count;i++)if(nest->placed[i].sheet==sheet)
            longest=max(longest,max(nest->placed[i].w,nest->placed[i].h));
        int order[MAX_ITEMS],anchor_ids[MAX_ITEMS],count=0,anchor_count=0;
        for(int i=0;i<nest->count;i++){
            Placement q=nest->placed[i];
            if(q.sheet!=sheet)continue;
            const Part *p=parts+q.part;
            if(!p->count){count=0;break;}
            if(max(p->box.w,p->box.h)<=longest*.33+EPS)order[count++]=i;
            else anchor_ids[anchor_count++]=i;
        }
        if(!count || !anchor_count)continue;
        Placement *anchors=calloc(anchor_count,sizeof(*anchors));
        Silhouette *profiles=calloc(anchor_count,sizeof(*profiles));
        if(!anchors || !profiles){free(anchors);free(profiles);break;}
        Rect bounds={0};
        double cuts[MAX_ITEMS];
        int cut_count=0;
        for(int i=0;i<anchor_count;i++){
            Placement q=nest->placed[anchor_ids[i]];
            anchors[i]=q;
            silhouette(parts+q.part,(Orientation){{q.ox,q.oy,q.w,q.h},q.degrees,q.c,q.s},pitch,profiles+i);
            refine_sections(parts+q.part,profiles+i,pitch);
            bounds=add_to_bounds(bounds,q);
            int unique=1;
            for(int j=0;j<cut_count;j++)if(fabs(cuts[j]-q.y)<EPS)unique=0;
            if(unique)cuts[cut_count++]=q.y;
        }
        for(int i=0;i<count;i++){
            Placement q=nest->placed[order[i]];
            if(!shapes[q.part].v)prepare_shapes(parts+q.part,s,pitch,q.degrees,shapes+q.part);
        }
        Rect original=nest_bounds(nest,sheet);
        double original_area=original.w*original.h;
        double best_area=original_area;
        double best_outside=0;
        for(int i=0;i<count;i++){
            Placement q=nest->placed[order[i]];
            best_outside+=box_spill(bounds,q);
        }
        double best_score=best_area+best_outside*longest*.18;
        int trials=8+min(cut_count,16)*4;
        for(int pass=0;pass<trials && budget;pass++){
            double cut=pass<8?0:cuts[(pass-8)/4];
            double lift=pass<8?0:(1+(pass-8)%4)*12.0;
            Placement moved[MAX_ITEMS];
            Column columns[POCKET_COLUMNS];
            Rect anchor_box;
            if(!lift_trial(s,pitch,anchors,profiles,anchor_count,cut,lift,moved,columns,&anchor_box))continue;
            if(anchor_box.w*anchor_box.h>original_area*1.04+EPS)continue;
            double area_limit=lift>0?max(best_area,original_area*1.04):best_area;
            for(int i=1;i<count;i++){
                int index=order[i],j=i;
                Rect b=parts[nest->placed[index].part].box;
                double weight=(pass%2?1:-1)*b.w*b.h;
                if(pass>=4)weight+=(double)((index*373u+pass*709u)%997u)*longest;
                while(j>0){
                    Rect a=parts[nest->placed[order[j-1]].part].box;
                    double prev=(pass%2?1:-1)*a.w*a.h;
                    if(pass>=4)prev+=(double)((order[j-1]*373u+pass*709u)%997u)*longest;
                    if(prev>=weight)break;
                    order[j]=order[j-1];j--;
                }
                order[j]=index;
            }
            Placement placed[MAX_ITEMS];
            Rect used=anchor_box;
            Skyline line={columns,POCKET_COLUMNS,0,0};
            double outside=0;
            int done=0;
            for(;done<count && budget;done++){
                int part=nest->placed[order[done]].part;
                const Shapes *options=shapes+part;
                double best=DBL_MAX,secondary=DBL_MAX;
                const Silhouette *selected=NULL;
                Placement picked={0};
                for(int a=0;a<options->n && budget;a++){
                    const Silhouette *v=options->v+a;
                    Orientation o=v->o;
                    double limit=s->height-2*s->margin-o.b.h;
                    for(int x=0;x+v->width<=POCKET_COLUMNS && budget;x++){
                        const Column *center=&columns[x+v->width/2];
                        double previous=-1;
                        int bands=pass>=4?center->n:0;
                        for(int z=-1;z<bands && budget;z++){
                            double start=z<0?0:max(0,center->band[z].hi-v->low[v->width/2]);
                            if(start<=previous+EPS)continue;
                            if(budget<(unsigned)v->width){budget=0;break;}
                            budget-=v->width;
                            double y=free_above(&line,v,x,start,limit+EPS);
                            if(y>limit+EPS)break;
                            previous=y;
                            Placement q={part,sheet,o.deg!=0,s->margin+x*pitch,s->margin+y,
                                         o.deg,o.c,o.s,o.b.x,o.b.y,o.b.w,o.b.h};
                            Rect box=add_to_bounds(used,q);
                            double area=box.w*box.h;
                            if(area>area_limit+EPS ||
                               (lift>0 && area>original_area+EPS && box.w>original.w+EPS))continue;
                            double spill=box_spill(anchor_box,q);
                            double roof=pocket_cover(&line,x,v->width,y+o.b.h,max(o.b.w,o.b.h)*.45+s->gap);
                            double rank=(pass&2)?spill*longest+area*.12:area;
                            double tie=spill*8-roof*longest+q.x*.03+q.y*.025;
                            if(rank<best-EPS || (fabs(rank-best)<=EPS && tie<secondary)){
                                best=rank;secondary=tie;selected=v;picked=q;
                            }
                        }
                    }
                }
                if(!selected)break;
                placed[done]=picked;
                used=add_to_bounds(used,picked);
                outside+=box_spill(anchor_box,picked);
                block_placed(&line,selected,picked,pitch,s);
            }
            double area=used.w*used.h;
            double score=area+outside*longest*.18;
            int improves=lift>0?score<best_score-EPS:
                area<best_area-EPS || (fabs(area-best_area)<=EPS && outside<best_outside-EPS);
            if(done==count && improves){
                for(int i=0;i<anchor_count;i++)nest->placed[anchor_ids[i]]=moved[i];
                for(int i=0;i<count;i++)nest->placed[order[i]]=placed[i];
                best_area=area;best_outside=outside;best_score=score;
            }
        }
        for(int i=0;i<anchor_count;i++)free(profiles[i].sections);
        free(profiles);free(anchors);
    }
    for(int i=0;i<MAX_PARTS;i++){
        for(int j=0;j<shapes[i].n;j++)free(shapes[i].v[j].sections);
        free(shapes[i].v);
    }
    free(shapes);
}
