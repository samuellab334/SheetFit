#ifndef SHEETFIT_NC_CHECK_H
#define SHEETFIT_NC_CHECK_H

#include <stdio.h>

typedef struct {
    unsigned moves, arcs, error_line;
    double clearance, deepest, ramp_start, ramp_end, feed_min, feed_max;
    int has_clearance, has_depth, has_ramp, has_feed;
    int xy_before_lift, rapid_below_top, ramp_up, machine_return;
} NcCheck;

const char *check_multicam_nc(FILE *file, NcCheck *result);

#endif
