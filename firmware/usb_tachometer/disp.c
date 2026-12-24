#include "disp.h"

#ifndef DISP_GOLDEN_HOST
#include "tach.h"
#include <ch554.h>
#endif

#define DISP_SYNC 0xA5U
#define DISP_PIN_TX_MASK 0x80U

static uint8_t disp_digit_len(uint32_t v)
{
  uint8_t n = 0;

  if (v == 0U) {
    return 1U;
  }
  while (v > 0U) {
    n++;
    v /= 10U;
  }
  return n;
}

static uint8_t disp_signed_width(int32_t value)
{
  uint8_t n;

  for (n = 1U; n <= DISP_PROTO_VALUE_MAX; n++) {
    uint8_t bits = (uint8_t)(n * 8U - 1U);
    int32_t maxv = (int32_t)(((uint32_t)1U << bits) - 1U);
    int32_t minv = -maxv - 1;

    if (value >= minv && value <= maxv) {
      return n;
    }
  }
  return DISP_PROTO_VALUE_MAX;
}

uint8_t disp_frame_encode(int32_t value, uint8_t display_len, uint8_t decimals, uint8_t *out)
{
  uint8_t len = disp_signed_width(value);
  uint8_t i;
  uint8_t xor_acc;
  uint32_t bits;

  out[0] = DISP_SYNC;
  out[1] = len;
  out[2] = display_len;
  out[3] = decimals;
  xor_acc = (uint8_t)(len ^ display_len ^ decimals);

  bits = (uint32_t)value;

  {
    uint8_t raw[DISP_PROTO_VALUE_MAX];
    uint8_t n;

    for (n = 0U; n < DISP_PROTO_VALUE_MAX; n++) {
      raw[DISP_PROTO_VALUE_MAX - 1U - n] = (uint8_t)bits;
      bits >>= 8;
    }
    for (i = 0U; i < len; i++) {
      uint8_t byte_val = raw[(uint8_t)(DISP_PROTO_VALUE_MAX - len + i)];

      out[(uint8_t)(4U + i)] = byte_val;
      xor_acc ^= byte_val;
    }
  }
  out[(uint8_t)(4U + len)] = xor_acc;
  return (uint8_t)(5U + len);
}

#ifndef DISP_GOLDEN_HOST

static __xdata uint8_t s_tx_buf[DISP_PROTO_PACKET_MAX];
static __xdata uint8_t s_tx_len;
static __xdata uint8_t s_tx_pos;
static __xdata uint8_t s_tx_busy;
static __xdata uint32_t s_last_tx_ms;

void disp_uart_init(void)
{
  PIN_FUNC &= (uint8_t)~bUART1_PIN_X;
  P1_MOD_OC &= (uint8_t)~DISP_PIN_TX_MASK;
  P1_DIR_PU |= DISP_PIN_TX_MASK;

  U1SM0 = 0;
  U1SMOD = 1;
  U1REN = 0;
  SBAUD1 = (uint8_t)(256U - FREQ_SYS / 16UL / 9600UL);

  s_tx_len = 0U;
  s_tx_pos = 0U;
  s_tx_busy = 0U;
  s_last_tx_ms = 0U;
}

static void disp_start_tx(const uint8_t *buf, uint8_t len)
{
  if (s_tx_busy != 0U || len == 0U) {
    return;
  }
  {
    uint8_t i;

    for (i = 0U; i < len; i++) {
      s_tx_buf[i] = buf[i];
    }
  }
  s_tx_len = len;
  s_tx_pos = 0U;
  s_tx_busy = 1U;
  SBUF1 = s_tx_buf[s_tx_pos++];
}

void disp_uart_tx_isr(void)
{
  if (s_tx_busy == 0U) {
    return;
  }
  if (s_tx_pos < s_tx_len) {
    SBUF1 = s_tx_buf[s_tx_pos++];
  } else {
    s_tx_busy = 0U;
  }
}

static void disp_send_rpm_snapshot(uint32_t now_ms)
{
  uint32_t rpm_x100;
  uint32_t tenths;
  int32_t value;
  uint8_t decimals;
  uint8_t display_len;
  uint8_t packet[DISP_PROTO_PACKET_MAX];
  uint8_t n;

  tach_snapshot_x100(&rpm_x100);
  tenths = (rpm_x100 + 5UL) / 10UL;
  if (tenths > 99999UL) {
    tenths = 99999UL;
  }
  value = (int32_t)tenths;
  if (tenths == 0U) {
    decimals = 0U;
    display_len = 1U;
  } else {
    decimals = 1U;
    display_len = disp_digit_len(tenths);
  }
  n = disp_frame_encode(value, display_len, decimals, packet);
  s_last_tx_ms = now_ms;
  disp_start_tx(packet, n);
}

uint8_t disp_tx_idle(void)
{
  return (uint8_t)(s_tx_busy == 0U);
}

void disp_poll(void)
{
  uint32_t now;

  now = tach_now_ms_public();
  if (s_tx_busy != 0U) {
    return;
  }
  if (s_last_tx_ms == 0U) {
    disp_send_rpm_snapshot(now);
    return;
  }
  if ((now - s_last_tx_ms) >= DISP_TX_PERIOD_MS) {
    disp_send_rpm_snapshot(now);
  }
}

#endif /* !DISP_GOLDEN_HOST */

#ifdef DISP_GOLDEN_HOST
#include <stdio.h>

static int host_digit_len(uint32_t v)
{
  return (int)disp_digit_len(v);
}

int main(void)
{
  static const struct {
    int32_t value;
  } cases[] = {
      {0}, {127}, {128}, {200}, {10000}, {32768},
  };
  uint8_t i;
  int failed = 0;

  for (i = 0U; i < (uint8_t)(sizeof(cases) / sizeof(cases[0])); i++) {
    uint8_t buf[DISP_PROTO_PACKET_MAX];
    uint8_t n;
    uint8_t j;
    int32_t v = cases[i].value;

    n = disp_frame_encode(v, (uint8_t)host_digit_len((uint32_t)v), 0U, buf);
    printf("%ld", (long)v);
    for (j = 0U; j < n; j++) {
      printf(" %02x", buf[j]);
    }
    printf("\n");
  }
  return failed;
}
#endif