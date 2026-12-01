/**
 * @file  looper_config.h
 * @brief Compile-time constants shared by the looper modules.
 *
 * Time is counted in ADC samples ("sample index") from audio start. All
 * sample indices are uint32_t and compared with wrap-safe signed differences.
 */
#ifndef LOOPER_CONFIG_H
#define LOOPER_CONFIG_H

#include <stdint.h>

/**
 * Sample rate: TIM6 divides the 72 MHz timer clock by 1500. The SD clock
 * (48 MHz / 4 = 12 MHz) is then exactly 250 x the sample rate, so SD clock
 * interference aliases to 0 Hz, where the DC blocker removes it. Keep the two
 * clocks in a whole-number ratio if either one changes.
 */
#define SAMPLE_RATE_HZ      48000u

/** Samples per DMA half buffer. 128 samples = 2.7 ms; in-to-out latency is 2 blocks. */
#define AUDIO_BLOCK         128u

/** Longest loop. Recording closes the loop by itself at this length. */
#define LOOP_MAX_SAMPLES    (30u * SAMPLE_RATE_HZ)

/**
 * Shortest loop: a shorter take is discarded. Overdub writes the loop file
 * in place, so a loop must outlast the record hold plus the playback lead.
 */
#define LOOP_MIN_SAMPLES    (1u * SAMPLE_RATE_HZ)

/** Footswitch debounce. This adds no timing error. */
#define DEBOUNCE_MS         20u

#define DOUBLE_TAP_MS       400u

/**
 * Recorded blocks wait this long before they are written, so that a double
 * tap can still cancel what the first tap started. Must exceed DOUBLE_TAP_MS
 * plus the worst main-loop latency.
 */
#define REC_HOLD_SAMPLES    (SAMPLE_RATE_HZ / 2u)

/** Record FIFO depth in blocks: 224 x 2.7 ms = 597 ms (500 ms hold + write backlog). */
#define REC_FIFO_BLOCKS     224u

/** Playback FIFO depth in samples (85 ms). Must be a power of two. */
#define PB_FIFO_SAMPLES     4096u

/** Wrap-safe "a is at or after b" for sample indices. */
static inline int sample_after_eq(uint32_t a, uint32_t b) {
  return (int32_t)(a - b) >= 0;
}

#endif /* LOOPER_CONFIG_H */
