/**
 * @file  loop_engine.c
 * @brief Loop engine. See loop_engine.h.
 *
 * Signal format inside the engine and in the loop file: signed 16-bit,
 * the 12-bit ADC value shifted left by 4 around mid-scale.
 */
#include "loop_engine.h"
#include "looper_config.h"
#include "storage.h"
#include "stm32l4xx.h"

/* ---- Commands from the main loop (single-slot mailbox) ---- */

enum { CMD_NONE, CMD_PLAY, CMD_STOP };

static volatile uint32_t cmd_type;
static volatile uint32_t cmd_t0;

static volatile bool     playing;
static uint32_t          play_t0;
static uint32_t          debt; /* loop samples owed to the stream (skip on resync) */
static volatile uint32_t underruns;

void le_play(uint32_t t0) {
  __disable_irq();
  cmd_t0   = t0;
  cmd_type = CMD_PLAY;
  __enable_irq();
}

void le_stop(void) {
  __disable_irq();
  cmd_type = CMD_STOP;
  __enable_irq();
}

bool le_is_idle(void) {
  return !playing && cmd_type == CMD_NONE;
}

uint32_t le_underruns(void) {
  return underruns;
}

/* ---- Input conditioning ---- */

/** DC blocker pole for a ~20 Hz corner at 48 kHz: 1 - 2*pi*20/48000, Q15. */
#define DC_POLE_Q15 32682

static uint16_t med_a, med_b;   /* previous two raw samples */
static int32_t  dc_x1, dc_y1;   /* DC blocker state */

static inline uint16_t median3(uint16_t a, uint16_t b, uint16_t c) {
  uint16_t lo = a < b ? a : b;
  uint16_t hi = a < b ? b : a;
  return c < lo ? lo : (c > hi ? hi : c);
}

/** Median of 3 removes single-sample ADC spikes; the DC blocker removes bias and drift. */
static inline int32_t condition(uint16_t raw) {
  uint16_t m = median3(raw, med_a, med_b);
  med_b = med_a;
  med_a = raw;

  int32_t x = ((int32_t)m - 2048) * 16;
  int32_t y = x - dc_x1 + (int32_t)(((int64_t)dc_y1 * DC_POLE_Q15) >> 15);
  dc_x1 = x;
  dc_y1 = y;
  return y;
}

/* ---- Mixing ---- */

#define CLIP_KNEE  24576
#define CLIP_RANGE (32767 - CLIP_KNEE)

/** Linear below the knee, then a smooth curve that approaches full scale. */
static inline int16_t soft_clip(int32_t v) {
  if (v > CLIP_KNEE) {
    int32_t e = v - CLIP_KNEE;
    return (int16_t)(CLIP_KNEE + (e * CLIP_RANGE) / (CLIP_RANGE + e));
  }
  if (v < -CLIP_KNEE) {
    int32_t e = -CLIP_KNEE - v;
    return (int16_t)(-CLIP_KNEE - (e * CLIP_RANGE) / (CLIP_RANGE + e));
  }
  return (int16_t)v;
}

/* ---- Block processing ---- */

static void apply_command(uint32_t abs) {
  uint32_t type = cmd_type;
  if (type == CMD_NONE) {
    return;
  }
  cmd_type = CMD_NONE;

  if (type == CMD_PLAY) {
    play_t0 = cmd_t0;
    playing = true;
    /* Loop samples that were due before this block was captured. */
    debt = sample_after_eq(abs, play_t0) ? abs - play_t0 : 0u;
  } else {
    playing = false;
    debt    = 0u;
  }
}

void le_process(const uint16_t* in, uint16_t* out, uint32_t abs) {
  int16_t loop[AUDIO_BLOCK];
  int16_t mix[AUDIO_BLOCK];

  apply_command(abs);

  /* Fetch this block's share of the loop stream. If play_t0 falls inside
   * this block, the samples before it get no loop. */
  uint32_t first = 0u;
  uint32_t need  = 0u;
  if (playing) {
    if (!sample_after_eq(abs, play_t0)) {
      uint32_t ahead = play_t0 - abs;
      first = ahead < AUDIO_BLOCK ? ahead : AUDIO_BLOCK;
    }
    need = AUDIO_BLOCK - first;

    if (debt != 0u) {
      debt -= ss_pb_skip(debt);
    }
  }

  uint32_t got = 0u;
  if (need != 0u && debt == 0u) {
    got = ss_pb_read(&loop[first], need);
  }
  if (got < need) {
    underruns += need - got;
    debt += need - got; /* stay aligned: skip these when data arrives */
  }
  for (uint32_t i = 0; i < AUDIO_BLOCK; i++) {
    if (i < first || i >= first + got) {
      loop[i] = 0;
    }
  }

  for (uint32_t i = 0; i < AUDIO_BLOCK; i++) {
    int32_t x = condition(in[i]);
    int16_t y = soft_clip(x + loop[i]);
    mix[i] = y;
    out[i] = (uint16_t)((y >> 4) + 2048);
  }

  ss_push_block(abs, mix);
}
