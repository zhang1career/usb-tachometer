#ifndef USB_TACH_TACH_H
#define USB_TACH_TACH_H

#include <stdint.h>

void tach_init(void);
void tach_poll(void);
void tach_snapshot(uint32_t *rpm_out);
void tach_snapshot_x100(uint32_t *rpm_x100_out);
uint32_t tach_now_ms_public(void);
void tach_on_command_read(char *out, uint16_t out_size);
void tach_on_command_cal_get(char *out, uint16_t out_size);
void tach_on_command_pin(char *out, uint16_t out_size);
uint8_t tach_cal_set_milli(int32_t scale_milli, int32_t offset_centi);
uint8_t tach_cfg_set(const char *pin, uint32_t ppr, uint8_t edge_fall);

#endif