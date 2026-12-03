#ifndef SHEETFIT_ROUTER_USB_H
#define SHEETFIT_ROUTER_USB_H
#include <stdint.h>
typedef struct {void *device,*usb;} RouterUsb;
int router_usb_open(RouterUsb *);
void router_usb_close(RouterUsb *);
int router_usb_exchange(void *,uint8_t *,unsigned,const uint8_t *,unsigned);
#endif
