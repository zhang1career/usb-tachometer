/* Minimal delay from WCH debug.c (no UART printf). */
#include <stdint.h>
#include "ch554.h"
#include "debug.h"

void mDelayuS(uint16_t n)
{
#ifdef FREQ_SYS
#if FREQ_SYS <= 6000000
  n >>= 2;
#endif
#if FREQ_SYS <= 3000000
  n >>= 2;
#endif
#if FREQ_SYS <= 750000
  n >>= 4;
#endif
#endif
  while (n) {
    ++SAFE_MOD;
#ifdef FREQ_SYS
#if FREQ_SYS >= 14000000
    ++SAFE_MOD;
#endif
#if FREQ_SYS >= 16000000
    ++SAFE_MOD;
#endif
#if FREQ_SYS >= 18000000
    ++SAFE_MOD;
#endif
#if FREQ_SYS >= 20000000
    ++SAFE_MOD;
#endif
#if FREQ_SYS >= 22000000
    ++SAFE_MOD;
#endif
#if FREQ_SYS >= 24000000
    ++SAFE_MOD;
#endif
#if FREQ_SYS >= 26000000
    ++SAFE_MOD;
#endif
#if FREQ_SYS >= 28000000
    ++SAFE_MOD;
#endif
#if FREQ_SYS >= 30000000
    ++SAFE_MOD;
#endif
#if FREQ_SYS >= 32000000
    ++SAFE_MOD;
#endif
#endif
    --n;
  }
}

void mDelaymS(uint16_t n)
{
  while (n) {
    mDelayuS(1000);
    --n;
  }
}