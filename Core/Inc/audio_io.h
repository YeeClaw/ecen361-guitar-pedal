/**
 * @file  audio_io.h
 * @brief Audio I/O driver: TIM6 TRGO triggers ADC1 (PA0) and DAC1 (PA4),
 *        both on circular DMA. Each half buffer is handed to the loop engine.
 */
#ifndef AUDIO_IO_H
#define AUDIO_IO_H

#include <stdint.h>

/** Calibrate the ADC, start both DMA streams, then start TIM6. */
void audio_io_start(void);

/**
 * Sample index of the conversion in progress now, to the sample. Safe to
 * call from any context.
 */
uint32_t audio_now(void);

#endif /* AUDIO_IO_H */
