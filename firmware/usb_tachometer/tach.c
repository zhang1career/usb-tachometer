#include "tach.h"
#include <ch554.h>
static __xdata char s_u32_tmp[12];

static void append_uint(char **pp, uint32_t v)
{
  char *tmp = s_u32_tmp;
  uint8_t i = 0;
  uint8_t j;
  char *p = *pp;

  if (v == 0U) {
    *p++ = '0';
    *pp = p;
    return;
  }
  while (v > 0U && i < (uint8_t)sizeof(s_u32_tmp)) {
    tmp[i++] = (char)('0' + (v % 10U));
    v /= 10U;
  }
  for (j = 0; j < i; j++) {
    *p++ = tmp[i - 1U - j];
  }
  *pp = p;
}

static void append_frac2(char **pp, uint32_t frac)
{
  char *p = *pp;
  if (frac < 10U) {
    *p++ = '0';
  }
  append_uint(&p, frac);
  *pp = p;
}

static void put_str(char **pp, const char *s)
{
  char *p = *pp;
  while (*s) {
    *p++ = *s++;
  }
  *pp = p;
}

#define TACH_STALE_MS       500U
#define TACH_RPM_WIN_MS     1000U
#define TACH_DEBOUNCE_MS    3U
/* ~10000 RPM at PPR=1: period ~= 6 ms */
#define TACH_PERIOD_MIN_MS  6U
#define TACH_SCALE_DEF      1000
#define TACH_SCALE_MIN      500
#define TACH_SCALE_MAX      1500
#define TACH_PIN_MASK       0x10U

static volatile __xdata uint32_t g_ms = 0;
static volatile __xdata uint32_t g_total_pulses = 0;
static volatile __xdata uint32_t g_interval_pulses = 0;
static volatile __xdata uint32_t g_last_edge_ms = 0;
static __xdata uint32_t g_last_read_ms = 0;

static __xdata uint8_t g_last_level = 1;
static __xdata uint32_t g_refractory_until_ms = 0;

static __xdata uint32_t g_ppr = 1;
static __xdata uint8_t g_edge_fall = 1;
static __xdata char g_pin_name[8] = "p1.4";

static __xdata int32_t g_scale_milli = TACH_SCALE_DEF;
static __xdata int32_t g_offset_centi = 0;
static __xdata uint8_t g_cal_valid = 0;
static __xdata uint16_t g_t2_snap = 0;

static __xdata uint32_t g_win_base_ms = 0;
static __xdata uint32_t g_win_base_total = 0;
static __xdata uint32_t g_rpm_cache_x100 = 0;
static __xdata uint8_t g_rpm_cache_valid = 0;
static __xdata uint32_t g_instant_rpm_x100 = 0;

static uint32_t tach_now_ms(void);

static void tach_update_instant_rpm(uint32_t period_ms)
{
  uint32_t rpm;

  if (period_ms < TACH_PERIOD_MIN_MS) {
    return;
  }
  rpm = 6000000UL / (g_ppr * period_ms);
  if (rpm <= 999999UL) {
    g_instant_rpm_x100 = rpm;
  }
}

static void tach_timer0_reload_1ms(void)
{
  uint16_t reload = (uint16_t)(0x10000UL - (FREQ_SYS / 12UL / 1000UL));

  TH0 = (uint8_t)(reload >> 8);
  TL0 = (uint8_t)(reload & 0xFF);
}

static void tach_sync_from_t2(void)
{
  uint16_t raw;
  uint16_t delta;

  EA = 0;
  raw = T2COUNT;
  EA = 1;
  if (raw >= g_t2_snap) {
    delta = raw - g_t2_snap;
  } else {
    delta = (uint16_t)((65536U - (uint32_t)g_t2_snap) + (uint32_t)raw);
  }
  g_t2_snap = raw;
  if (delta == 0U) {
    return;
  }
  {
    uint32_t now = tach_now_ms();
    uint32_t span;

    span = now - g_last_edge_ms;
    if (g_last_edge_ms != 0U && span > 0U) {
      uint32_t per = span / (uint32_t)delta;

      if (per == 0U) {
        per = 1U;
      }
      tach_update_instant_rpm(per);
    }
    g_total_pulses += (uint32_t)delta;
    g_interval_pulses += (uint32_t)delta;
    g_last_edge_ms = now;
  }
}

static void tach_t2_counter_init(void)
{
  TR2 = 0;
  T2CON = 0;
  T2COUNT = 0;
  g_t2_snap = 0;
  CP_RL2 = 0;
  C_T2 = 1;
  TR2 = 1;
}

static void tach_sample_edges(uint32_t now)
{
  uint8_t level = (P1 & TACH_PIN_MASK) ? 1U : 0U;

  if (g_edge_fall) {
    if (g_last_level != 0U && level == 0U && now >= g_refractory_until_ms) {
      if (g_last_edge_ms != 0U) {
        tach_update_instant_rpm(now - g_last_edge_ms);
      }
      g_total_pulses++;
      g_interval_pulses++;
      g_last_edge_ms = now;
      g_refractory_until_ms = now + TACH_DEBOUNCE_MS;
    }
  } else {
    if (g_last_level == 0U && level != 0U && now >= g_refractory_until_ms) {
      if (g_last_edge_ms != 0U) {
        tach_update_instant_rpm(now - g_last_edge_ms);
      }
      g_total_pulses++;
      g_interval_pulses++;
      g_last_edge_ms = now;
      g_refractory_until_ms = now + TACH_DEBOUNCE_MS;
    }
  }
  g_last_level = level;
}

static void tach_tick_ms_poll(void)
{
  if (TF0) {
    TF0 = 0;
    tach_timer0_reload_1ms();
    g_ms++;
  }
}

static uint32_t tach_now_ms(void)
{
  uint32_t t;
  EA = 0;
  t = g_ms;
  EA = 1;
  return t;
}

static void tach_rpm_window_refresh(uint32_t now)
{
  uint32_t dt_win;
  uint32_t pulses_win;
  uint32_t den;

  dt_win = now - g_win_base_ms;
  if (dt_win < TACH_RPM_WIN_MS) {
    return;
  }
  pulses_win = g_total_pulses - g_win_base_total;
  den = g_ppr * dt_win;
  if (den == 0U) {
    return;
  }
  g_rpm_cache_x100 = pulses_win * 6000000UL / den;
  if (g_rpm_cache_x100 > 999999UL) {
    g_rpm_cache_x100 = 999999UL;
  }
  g_rpm_cache_valid = 1U;
  g_win_base_ms = now;
  g_win_base_total = g_total_pulses;
}

void tach_init(void)
{
  /* Quasi-bidirectional input with on-chip pull-up (open-collector sensor). */
  P1_MOD_OC |= TACH_PIN_MASK;
  P1_DIR_PU |= TACH_PIN_MASK;
  TKEY_CTRL = 0;
  PIN_FUNC |= bT2_PIN_X;
  ADC_CFG &= (uint8_t)~(bADC_EN | bCMP_EN);
  g_last_level = (P1 & TACH_PIN_MASK) ? 1U : 0U;
  tach_t2_counter_init();

  TMOD &= (uint8_t)~0x03;
  TMOD |= 0x01;
  tach_timer0_reload_1ms();
  TR0 = 1;
  ET0 = 0;
  TF0 = 0;

  g_last_read_ms = tach_now_ms();
  g_win_base_ms = g_last_read_ms;
  g_win_base_total = 0U;
  g_rpm_cache_valid = 0U;
  g_rpm_cache_x100 = 0U;
  g_instant_rpm_x100 = 0U;
}

void tach_poll(void)
{
  uint32_t now;

  tach_tick_ms_poll();
  now = tach_now_ms();
  if (g_edge_fall) {
    tach_sync_from_t2();
    now = tach_now_ms();
  } else {
    tach_sample_edges(now);
  }
  tach_rpm_window_refresh(now);
}

uint32_t tach_now_ms_public(void)
{
  return tach_now_ms();
}

void tach_on_command_pin(char *out, uint16_t out_size)
{
  char *p = out;
  uint8_t level = (P1 & TACH_PIN_MASK) ? 1U : 0U;

  (void)out_size;
  put_str(&p, "LEVEL,");
  *p++ = level ? '1' : '0';
  if (g_edge_fall) {
    tach_sync_from_t2();
  }
  put_str(&p, ",TOTAL,");
  append_uint(&p, g_total_pulses);
  put_str(&p, ",T2,");
  append_uint(&p, (uint32_t)T2COUNT);
  put_str(&p, ",EDGE,");
  put_str(&p, g_edge_fall ? "FALL" : "RISE");
  *p++ = '\r';
  *p++ = '\n';
  *p = '\0';
}

static uint32_t tach_apply_cal_x100(uint32_t raw_x100)
{
  int32_t scaled;

  if (g_cal_valid == 0U) {
    return raw_x100;
  }
  scaled = (int32_t)((raw_x100 * (uint32_t)g_scale_milli) / 1000U);
  scaled += g_offset_centi;
  if (scaled < 0) {
    return 0U;
  }
  return (uint32_t)scaled;
}

void tach_snapshot_x100(uint32_t *rpm_x100_out)
{
  uint32_t now;
  uint32_t raw_x100 = 0U;

  if (rpm_x100_out == 0) {
    return;
  }
  if (g_edge_fall) {
    tach_sync_from_t2();
  }
  now = tach_now_ms();
  if (g_last_edge_ms != 0U && (now - g_last_edge_ms) <= TACH_STALE_MS) {
    raw_x100 = g_instant_rpm_x100;
  }
  *rpm_x100_out = tach_apply_cal_x100(raw_x100);
}

void tach_snapshot(uint32_t *rpm_out)
{
  uint32_t adj_x100;

  if (rpm_out == 0) {
    return;
  }
  tach_snapshot_x100(&adj_x100);
  *rpm_out = (adj_x100 + 50UL) / 100UL;
  if (*rpm_out > 999999UL) {
    *rpm_out = 999999UL;
  }
}

void tach_on_command_read(char *out, uint16_t out_size)
{
  uint32_t pulses;
  uint32_t now;
  uint32_t dt_ms;
  uint32_t rpm_x100 = 0;
  uint32_t adj_x100;
  uint8_t stale = 1;

  if (g_edge_fall) {
    tach_sync_from_t2();
  }
  EA = 0;
  pulses = g_interval_pulses;
  g_interval_pulses = 0U;
  EA = 1;

  now = tach_now_ms();
  dt_ms = now - g_last_read_ms;
  if (dt_ms == 0U) {
    dt_ms = 1U;
  }
  g_last_read_ms = now;

  tach_rpm_window_refresh(now);
  if (g_last_edge_ms != 0U && (now - g_last_edge_ms) <= TACH_STALE_MS) {
    stale = 0;
    rpm_x100 = g_instant_rpm_x100;
  }

  {
    char *p = out;

    (void)out_size;
    adj_x100 = tach_apply_cal_x100(rpm_x100);
    put_str(&p, "RPM,");
    append_uint(&p, adj_x100 / 100U);
    *p++ = '.';
    append_frac2(&p, adj_x100 % 100U);
    put_str(&p, ",RAW_RPM,");
    append_uint(&p, rpm_x100 / 100U);
    *p++ = '.';
    append_frac2(&p, rpm_x100 % 100U);
    put_str(&p, ",CAL,");
    *p++ = g_cal_valid ? '1' : '0';
    put_str(&p, ",SCALE_MILLI,");
    append_uint(&p, (uint32_t)g_scale_milli);
    put_str(&p, ",OFFSET_CENTI,");
    append_uint(&p, (uint32_t)g_offset_centi);
    put_str(&p, ",PPR,");
    append_uint(&p, g_ppr);
    put_str(&p, ",PIN,");
    put_str(&p, g_pin_name);
    put_str(&p, ",PULSES,");
    append_uint(&p, pulses);
    put_str(&p, ",DT_MS,");
    append_uint(&p, dt_ms);
    put_str(&p, ",TOTAL,");
    append_uint(&p, g_total_pulses);
    put_str(&p, ",EDGE,");
    put_str(&p, g_edge_fall ? "FALL" : "RISE");
    put_str(&p, ",STALE,");
    *p++ = stale ? '1' : '0';
    *p++ = '\r';
    *p++ = '\n';
    *p = '\0';
  }
}

void tach_on_command_cal_get(char *out, uint16_t out_size)
{
  char *p = out;

  (void)out_size;
  put_str(&p, "CAL,");
  *p++ = g_cal_valid ? '1' : '0';
  put_str(&p, ",SCALE_MILLI,");
  append_uint(&p, (uint32_t)g_scale_milli);
  put_str(&p, ",OFFSET_CENTI,");
  append_uint(&p, (uint32_t)g_offset_centi);
  put_str(&p, ",PPR,");
  append_uint(&p, g_ppr);
  put_str(&p, ",PIN,");
  put_str(&p, g_pin_name);
  put_str(&p, ",PERSISTED,ram\r\n");
  *p = '\0';
}

uint8_t tach_cal_set_milli(int32_t scale_milli, int32_t offset_centi)
{
  if (scale_milli < TACH_SCALE_MIN || scale_milli > TACH_SCALE_MAX) {
    return 1U;
  }
  g_scale_milli = scale_milli;
  g_offset_centi = offset_centi;
  g_cal_valid = 1U;
  return 0U;
}

uint8_t tach_cfg_set(const char *pin, uint32_t ppr, uint8_t edge_fall)
{
  if (ppr == 0U || pin == 0) {
    return 1U;
  }
  {
    uint8_t i = 0;
    while (pin[i] != '\0' && i < sizeof(g_pin_name) - 1U) {
      g_pin_name[i] = pin[i];
      i++;
    }
    g_pin_name[i] = '\0';
  }
  g_pin_name[sizeof(g_pin_name) - 1U] = '\0';
  g_ppr = ppr;
  g_edge_fall = edge_fall;
  return 0U;
}