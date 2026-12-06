#ifndef SHEETFIT_UPDATE_H
#define SHEETFIT_UPDATE_H

#include <stdint.h>

#define SHEETFIT_MAJOR 1
#define SHEETFIT_MINOR 58

enum { SHEETFIT_UPDATE_PROMPT=0x8030, SHEETFIT_UPDATE_INSTALL=0x8031 };
void check_for_update(void *window);
int install_sheetfit_update(void);
void *start_cutlist_import(const uint16_t *path);
#endif
