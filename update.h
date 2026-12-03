#ifndef SHEETFIT_UPDATE_H
#define SHEETFIT_UPDATE_H

#include <stdint.h>

#define SHEETFIT_VERSION u"1.48"

void check_for_update(void);
void *start_cutlist_import(const uint16_t *path);
#endif
