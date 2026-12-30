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

/* Rumble 0x80110001 backoff & muted USB suppression */
#define RUMBLE_BACKOFF_INITIAL_TICKS 200U  /* 2s at 10ms poll tick */
#define RUMBLE_BACKOFF_MAX_TICKS     1000U /* 10s cap at 10ms poll tick */
#define RUMBLE_ERR_LOG_CAP           3U    /* max lifetime 0x80110001 logs per pad */

static inline int32_t xpad_should_send_rumble(uint32_t backoff_ticks, uint8_t is_bt,
                                              uint8_t was_nonzero, uint8_t cfg_enabled) {
  if (backoff_ticks > 0U) {
    return 0;
  }
  if (!cfg_enabled && !is_bt && !was_nonzero) {
    return 0;
  }
  return 1;
}

static inline uint32_t xpad_next_rumble_backoff(uint8_t *io_err_count) {
  uint32_t backoff;
  uint8_t prev = (io_err_count != 0) ? *io_err_count : 0U;
  if (prev == 0U) {
    backoff = RUMBLE_BACKOFF_INITIAL_TICKS;
  } else if (prev == 1U) {
    backoff = RUMBLE_BACKOFF_INITIAL_TICKS * 2U;
  } else if (prev == 2U) {
    backoff = RUMBLE_BACKOFF_INITIAL_TICKS * 4U;
  } else {
    backoff = RUMBLE_BACKOFF_MAX_TICKS;
  }
  if (io_err_count != 0 && *io_err_count < RUMBLE_ERR_LOG_CAP) {
    (*io_err_count)++;
  }
  return backoff;
}

/* xpad_game.c OPD validation & mem-spoof stub detection bounds */
static inline int32_t xpad_is_likely_valid_opd_vals(uintptr_t opd_addr,
                                                    uint32_t entry,
                                                    uint32_t toc) {
  if (opd_addr < 0x00010000u || opd_addr > 0x7FFFFFF8u || (opd_addr & 3u) != 0) {
    return 0;
  }
  if (entry < 0x00010000u || entry >= 0x80000000u || (entry & 3u) != 0) {
    return 0;
  }
  if (toc < 0x00010000u || toc >= 0x80000000u || (toc & 3u) != 0) {
    return 0;
  }
  if (entry == toc) {
    return 0;
  }
  /* Reject .sceStub.text Pattern A or Pattern B instruction pairs */
  if ((entry & 0xFFFF0000u) == 0x39800000u && (toc & 0xFFFF0000u) == 0x658C0000u) {
    return 0;
  }
  if ((entry & 0xFFFF0000u) == 0x3D800000u && (toc & 0xFFFF0000u) == 0x618C0000u) {
    return 0;
  }
  return 1;
}

static inline int32_t xpad_is_mem_spoof_stub_addr_valid(uint32_t entry) {
  /* 6-instruction read = 24 bytes: entry + 0x18 must not cross 0x80000000u */
  return (entry >= 0x00010000u && entry <= 0x7FFFFFE8u && (entry & 3u) == 0) ? 1 : 0;
}

static inline int32_t xpad_is_mem_spoof_stub_insns6(const uint32_t *insns) {
  if (insns == 0) {
    return 0;
  }
  return (insns[0] == 0x7C0802A6u && /* mflr   r0         */
          insns[1] == 0xF821FF81u && /* stdu   r1, -0x80  */
          insns[2] == 0xF8010090u && /* std    r0, 0x90   */
          insns[3] == 0xFBE10078u && /* std    r31, 0x78  */
          ((insns[4] == 0x7C7F1B78u && insns[5] == 0x48000065u) ||
           (insns[4] == 0x7C9F2378u && insns[5] == 0x4800003Du))) ? 1 : 0;
}

/* Ephemeral one-shot inject_thread retention policy (prevents lingering thread during game launches) */
static inline int32_t xpad_inject_thread_should_keep_polling(uint8_t running,
                                                              uint8_t ps3mapi_disabled,
                                                              uint8_t do_auto_spoof,
                                                              uint8_t auto_inject_prx,
                                                              uint8_t manual_req_pending) {
  if (!running || ps3mapi_disabled) {
    return 0;
  }
  return (do_auto_spoof || auto_inject_prx || manual_req_pending) ? 1 : 0;
}

/* Smart BT keepalive policy: suppress redundant keepalive when ACL TX is busy/queued */
static inline int32_t xpad_should_send_bt_keepalive(uint8_t is_bt,
                                                    uint8_t swpro_done,
                                                    uint8_t tx_idle,
                                                    uint32_t *io_timer) {
  if (io_timer == 0 || !is_bt || !swpro_done) {
    return 0;
  }
  if (++(*io_timer) < 100U) {
    return 0;
  }
  *io_timer = 0U;
  return tx_idle ? 1 : 0;
}

/* Zero-resident-thread one-shot AUTO mode policy:
 * Never spawn inject_thread at boot, in XMB, or during the first 25s of game
 * startup / sceNpTrophyRegisterContext(). Fire one-shot on the first digital
 * button press >= 25s (with a 45s hands-off fallback), then exit & join. */
#define XPAD_AUTO_CHECK_INTERVAL_USEC 2000000ULL  /* 2.0 s periodic XMB check */
#define XPAD_AUTO_MIN_BOOT_USEC       25000000ULL /* 25.0 s minimum trophy/boot silence */
#define XPAD_AUTO_FALLBACK_BOOT_USEC  45000000ULL /* 45.0 s hands-off fallback */

typedef struct {
  uint64_t last_check_usec;
  uint64_t game_enter_usec;
  uint8_t  in_game;
  uint8_t  session_fired;
} xpad_auto_oneshot_state_t;

static inline int32_t xpad_auto_oneshot_need_xmb_query(const xpad_auto_oneshot_state_t *st,
                                                       uint8_t do_auto,
                                                       uint8_t btn_pulse,
                                                       uint64_t now_usec) {
  if (st == 0 || !do_auto) {
    return 0;
  }
  if (st->in_game && !st->session_fired && btn_pulse &&
      (now_usec - st->game_enter_usec >= XPAD_AUTO_MIN_BOOT_USEC)) {
    return 1;
  }
  if (st->last_check_usec == 0ULL ||
      (now_usec - st->last_check_usec >= XPAD_AUTO_CHECK_INTERVAL_USEC)) {
    return 1;
  }
  return 0;
}

static inline int32_t xpad_auto_oneshot_update(xpad_auto_oneshot_state_t *st,
                                               uint8_t do_auto,
                                               uint8_t in_xmb,
                                               uint8_t btn_pulse,
                                               uint64_t now_usec,
                                               uint8_t *out_clear_stale) {
  uint64_t elapsed;
  if (out_clear_stale != 0) {
    *out_clear_stale = 0U;
  }
  if (st == 0) {
    return 0;
  }
  if (!do_auto) {
    st->last_check_usec = 0ULL;
    st->game_enter_usec = 0ULL;
    st->in_game = 0U;
    st->session_fired = 0U;
    return 0;
  }
  st->last_check_usec = now_usec;
  if (in_xmb) {
    if (st->in_game) {
      st->in_game = 0U;
      st->game_enter_usec = 0ULL;
      st->session_fired = 0U;
      if (out_clear_stale != 0) {
        *out_clear_stale = 1U;
      }
    }
    return 0;
  }
  if (!st->in_game) {
    st->in_game = 1U;
    st->game_enter_usec = now_usec;
    st->session_fired = 0U;
    return 0;
  }
  if (st->session_fired) {
    return 0;
  }
  elapsed = now_usec - st->game_enter_usec;
  if (elapsed < XPAD_AUTO_MIN_BOOT_USEC) {
    return 0;
  }
  if (btn_pulse || elapsed >= XPAD_AUTO_FALLBACK_BOOT_USEC) {
    st->session_fired = 1U;
    return 1;
  }
  return 0;
}

#endif /* _XPAD_POLICY_H_ */
