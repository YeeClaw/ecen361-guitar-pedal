/**
 * @file  loop_engine.h
 * @brief Loop engine: runs once per audio block in the ADC DMA interrupt.
 *
 * Every block: filter the input, add the loop stream when playing, soft
 * clip, and send the result to the DAC. Every block is also pushed to the
 * storage streamer's record FIFO: the dry input while not playing, the
 * mixed signal while playing. The storage streamer decides which samples
 * become part of the loop file. The engine never needs the loop length;
 * the storage streamer delivers the loop as an endless stream.
 */
#ifndef LOOP_ENGINE_H
#define LOOP_ENGINE_H

#include <stdbool.h>
#include <stdint.h>

/** Audio ISR: process one block. abs is the sample index of in[0]. */
void le_process(const uint16_t* in, uint16_t* out, uint32_t abs);

/**
 * Main loop: start playback with loop position 0 at sample index t0. t0 may
 * be in the past; the engine skips the loop samples it missed, so the loop
 * stays aligned to t0. Takes effect at the next block.
 */
void le_play(uint32_t t0);

/** Main loop: stop playback at the next block. */
void le_stop(void);

/** True when the engine is stopped and has no command pending. */
bool le_is_idle(void);

/** Loop samples the engine wanted but the playback FIFO did not have. */
uint32_t le_underruns(void);

#endif /* LOOP_ENGINE_H */
