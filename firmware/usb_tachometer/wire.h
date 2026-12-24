#ifndef USB_TACH_WIRE_H
#define USB_TACH_WIRE_H

#include <stdint.h>

void wire_cal_init(void);
void wire_init(void);
void wire_rx_byte(uint8_t b);
void cdc_send(const char *msg);

#endif