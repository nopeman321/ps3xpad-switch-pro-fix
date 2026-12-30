#ifndef _XPAD_POLICY_H_
#define _XPAD_POLICY_H_

#include <stdint.h>

/* Built-in cellUsbd LDD registration budget.
 * Retail PS3 cellUsbd accepts ~22 total extra LDDs across all plugins.
 * Capping built-in registrations at 16 (3 BT + 1 Switch + 2 X360W + 10 X360)
 * leaves ~6+ free slots for user entries and other plugins (prevents 0x801100FF). */
#define XPAD_BUILTIN_LDD_BUDGET 16

/* Poll interval constants (microseconds) */
#define XPAD_POLL_ACTIVE_USEC 10000U /* 10 ms (100 Hz) when a pad or BT dongle is present */
#define XPAD_POLL_IDLE_USEC   50000U /* 50 ms (20 Hz) when completely idle */

/* check_pad_status() cadence while at least one pad slot is active (25 * 10 ms = 250 ms) */
#define XPAD_PAD_STATUS_INTERVAL_TICKS 25U

static inline uint32_t xpad_poll_sleep_usec(uint8_t any_unit, uint8_t dongle_present) {
  return (any_unit == 0U && dongle_present == 0U)
           ? XPAD_POLL_IDLE_USEC
           : XPAD_POLL_ACTIVE_USEC;
}

static inline int32_t xpad_should_check_pad_status(int32_t active_pads, uint32_t *io_ticks) {
  if (io_ticks == 0) {
    return 0;
  }
  if (active_pads <= 0) {
    *io_ticks = XPAD_PAD_STATUS_INTERVAL_TICKS - 1U;
    return 0;
  }
  if (++(*io_ticks) >= XPAD_PAD_STATUS_INTERVAL_TICKS) {
    *io_ticks = 0U;
    return 1;
  }
  return 0;
}

static inline int32_t xpad_should_log_swpro_reject(uint16_t idVendor) {
  return (idVendor == 0x057EU) ? 1 : 0;
}

#endif /* _XPAD_POLICY_H_ */
