#ifndef SHEETFIT_OFFLINE_SEND_H
#define SHEETFIT_OFFLINE_SEND_H
#include "sim.h"

/* Send a simulation trace to the fixed local test pipe. Returns an error or NULL. */
const char *offline_send(const CamSim *sim);
const char *offline_send_multicam(const CamSim *sim);

const char *send_to_router(const CamSim *sim,char name[9]);
#endif
