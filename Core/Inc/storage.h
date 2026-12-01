/**
 * @file  storage.h
 * @brief Storage streamer: record FIFO, playback FIFO, and the loop file.
 *
 * The loop lives in one raw file, LOOP.RAW (signed 16-bit mono, 48 kHz).
 * Recording writes it from position 0. Overdub rewrites it in place.
 *
 * The loop engine pushes every audio block into the record FIFO. Blocks
 * wait REC_HOLD_SAMPLES before they are processed, so that the state
 * machine can still cancel the span a first tap opened. The state machine
 * describes what to keep as spans of sample time (a record span, overdub
 * spans); the streamer writes only the samples inside a span.
 *
 * The playback FIFO carries the loop as an endless stream, wrapped at the
 * loop length. While recording, the first PB_FIFO_SAMPLES of the take are
 * copied into it, so playback can start the instant the loop closes.
 *
 * Every file offset is a multiple of 4 bytes (all sample times are even),
 * because the SD driver DMAs straight from the buffer FatFS passes it.
 */
#ifndef STORAGE_H
#define STORAGE_H

#include <stdbool.h>
#include <stdint.h>

/* ---- Main loop ---- */

/** Mount the card and open LOOP.RAW. Returns false if the card is unusable. */
bool ss_init(void);

/** Do pending work: at most a few FIFO blocks and one file read or write. */
void ss_service(void);

/* ---- Audio ISR ---- */

/** Push one AUDIO_BLOCK block whose first sample has sample index abs. */
void ss_push_block(uint32_t abs, const int16_t* s);

/** Take up to n loop samples. Returns the number taken. */
uint32_t ss_pb_read(int16_t* dst, uint32_t n);

/** Discard up to n loop samples. Returns the number discarded. */
uint32_t ss_pb_skip(uint32_t n);

/* ---- State machine (main loop). All sample times must be even. ---- */

/** Start a take at t0. The loop engine must be stopped. */
void ss_record_start(uint32_t t0);

/** End the take at t1. The loop is [t0, t1) and loop position 0 replays at t1. */
void ss_record_end(uint32_t t1);

/** Playback restarts with loop position 0 at t0 (after a stop). */
void ss_play(uint32_t t0);

void ss_overdub_start(uint32_t t);
void ss_overdub_end(uint32_t t);

/** Forget the most recent overdub span. */
void ss_overdub_cancel(void);

/** Playback stopped at t. Once every block before t is written, refill the playback FIFO from position 0. */
void ss_stop(uint32_t t);

/** Forget the loop. */
void ss_clear(void);

/** True when the playback FIFO holds the start of the loop and playback can begin. */
bool ss_ready_to_play(void);

uint32_t ss_loop_len(void);

typedef struct {
  bool     card_ok;
  uint32_t rec_overruns;   /**< blocks dropped because the record FIFO was full */
  uint32_t io_errors;      /**< failed f_lseek / f_write / f_read */
  uint32_t recoveries;     /**< successful remounts after an error */
  uint32_t worst_io_ms;    /**< slowest single file operation */
  uint32_t worst_backlog;  /**< most blocks waiting in the record FIFO */
  char     err_op;         /**< first failure: 'r' or 'w', 0 if none */
  int      err_fr;
  uint32_t err_sd, err_pos, err_ms;
} ss_stats_t;

void ss_get_stats(ss_stats_t* out);

#endif /* STORAGE_H */
