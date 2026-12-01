/**
 * @file  looper.c
 * @brief Looper state machine. See looper.h.
 */
#include "looper.h"
#include "audio_io.h"
#include "event_queue.h"
#include "loop_engine.h"
#include "looper_config.h"
#include "status_led.h"
#include "storage.h"
#include <stdio.h>

static bool           enabled;
static looper_state_t state;
static looper_state_t pre_tap;      /* state before the most recent TAP */
static uint32_t       rec_t0;
static bool           play_pending; /* waiting for the playback FIFO to refill */
static uint32_t       play_t0;

static const led_pattern_t led_for[] = {
  [LOOPER_EMPTY]     = LED_PATTERN_OFF,
  [LOOPER_RECORDING] = LED_PATTERN_FAST,
  [LOOPER_PLAYING]   = LED_PATTERN_ON,
  [LOOPER_OVERDUB]   = LED_PATTERN_SLOW,
  [LOOPER_STOPPED]   = LED_PATTERN_BLIP,
};

const char* looper_state_name(looper_state_t s) {
  static const char* const names[] = { "empty", "recording", "playing", "overdub", "stopped" };
  return (unsigned)s < sizeof names / sizeof names[0] ? names[s] : "?";
}

looper_state_t looper_state(void) {
  return state;
}

static void enter(looper_state_t s) {
  state = s;
  status_led_set(led_for[s]);
  printf("[looper] %s\n", looper_state_name(s));
}

/* ---- Actions ---- */

static void clear(void) {
  le_stop();
  ss_clear();
  play_pending = false;
  enter(LOOPER_EMPTY);
}

static void stop(uint32_t t) {
  le_stop();
  ss_stop(t);
  play_pending = false;
  enter(LOOPER_STOPPED);
}

static void close_loop(uint32_t t) {
  uint32_t len = t - rec_t0;
  if (len < LOOP_MIN_SAMPLES) {
    printf("[looper] take too short (%lu ms), discarded\n", len / (SAMPLE_RATE_HZ / 1000u));
    clear();
    return;
  }
  ss_record_end(t);
  le_play(t);
  printf("[looper] loop length %lu samples (%lu ms)\n", len, len / (SAMPLE_RATE_HZ / 1000u));
  enter(LOOPER_PLAYING);
}

static void play_from_start(uint32_t t) {
  ss_play(t);
  if (ss_ready_to_play()) {
    le_play(t);
  } else {
    /* Still writing the last overdub. le_play() later with the same t0
     * keeps the loop aligned to the tap; the engine skips what it missed. */
    play_pending = true;
    play_t0      = t;
  }
  enter(LOOPER_PLAYING);
}

/* ---- Events ---- */

static void on_tap(uint32_t t) {
  pre_tap = state;
  switch (state) {
  case LOOPER_EMPTY:
    ss_record_start(t);
    rec_t0 = t;
    enter(LOOPER_RECORDING);
    break;
  case LOOPER_RECORDING:
    close_loop(t);
    break;
  case LOOPER_PLAYING:
    ss_overdub_start(t);
    enter(LOOPER_OVERDUB);
    break;
  case LOOPER_OVERDUB:
    ss_overdub_end(t);
    enter(LOOPER_PLAYING);
    break;
  case LOOPER_STOPPED:
    play_from_start(t);
    break;
  }
}

static void on_double(uint32_t t) {
  switch (pre_tap) {
  case LOOPER_EMPTY:      /* the first tap started a take */
  case LOOPER_RECORDING:  /* discard the take */
  case LOOPER_STOPPED:    /* the first tap started playback: clear */
    clear();
    break;
  case LOOPER_PLAYING:    /* the first tap started an overdub: cancel it */
    if (state == LOOPER_OVERDUB) {
      ss_overdub_cancel();
    }
    stop(t);
    break;
  case LOOPER_OVERDUB:    /* the first tap kept the layer */
    stop(t);
    break;
  }
}

void looper_init(bool card_ok) {
  enabled = card_ok;
  enter(LOOPER_EMPTY);
  if (!card_ok) {
    status_led_set(LED_PATTERN_ERROR);
  }
}

void looper_poll(void) {
  event_t e;
  while (eq_pop(&e)) {
    if (!enabled) {
      continue;
    }
    uint32_t t = e.sample & ~1u; /* even sample times keep file offsets word aligned */
    printf("[gesture] %s @%lu\n", e.type == EVT_TAP ? "tap" : "double", t);
    if (e.type == EVT_TAP) {
      on_tap(t);
    } else {
      on_double(t);
    }
  }

  if (state == LOOPER_RECORDING && sample_after_eq(audio_now(), rec_t0 + LOOP_MAX_SAMPLES)) {
    printf("[looper] 30 s limit\n");
    close_loop(rec_t0 + LOOP_MAX_SAMPLES);
  }

  if (play_pending && ss_ready_to_play()) {
    le_play(play_t0);
    play_pending = false;
  }
}
