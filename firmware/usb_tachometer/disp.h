#ifndef USB_TACH_DISP_H
#define USB_TACH_DISP_H

#include <stdint.h>

#define DISP_PROTO_VALUE_MAX 8U
#define DISP_PROTO_PACKET_MAX (4U + DISP_PROTO_VALUE_MAX + 1U)
#define DISP_TX_PERIOD_MS    1000U

void disp_uart_init(void);
void disp_poll(void);
uint8_t disp_tx_idle(void);

/* display-digits wire packet; returns total byte count (incl. checksum). */
uint8_t disp_frame_encode(int32_t value, uint8_t display_len, uint8_t decimals, uint8_t *out);

/* Called from UART1 ISR after clearing U1TI. */
void disp_uart_tx_isr(void);

#endif