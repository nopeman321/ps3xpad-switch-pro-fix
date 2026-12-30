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

/* PPU thread stack sizes */
#define XPAD_POLL_STACK_SIZE   0x3000U /* 12 KB */
#define XPAD_STOP_STACK_SIZE   0x2000U /*  8 KB */
#define XPAD_INJECT_STACK_SIZE 0x3000U /* 12 KB */

/* Boot settle and USBD retry timing */
#define USB_BOOT_SETTLE_SEC      3
#define USB_INIT_RETRIES         10
#define USB_INIT_RETRY_DELAY_SEC 3

/* Lifecycle phases for early-unload diagnostics (#7) */
typedef enum {
  XPAD_PHASE_STARTING = 0,
  XPAD_PHASE_BOOT_SETTLE = 1,
  XPAD_PHASE_USB_INIT = 2,
  XPAD_PHASE_POLL_LOOP = 3,
  XPAD_PHASE_STOPPED = 4
} xpad_lifecycle_phase_t;

static inline int32_t xpad_start_exit_code(int32_t thread_create_rc) {
  return (thread_create_rc == 0) ? 0 /* SYS_PRX_RESIDENT */ : 1 /* SYS_PRX_NO_RESIDENT */;
}

static inline const char *xpad_phase_unload_msg(uint8_t phase) {
  switch (phase) {
    case XPAD_PHASE_BOOT_SETTLE:
      return "unload requested during phase: boot settle";
    case XPAD_PHASE_USB_INIT:
      return "unload requested during phase: usb init";
    case XPAD_PHASE_POLL_LOOP:
      return "unload requested during phase: active poll loop";
    default:
      return "unload requested during phase: startup/stopped";
  }
}

static inline int32_t xpad_should_log_swpro_reject(uint16_t idVendor) {
  return (idVendor == 0x057EU) ? 1 : 0;
}

/* Mem-spoof stub prologue recognition & cave reuse validation (Blur ON->OFF->ON) */
static inline int32_t xpad_is_spoof_stub_prologue5(const uint32_t *w) {
  if (w == 0) {
    return 0;
  }
  return (w[0] == 0x7C0802A6u && /* mflr   r0         */
          w[1] == 0xF821FF81u && /* stdu   r1, -0x80  */
          w[2] == 0xF8010090u && /* std    r0, 0x90   */
          w[3] == 0xFBE10078u && /* std    r31, 0x78  */
          (w[4] == 0x7C7F1B78u || w[4] == 0x7C9F2378u)) ? 1 : 0;
}

static inline int32_t xpad_is_cave_reusable(const uint32_t *w) {
  if (w == 0) {
    return 0;
  }
  if (w[0] == 0u && w[1] == 0u && w[2] == 0u && w[3] == 0u && w[4] == 0u) {
    return 1;
  }
  return xpad_is_spoof_stub_prologue5(w);
}

static inline int32_t xpad_insn_match(uint32_t a, uint32_t b) {
  if (a == b) {
    return 1;
  }
  /* Allow differing 16-bit TOC displacements on r2-relative D-form instructions */
  if (((a ^ b) & 0xFFFF0000u) == 0 && (a & 0x001F0000u) == 0x00020000u) {
    return 1;
  }
  return 0;
}

static inline int32_t xpad_insn_match_relaxed(uint32_t a, uint32_t b) {
  uint32_t op;
  if (xpad_insn_match(a, b)) {
    return 1;
  }
  op = a >> 26;
  /* Allow differing stack-slot offsets on r1-relative std/stdu/ld/ldu (DS-form) */
  if ((op == 58u || op == 62u) &&
      ((a ^ b) & 0xFFFF0003u) == 0 &&
      (a & 0x001F0000u) == 0x00010000u) {
    return 1;
  }
  /* Allow differing stack-slot offsets on r1-relative lwz/stw (D-form) */
  if ((op == 32u || op == 36u) &&
      ((a ^ b) & 0xFFFF0000u) == 0 &&
      (a & 0x001F0000u) == 0x00010000u) {
    return 1;
  }
  return 0;
}

static inline int32_t xpad_sig_is_trivial(const uint32_t *buf, uint32_t n) {
  uint32_t k, non_zero = 0, unique_other = 0;
  if (buf == 0 || n < 2u) {
    return 1;
  }
  for (k = 0; k < n; k++) {
    if (buf[k] != 0u && buf[k] != 0xFFFFFFFFu && buf[k] != 0x60000000u) {
      non_zero++;
    }
    if (k > 0 && buf[k] != buf[0]) {
      unique_other = 1;
    }
  }
  return (non_zero < 3u || !unique_other) ? 1 : 0;
}

/* Manual DS3 spoof triggers: Capture ~1s hold (60 reports) & combo edge */
#define XPAD_CAPTURE_HOLD_REPORTS 60U

static inline int32_t xpad_capture_hold_step(uint8_t star_now, uint8_t is_xmb_now,
                                             uint8_t *io_prev, uint8_t *io_in_game,
                                             uint32_t *io_ticks, uint8_t *io_fired) {
  int32_t trigger = 0;
  if (star_now && !(*io_prev)) {
    if (!is_xmb_now) {
      *io_in_game = 1U;
      *io_ticks = 1U;
      *io_fired = 0U;
    } else {
      *io_in_game = 0U;
      *io_ticks = 0U;
      *io_fired = 0U;
    }
  } else if (star_now) {
    if (*io_in_game && !(*io_fired)) {
      if (++(*io_ticks) >= XPAD_CAPTURE_HOLD_REPORTS) {
        *io_fired = 1U;
        trigger = 1;
      }
    }
  } else {
    *io_in_game = 0U;
    *io_ticks = 0U;
    *io_fired = 0U;
  }
  *io_prev = star_now;
  return trigger;
}

static inline int32_t xpad_combo_edge_step(uint8_t combo_now, uint8_t is_xmb_now,
                                           uint8_t *io_prev) {
  int32_t trigger = 0;
  if (combo_now && !(*io_prev)) {
    if (!is_xmb_now) {
      trigger = 1;
    }
  }
  *io_prev = combo_now;
  return trigger;
}

#endif /* _XPAD_POLICY_H_ */
