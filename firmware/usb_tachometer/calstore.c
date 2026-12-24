#include "calstore.h"
#include <stdint.h>

#ifndef CALSTORE_HOST
#include <ch554.h>
#define FLASH_XDATA __xdata
#else
#define DATA_FLASH_ADDR 0xC000U
#define FLASH_XDATA
static uint8_t sim_flash[128];
#endif

/*
 * A-CAL-ROM-3: 8 slots x 11 B append log; skip if scale/offset unchanged;
 * byte program only when different; no sector erase; max valid seq wins.
 */

#define REC_LEN 11U
#define SLOT_N  4U

static FLASH_XDATA uint8_t s_persisted;
static FLASH_XDATA uint16_t s_seq;
__xdata int32_t g_calstore_req_sm;
__xdata int32_t g_calstore_req_oc;
__xdata int32_t g_calstore_loaded_sm;
__xdata int32_t g_calstore_loaded_oc;
static FLASH_XDATA uint8_t s_work[REC_LEN];
static FLASH_XDATA uint8_t s_wrote;
static FLASH_XDATA uint8_t s_write_any;

static uint16_t phys(uint8_t slot, uint8_t off)
{
  return (uint16_t)(0xC000U + ((uint16_t)((uint16_t)slot * REC_LEN + off) << 1));
}

#ifndef CALSTORE_HOST
static uint8_t rom_rb(uint16_t a)
{
  ROM_ADDR = a;
  ROM_CTRL = ROM_CMD_READ;
  return ROM_DATA_L;
}
#else
static uint8_t rom_rb(uint16_t a)
{
  uint8_t i = (uint8_t)((a - DATA_FLASH_ADDR) >> 1);
  return i < sizeof(sim_flash) ? sim_flash[i] : 0xFFU;
}
#endif

static uint8_t cks(const uint8_t *r)
{
  uint8_t x = 0;
  uint8_t i;
  for (i = 0U; i < 10U; i++) {
    x ^= r[i];
  }
  return x;
}

static void rec_pack(uint8_t *r, uint16_t seq, int32_t sm, int32_t oc)
{
  r[0] = CALSTORE_MAGIC;
  r[1] = CALSTORE_VERSION;
  r[2] = (uint8_t)(seq & 0xFFU);
  r[3] = (uint8_t)(seq >> 8);
  r[4] = (uint8_t)((uint16_t)sm & 0xFFU);
  r[5] = (uint8_t)((uint16_t)sm >> 8);
  r[6] = (uint8_t)((uint32_t)oc & 0xFFU);
  r[7] = (uint8_t)(((uint32_t)oc >> 8) & 0xFFU);
  r[8] = (uint8_t)(((uint32_t)oc >> 16) & 0xFFU);
  r[9] = (uint8_t)(((uint32_t)oc >> 24) & 0xFFU);
  r[10] = cks(r);
}

static uint8_t slot_ok(uint8_t slot, uint8_t *r, uint16_t *seq, int32_t *sm, int32_t *oc)
{
  uint8_t i;
  uint16_t su;
  int32_t off;

  for (i = 0U; i < REC_LEN; i++) {
    r[i] = rom_rb(phys(slot, i));
  }
  if (r[0] != CALSTORE_MAGIC || r[1] != CALSTORE_VERSION || r[10] != cks(r)) {
    return 0U;
  }
  su = (uint16_t)r[4] | ((uint16_t)r[5] << 8);
  if (su < 500U || su > 1500U) {
    return 0U;
  }
  off = (int32_t)((uint32_t)r[6] | ((uint32_t)r[7] << 8) | ((uint32_t)r[8] << 16) |
                  ((uint32_t)r[9] << 24));
  if (off < CALSTORE_OFFSET_MIN || off > CALSTORE_OFFSET_MAX) {
    return 0U;
  }
  *seq = (uint16_t)r[2] | ((uint16_t)r[3] << 8);
  *sm = (int32_t)su;
  *oc = off;
  return 1U;
}

static uint8_t newer(uint16_t c, uint16_t b)
{
  return (uint16_t)(c - b) < 0x8000U;
}

static uint8_t i32_eq(int32_t a, int32_t b)
{
  return (a == b) ? 1U : 0U;
}

static void find_best(uint8_t *have, uint8_t *slot, uint16_t *seq, int32_t *sm, int32_t *oc)
{
  uint8_t s;
  uint8_t h = 0U;
  uint8_t bs = 0U;
  uint16_t bq = 0U;
  int32_t bsm = 1000;
  int32_t boc = 0;
  uint16_t q;
  int32_t os;
  int32_t om;

  for (s = 0U; s < SLOT_N; s++) {
    if (slot_ok(s, s_work, &q, &om, &os) == 0U) {
      continue;
    }
    if (h == 0U || newer(q, bq)) {
      h = 1U;
      bs = s;
      bq = q;
      bsm = om;
      boc = os;
    }
  }
  *have = h;
  *slot = bs;
  *seq = bq;
  *sm = bsm;
  *oc = boc;
}

#ifndef CALSTORE_HOST
static uint8_t we_on(void)
{
  uint8_t g;
  EA = 0;
  SAFE_MOD = 0x55;
  SAFE_MOD = 0xAA;
  GLOBAL_CFG |= bDATA_WE;
  g = GLOBAL_CFG;
  EA = 1;
  return (g & bDATA_WE) != 0U;
}

static void we_off(void)
{
  EA = 0;
  SAFE_MOD = 0x55;
  SAFE_MOD = 0xAA;
  GLOBAL_CFG &= (uint8_t)~(bDATA_WE | bCODE_WE);
  EA = 1;
}

static uint8_t rom_wb(uint16_t a, uint8_t b)
{
  uint8_t rb;
  ROM_ADDR = a;
  ROM_DATA_L = b;
  if ((ROM_STATUS & bROM_ADDR_OK) == 0U) {
    return 0U;
  }
  ROM_CTRL = ROM_CMD_WRITE;
  if ((ROM_STATUS & bROM_CMD_ERR) != 0U) {
    return 0U;
  }
  ROM_ADDR = a;
  ROM_CTRL = ROM_CMD_READ;
  rb = ROM_DATA_L;
  return rb == b;
}
#else
static uint8_t we_on(void)
{
  return 1U;
}
static void we_off(void)
{
}
static uint8_t rom_wb(uint16_t a, uint8_t b)
{
  uint8_t i = (uint8_t)((a - DATA_FLASH_ADDR) >> 1);
  if (i >= sizeof(sim_flash)) {
    return 0U;
  }
  sim_flash[i] = b;
  return 1U;
}
#endif

static uint8_t write_slot(uint8_t slot, const uint8_t *packed)
{
  uint8_t i;
  uint8_t c;
  uint16_t a;

  s_write_any = 0U;
  if (we_on() == 0U) {
    return 0U;
  }
  for (i = 0U; i < REC_LEN; i++) {
    a = phys(slot, i);
    c = rom_rb(a);
    if (c != packed[i]) {
      if (rom_wb(a, packed[i]) == 0U) {
        we_off();
        return 0U;
      }
      s_write_any = 1U;
    }
  }
  we_off();
  return 1U;
}

void calstore_load(void)
{
  uint8_t have;
  uint8_t slot;
  uint16_t seq;
  int32_t sm;
  int32_t oc;

  find_best(&have, &slot, &seq, &sm, &oc);
  s_seq = seq;
  g_calstore_loaded_sm = sm;
  g_calstore_loaded_oc = oc;
  s_persisted = have != 0U ? CALSTORE_PERSIST_ROM : CALSTORE_PERSIST_NONE;
}

uint8_t calstore_commit_req(void)
{
  uint8_t have;
  uint8_t bs;
  uint16_t bq;
  int32_t bsm;
  int32_t boc;
  uint8_t ns;
  uint16_t nq;

  s_wrote = 0U;
  find_best(&have, &bs, &bq, &bsm, &boc);
  if (have != 0U && i32_eq(g_calstore_req_sm, bsm) && i32_eq(g_calstore_req_oc, boc)) {
    s_persisted = CALSTORE_PERSIST_ROM;
    s_seq = bq;
    return 0U;
  }
  ns = have != 0U ? (uint8_t)((bs + 1U) % SLOT_N) : 0U;
  nq = have != 0U ? (uint16_t)(bq + 1U) : 1U;
  rec_pack(s_work, nq, g_calstore_req_sm, g_calstore_req_oc);
  if (write_slot(ns, s_work) == 0U) {
    return 1U;
  }
  s_wrote = s_write_any;
  s_persisted = CALSTORE_PERSIST_ROM;
  s_seq = nq;
  g_calstore_loaded_sm = g_calstore_req_sm;
  g_calstore_loaded_oc = g_calstore_req_oc;
  return 0U;
}

uint8_t calstore_last_write_done(void)
{
  return s_wrote;
}

uint8_t calstore_persisted(void)
{
  return s_persisted;
}

uint16_t calstore_seq(void)
{
  return s_seq;
}