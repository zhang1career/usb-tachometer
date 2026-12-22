#include "wire.h"
#include "tach.h"
#include <ch554.h>
#include <ch554_usb.h>

extern volatile __idata uint8_t UpPoint2_Busy;
extern __xdata uint8_t Ep2Buffer[2 * MAX_PACKET_SIZE];
#define LINE_MAX 96

static uint8_t str_eq(const char *a, const char *b)
{
  while (*a && *b) {
    if (*a != *b) {
      return 0U;
    }
    a++;
    b++;
  }
  return (*a == '\0' && *b == '\0') ? 1U : 0U;
}

static uint8_t str_prefix(const char *s, const char *pfx, uint8_t n)
{
  uint8_t i = 0;
  while (i < n) {
    if (s[i] != pfx[i]) {
      return 0U;
    }
    i++;
  }
  return 1U;
}

static const char *find_substr(const char *hay, const char *needle)
{
  const char *h;
  const char *n;

  if (hay == 0 || needle == 0 || *needle == '\0') {
    return hay;
  }
  while (*hay) {
    h = hay;
    n = needle;
    while (*h && *n && *h == *n) {
      h++;
      n++;
    }
    if (*n == '\0') {
      return hay;
    }
    hay++;
  }
  return 0;
}

static int32_t parse_i32(const char *s)
{
  int32_t v = 0;
  uint8_t neg = 0U;

  if (s == 0) {
    return 0;
  }
  if (*s == '-') {
    neg = 1U;
    s++;
  }
  while (*s >= '0' && *s <= '9') {
    v = (v * 10) + (int32_t)(*s - '0');
    s++;
  }
  return neg ? -v : v;
}

static __xdata char s_line[LINE_MAX];
static uint8_t s_line_len = 0;
static __xdata char s_resp[160];

static void wire_dispatch(char *line)
{

  while (*line == ' ' || *line == '\t') {
    line++;
  }

  if (str_prefix(line, "*IDN?", 5)) {
    cdc_send("USB-TACH,CH552E,0.1.0-m4\r\n");
    return;
  }
  if (str_eq(line, "TACH:READ?")) {
    tach_on_command_read(s_resp, sizeof(s_resp));
    cdc_send(s_resp);
    return;
  }
  if (str_eq(line, "TACH:CAL:GET?")) {
    tach_on_command_cal_get(s_resp, sizeof(s_resp));
    cdc_send(s_resp);
    return;
  }
  if (str_eq(line, "TACH:PIN?")) {
    tach_on_command_pin(s_resp, sizeof(s_resp));
    cdc_send(s_resp);
    return;
  }
  if (str_prefix(line, "TACH:CAL:SET", 12)) {
    int32_t sm = 0;
    int32_t oc = 0;
    const char *p = line + 12;
    {
      const char *q = find_substr(p, "SCALE_MILLI,");
      if (q) {
        sm = parse_i32(q + 12);
      }
      q = find_substr(p, "OFFSET_CENTI,");
      if (q) {
        oc = parse_i32(q + 13);
      }
    }
    if (tach_cal_set_milli(sm, oc) != 0U) {
      cdc_send("ERR,1,cal_range\r\n");
      return;
    }
    cdc_send("OK persisted=ram\r\n");
    return;
  }
  if (str_prefix(line, "TACH:CFG:SET", 12)) {
    char pin[12] = "p1.4";
    uint32_t ppr = 1;
    uint8_t fall = 1U;
    const char *pp;
    pp = find_substr(line, "PIN,");
    if (pp) {
      uint8_t i = 0;
      pp += 4;
      while (*pp && *pp != ',' && i < sizeof(pin) - 1U) {
        pin[i++] = *pp++;
      }
      pin[i] = '\0';
    }
    pp = find_substr(line, "PPR,");
    if (pp) {
      ppr = (uint32_t)parse_i32(pp + 4);
    }
    if (find_substr(line, "EDGE,RISE")) {
      fall = 0U;
    }
    if (tach_cfg_set(pin, ppr, fall) != 0U) {
      cdc_send("ERR,2,cfg\r\n");
      return;
    }
    cdc_send("OK\r\n");
    return;
  }
  cdc_send("ERR,9,unknown_cmd\r\n");
}

static void cdc_send_chunk(const char *buf, uint16_t len)
{
  uint16_t i;

  while (UpPoint2_Busy) {
    ;
  }
  for (i = 0; i < len; i++) {
    Ep2Buffer[MAX_PACKET_SIZE + i] = buf[i];
  }
  UEP2_T_LEN = len;
  UEP2_CTRL = (UEP2_CTRL & (uint8_t)~MASK_UEP_T_RES) | UEP_T_RES_ACK;
  UpPoint2_Busy = 1;
}

void cdc_send(const char *msg)
{
  uint16_t total;
  uint16_t off;

  if (msg == 0) {
    return;
  }
  total = 0;
  while (msg[total] != '\0') {
    total++;
  }
  if (total == 0U) {
    return;
  }
  off = 0;
  while (off < total) {
    uint16_t chunk = total - off;
    if (chunk > MAX_PACKET_SIZE) {
      chunk = MAX_PACKET_SIZE;
    }
    cdc_send_chunk(msg + off, chunk);
    off += chunk;
  }
}

void wire_init(void)
{
  s_line_len = 0;
}

void wire_rx_byte(uint8_t b)
{
  if (b == '\r') {
    return;
  }
  if (b == '\n') {
    s_line[s_line_len] = '\0';
    if (s_line_len > 0U) {
      wire_dispatch(s_line);
    }
    s_line_len = 0;
    return;
  }
  if (s_line_len + 1U >= LINE_MAX) {
    s_line_len = 0;
    return;
  }
  s_line[s_line_len++] = (char)b;
}