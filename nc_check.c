#include "nc_check.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { X_WORD=1, Y_WORD=2, Z_WORD=4, F_WORD=8, OTHER_WORD=16 };

typedef struct {
    unsigned words;
    double x, y, z, feed;
    int motion, absolute, metric, return_move;
} NcLine;

static int space(char c){
    return c==' ' || c=='\t' || c=='\r' || c=='\n';
}

static int read_words(const char *line,NcLine *parsed){
    parsed->motion=-1;
    while(*line){
        if(space(*line)){line++;continue;}
        if(*line==';' || (line[0]=='/' && line[1]=='/'))break;
        if(*line=='('){
            while(*line && *line!=')')line++;
            if(!*line)return 0;
            line++;continue;
        }
        char letter=*line++;
        if(letter>='a' && letter<='z')letter-=('a'-'A');
        if(letter<'A' || letter>'Z')return 0;
        char *end;
        double value=strtod(line,&end);
        if(end==line || !isfinite(value) || fabs(value)>1e10)return 0;
        line=end;
        unsigned word=0;
        switch(letter){
            case 'X':word=X_WORD;parsed->x=value;break;
            case 'Y':word=Y_WORD;parsed->y=value;break;
            case 'Z':word=Z_WORD;parsed->z=value;break;
            case 'F':word=F_WORD;parsed->feed=value;break;
            case 'A':case 'B':case 'C':case 'U':case 'V':case 'W':
                word=OTHER_WORD;break;
            case 'G':
                if(value<0 || value>100 || value!=(int)value)return 0;
                switch((int)value){
                    case 0:case 1:case 2:case 3:
                        if(parsed->motion>=0)return 0;
                        parsed->motion=(int)value;break;
                    case 17:case 74:case 97:break;
                    case 21:case 71:parsed->metric=1;break;
                    case 90:parsed->absolute=1;break;
                    case 98:parsed->return_move=1;break;
                    default:return 0;
                }
                break;
            default:break;
        }
        if(word & parsed->words)return 0;
        parsed->words|=word;
    }
    return 1;
}

const char *check_multicam_nc(FILE *file,NcCheck *result){
    memset(result,0,sizeof(*result));
    char line[1024];
    unsigned line_number=0,position_known=0;
    double x=0,y=0,z=0;
    int absolute=0,metric=0,first_ramp_finished=0;
    while(fgets(line,sizeof(line),file)){
        result->error_line=++line_number;
        size_t length=strlen(line);
        if(length==sizeof(line)-1 && line[length-1]!='\n')
            return "An NC block exceeds the supported line length.";
        NcLine block={0};
        if(!read_words(line,&block))
            return "This block is outside the supported MultiCam NC format.";
        if(block.words & OTHER_WORD)return "Rotary or secondary axes are outside this check.";
        absolute|=block.absolute;
        metric|=block.metric;
        result->machine_return|=block.return_move;
        if(block.words & F_WORD){
            if(block.feed<=0)return "The programmed feed must be positive.";
            if(!result->has_feed || block.feed<result->feed_min)result->feed_min=block.feed;
            if(!result->has_feed || block.feed>result->feed_max)result->feed_max=block.feed;
            result->has_feed=1;
        }
        unsigned axes=block.words & (X_WORD|Y_WORD|Z_WORD);
        if(!axes)continue;
        if(!absolute || !metric || block.motion<0)
            return "Motion requires explicit G00-G03, G90 and millimetres.";
        if(block.return_move)return "A machine return contains axis words this check cannot interpret.";
        result->moves++;
        result->arcs+=(block.motion==2 || block.motion==3);
        int xy_moving=((axes & X_WORD) && (!(position_known & X_WORD) || x!=block.x)) ||
                      ((axes & Y_WORD) && (!(position_known & Y_WORD) || y!=block.y));
        int z_moving=(axes & Z_WORD) && (position_known & Z_WORD) && z!=block.z;
        int ramp=block.motion>0 && xy_moving && z_moving;
        if(ramp && block.z>z && z<=0)result->ramp_up=1;
        if(!first_ramp_finished && ramp){
            if(!result->has_ramp)result->ramp_start=z;
            result->ramp_end=block.z;
            result->has_ramp=1;
        }else if(result->has_ramp){
            first_ramp_finished=1;
        }
        if(xy_moving && !result->has_clearance)result->xy_before_lift=1;
        if(axes & X_WORD)x=block.x;
        if(axes & Y_WORD)y=block.y;
        if(axes & Z_WORD){
            z=block.z;
            if(block.motion==0){
                if(z<0)result->rapid_below_top=1;
                if(!result->has_clearance){
                    result->clearance=z;
                    result->has_clearance=1;
                }
            }
        }
        position_known|=axes;
        if(block.motion==0 && (position_known & Z_WORD) && z<0)result->rapid_below_top=1;
        if(block.motion>0 && (position_known & Z_WORD)){
            if(!result->has_depth || z<result->deepest)result->deepest=z;
            result->has_depth=1;
        }
    }
    if(ferror(file))return "The NC file could not be read.";
    result->error_line=0;
    if(!result->moves || !result->has_depth)return "No cutting moves with known Z were found.";
    return NULL;
}
