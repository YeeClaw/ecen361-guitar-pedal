/**
 * @file  storage.c
 * @brief Storage streamer. See storage.h.
 */
#include "storage.h"
#include "audio_io.h"
#include "fatfs.h"
#include "loop_engine.h"
#include "looper_config.h"
#include "main.h"
#include <string.h>

#define LOOP_FILE    "LOOP.RAW"
#define WSTAGE_LEN   2048u /* samples per f_write at most (4 KiB) */
#define RSTAGE_LEN   1024u /* samples per f_read at most (2 KiB) */
#define READ_MIN     512u  /* do not read until this much FIFO space is free */
#define MAX_OVERDUBS 4u
#define BLOCKS_PER_SERVICE 32u

/* ---- Record FIFO: audio ISR -> main loop ---- */

typedef struct {
  uint32_t abs;
  int16_t  s[AUDIO_BLOCK];
} rec_block_t;

static rec_block_t       rec_fifo[REC_FIFO_BLOCKS];
static volatile uint32_t rec_head; /* ISR only */
static volatile uint32_t rec_tail; /* main only */
static volatile uint32_t rec_overruns;

void ss_push_block(uint32_t abs, const int16_t* s) {
  uint32_t h = rec_head;
  if (h - rec_tail >= REC_FIFO_BLOCKS) {
    rec_overruns++;
    return;
  }
  rec_block_t* b = &rec_fifo[h % REC_FIFO_BLOCKS];
  b->abs = abs;
  memcpy(b->s, s, sizeof b->s);
  __DMB();
  rec_head = h + 1u;
}

/* ---- Playback FIFO: main loop -> audio ISR ---- */

static int16_t           pb_fifo[PB_FIFO_SAMPLES];
static volatile uint32_t pb_head; /* main only */
static volatile uint32_t pb_tail; /* ISR only */

static uint32_t pb_take(int16_t* dst, uint32_t n) {
  uint32_t t     = pb_tail;
  uint32_t avail = pb_head - t;
  if (n > avail) {
    n = avail;
  }
  if (dst != NULL) {
    for (uint32_t i = 0; i < n; i++) {
      dst[i] = pb_fifo[(t + i) & (PB_FIFO_SAMPLES - 1u)];
    }
  }
  __DMB();
  pb_tail = t + n;
  return n;
}

uint32_t ss_pb_read(int16_t* dst, uint32_t n) { return pb_take(dst, n); }
uint32_t ss_pb_skip(uint32_t n) { return pb_take(NULL, n); }

static uint32_t pb_free(void) {
  return PB_FIFO_SAMPLES - (pb_head - pb_tail);
}

static void pb_put(const int16_t* src, uint32_t n) {
  uint32_t h = pb_head;
  for (uint32_t i = 0; i < n; i++) {
    pb_fifo[(h + i) & (PB_FIFO_SAMPLES - 1u)] = src[i];
  }
  __DMB();
  pb_head = h + n;
}

/** Empty the playback FIFO. The engine must not be playing. */
static void pb_reset(void) {
  while (!le_is_idle()) {
  }
  pb_head = pb_tail;
}

/* ---- Spans of sample time to keep ---- */

typedef struct {
  uint32_t t0;
  uint32_t t1;      /* valid when !open */
  bool     open;
  uint32_t loop_t0; /* overdub only: when loop position 0 played in that run */
} span_t;

static bool     rec_active;
static span_t   rec_span;
static uint32_t prefill;        /* take samples copied to the playback FIFO */

static span_t   ovd[MAX_OVERDUBS];
static uint32_t n_ovd;

static uint32_t loop_len;       /* 0 = no loop */
static uint32_t loop_t0;        /* loop position 0 of the current playback run */
static uint32_t read_pos;       /* next loop position to read into the playback FIFO */
static bool     reading;
static bool     stop_pending;
static uint32_t stop_t;

/* ---- File and staging ---- */

static bool     card_ok;
static bool     need_recover;   /* a file operation failed: FatFS keeps the FIL failed until reopened */
static uint32_t last_recover_ms;
static uint32_t recoveries;
static uint32_t io_errors;
static uint32_t worst_io_ms;
static uint32_t worst_backlog;

static int16_t  wstage[WSTAGE_LEN] __attribute__((aligned(4)));
static uint32_t wstage_pos;     /* loop position of wstage[0] */
static uint32_t wstage_n;
static int16_t  rstage[RSTAGE_LEN] __attribute__((aligned(4)));

extern SD_HandleTypeDef hsd1;
static char     err_op;
static int      err_fr;
static uint32_t err_sd, err_pos, err_ms;

static void note_io_at(char op, uint32_t pos, uint32_t t_start, FRESULT fr) {
  if (fr != FR_OK && err_op == 0) {
    err_op  = op;
    err_fr  = (int)fr;
    err_sd  = hsd1.ErrorCode;
    err_pos = pos;
    err_ms  = HAL_GetTick() - t_start;
  }
}

static void note_io(uint32_t t_start, FRESULT fr) {
  uint32_t ms = HAL_GetTick() - t_start;
  if (ms > worst_io_ms) {
    worst_io_ms = ms;
  }
  if (fr != FR_OK) {
    io_errors++;
    need_recover = true;
  }
}

static bool open_card(void) {
  return f_mount(&SDFatFS, SDPath, 1) == FR_OK &&
         f_open(&SDFile, LOOP_FILE, FA_OPEN_ALWAYS | FA_READ | FA_WRITE) == FR_OK;
}

/** Remount the card and reopen the loop file, at most twice a second. */
static void recover(void) {
  uint32_t now = HAL_GetTick();
  if (now - last_recover_ms < 500u) {
    return;
  }
  last_recover_ms = now;
  (void)f_close(&SDFile);
  (void)f_mount(NULL, SDPath, 0);
  if (open_card()) {
    need_recover = false;
    recoveries++;
  }
}

static void wstage_flush(void) {
  if (wstage_n == 0u) {
    return;
  }
  if (need_recover) {
    wstage_n = 0u; /* the card is being recovered: drop this audio */
    return;
  }
  uint32_t t = HAL_GetTick();
  UINT     done;
  FRESULT  fr = f_lseek(&SDFile, (FSIZE_t)wstage_pos * 2u);
  if (fr == FR_OK) {
    fr = f_write(&SDFile, wstage, wstage_n * 2u, &done);
    if (fr == FR_OK && done != wstage_n * 2u) {
      fr = FR_DENIED; /* card full */
    }
  }
  note_io_at('w', wstage_pos, t, fr);
  note_io(t, fr);
  wstage_n = 0u;
}

/** Queue n samples for loop position pos. Returns true if a write happened. */
static bool wstage_append(uint32_t pos, const int16_t* src, uint32_t n) {
  bool wrote = false;
  while (n != 0u) {
    if (wstage_n != 0u && pos != wstage_pos + wstage_n) {
      wstage_flush();
      wrote = true;
    }
    if (wstage_n == 0u) {
      wstage_pos = pos;
    }
    uint32_t k = WSTAGE_LEN - wstage_n;
    if (k > n) {
      k = n;
    }
    memcpy(&wstage[wstage_n], src, k * sizeof *src);
    wstage_n += k;
    pos += k;
    src += k;
    n -= k;
    if (wstage_n == WSTAGE_LEN) {
      wstage_flush();
      wrote = true;
    }
  }
  return wrote;
}

/* ---- Block processing ---- */

/** Clip [a, a+AUDIO_BLOCK) to a span. Returns false if they do not overlap. */
static bool overlap(const span_t* sp, uint32_t a, uint32_t* lo, uint32_t* n) {
  uint32_t b  = a + AUDIO_BLOCK;
  uint32_t l  = sample_after_eq(a, sp->t0) ? a : sp->t0;
  uint32_t h  = (sp->open || sample_after_eq(sp->t1, b)) ? b : sp->t1;
  if (!sample_after_eq(h, l) || h == l) {
    return false;
  }
  *lo = l;
  *n  = h - l;
  return true;
}

static bool span_done(const span_t* sp, uint32_t a) {
  return !sp->open && sample_after_eq(a + AUDIO_BLOCK, sp->t1);
}

/** Returns true if the block added anything to the write stage. */
static bool process_block(const rec_block_t* b, bool* wrote) {
  bool     used = false;
  uint32_t lo;
  uint32_t n;

  if (rec_active && overlap(&rec_span, b->abs, &lo, &n)) {
    uint32_t pos = lo - rec_span.t0;
    if (pos < LOOP_MAX_SAMPLES) {
      if (pos + n > LOOP_MAX_SAMPLES) {
        n = LOOP_MAX_SAMPLES - pos;
      }
      const int16_t* src = &b->s[lo - b->abs];
      if (!reading && pos == prefill && prefill < PB_FIFO_SAMPLES) {
        uint32_t k = PB_FIFO_SAMPLES - prefill;
        k = k < n ? k : n;
        pb_put(src, k);
        prefill += k;
      }
      *wrote |= wstage_append(pos, src, n);
      used = true;
    }
  }
  if (rec_active && span_done(&rec_span, b->abs)) {
    rec_active = false;
  }

  for (uint32_t i = 0; i < n_ovd; i++) {
    span_t* sp = &ovd[i];
    if (loop_len != 0u && overlap(sp, b->abs, &lo, &n)) {
      const int16_t* src = &b->s[lo - b->abs];
      uint32_t       pos = (lo - sp->loop_t0) % loop_len;
      while (n != 0u) {
        uint32_t k = loop_len - pos;
        k = k < n ? k : n;
        *wrote |= wstage_append(pos, src, k);
        src += k;
        n -= k;
        pos = 0u;
      }
      used = true;
    }
  }
  /* Drop overdub spans that are complete. */
  uint32_t keep = 0u;
  for (uint32_t i = 0; i < n_ovd; i++) {
    if (!span_done(&ovd[i], b->abs)) {
      ovd[keep++] = ovd[i];
    }
  }
  n_ovd = keep;

  return used;
}

static void start_reprime(void) {
  wstage_flush();
  pb_reset();
  read_pos     = 0u;
  reading      = true;
  stop_pending = false;
}

/** Process held blocks that are old enough. Returns true if a write happened. */
static bool drain_record_fifo(void) {
  uint32_t now   = audio_now();
  bool     wrote = false;

  uint32_t backlog = rec_head - rec_tail;
  if (backlog > worst_backlog) {
    worst_backlog = backlog;
  }

  for (uint32_t i = 0; i < BLOCKS_PER_SERVICE && !wrote; i++) {
    uint32_t t = rec_tail;
    if (t == rec_head) {
      break;
    }
    const rec_block_t* b = &rec_fifo[t % REC_FIFO_BLOCKS];
    if (!sample_after_eq(now, b->abs + AUDIO_BLOCK + REC_HOLD_SAMPLES)) {
      break;
    }
    if (card_ok) {
      if (stop_pending && sample_after_eq(b->abs, stop_t)) {
        start_reprime();
        wrote = true;
      }
      if (!process_block(b, &wrote) && wstage_n != 0u) {
        wstage_flush(); /* the contiguous run ended */
        wrote = true;
      }
    }
    __DMB();
    rec_tail = t + 1u;
  }
  return wrote;
}

static void refill_playback(void) {
  if (!reading || need_recover || loop_len == 0u || pb_free() < READ_MIN) {
    return;
  }
  uint32_t n = pb_free();
  n = n < RSTAGE_LEN ? n : RSTAGE_LEN;
  n = n < loop_len - read_pos ? n : loop_len - read_pos;
  n &= ~1u;
  if (n == 0u) {
    return;
  }
  uint32_t t = HAL_GetTick();
  UINT     done = 0u;
  FRESULT  fr   = f_lseek(&SDFile, (FSIZE_t)read_pos * 2u);
  if (fr == FR_OK) {
    fr = f_read(&SDFile, rstage, n * 2u, &done);
  }
  note_io_at('r', read_pos, t, fr);
  note_io(t, fr);
  if (fr != FR_OK || done != n * 2u) {
    memset(rstage, 0, n * 2u); /* keep the stream aligned with silence */
  }
  pb_put(rstage, n);
  read_pos += n;
  if (read_pos >= loop_len) {
    read_pos = 0u;
  }
}

void ss_service(void) {
  if (card_ok && need_recover) {
    recover();
  }
  if (!drain_record_fifo() && card_ok) {
    refill_playback();
  }
}

/* ---- Control ---- */

bool ss_init(void) {
  card_ok = open_card();
  return card_ok;
}

void ss_record_start(uint32_t t0) {
  ss_clear();
  pb_reset();
  rec_span   = (span_t){ .t0 = t0, .open = true };
  rec_active = true;
  prefill    = 0u;
}

void ss_record_end(uint32_t t1) {
  rec_span.t1   = t1;
  rec_span.open = false;
  loop_len      = t1 - rec_span.t0;
  loop_t0       = t1;
  read_pos      = prefill % loop_len;
  reading       = true;
}

void ss_play(uint32_t t0) {
  loop_t0 = t0;
}

void ss_overdub_start(uint32_t t) {
  if (n_ovd < MAX_OVERDUBS && loop_len != 0u) {
    ovd[n_ovd++] = (span_t){ .t0 = t, .open = true, .loop_t0 = loop_t0 };
  }
}

void ss_overdub_end(uint32_t t) {
  if (n_ovd != 0u && ovd[n_ovd - 1u].open) {
    ovd[n_ovd - 1u].t1   = t;
    ovd[n_ovd - 1u].open = false;
  }
}

void ss_overdub_cancel(void) {
  if (n_ovd != 0u) {
    n_ovd--;
  }
}

void ss_stop(uint32_t t) {
  for (uint32_t i = 0; i < n_ovd; i++) {
    if (ovd[i].open) {
      ovd[i].t1   = t;
      ovd[i].open = false;
    }
  }
  reading      = false;
  stop_pending = true;
  stop_t       = t;
}

void ss_clear(void) {
  rec_active   = false;
  n_ovd        = 0u;
  loop_len     = 0u;
  reading      = false;
  stop_pending = false;
  wstage_n     = 0u;
}

bool ss_ready_to_play(void) {
  return loop_len != 0u && !stop_pending && pb_free() < READ_MIN;
}

uint32_t ss_loop_len(void) {
  return loop_len;
}

void ss_get_stats(ss_stats_t* out) {
  out->card_ok       = card_ok;
  out->rec_overruns  = rec_overruns;
  out->io_errors     = io_errors;
  out->recoveries    = recoveries;
  out->worst_io_ms   = worst_io_ms;
  out->worst_backlog = worst_backlog;
  out->err_op = err_op; out->err_fr = err_fr; out->err_sd = err_sd; out->err_pos = err_pos; out->err_ms = err_ms;
}
