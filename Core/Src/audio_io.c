/**
 * @file  audio_io.c
 * @brief Audio I/O driver. See audio_io.h.
 *
 * The ADC and DAC DMA streams start together and advance one sample per
 * TIM6 trigger. When the ADC finishes one half of its buffer, the DAC is
 * reading the other half, so the engine fills the matching DAC half. The
 * in-to-out latency is two blocks.
 */
#include "audio_io.h"
#include "loop_engine.h"
#include "looper_config.h"
#include "main.h"

extern ADC_HandleTypeDef hadc1;
extern DAC_HandleTypeDef hdac1;
extern TIM_HandleTypeDef htim6;
extern DMA_HandleTypeDef hdma_adc1;

#define BUF_LEN (2u * AUDIO_BLOCK)

static uint16_t adc_buf[BUF_LEN];
static uint16_t dac_buf[BUF_LEN];

/** Half-buffer callbacks entered so far. Block k holds samples [k*B, (k+1)*B). */
static volatile uint32_t blocks_started;

void audio_io_start(void) {
  for (uint32_t i = 0; i < BUF_LEN; i++) {
    dac_buf[i] = 2048u;
  }
  if (HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED) != HAL_OK) {
    Error_Handler();
  }
  if (HAL_DAC_Start_DMA(&hdac1, DAC_CHANNEL_1, (uint32_t*)dac_buf, BUF_LEN,
                        DAC_ALIGN_12B_R) != HAL_OK) {
    Error_Handler();
  }
  if (HAL_ADC_Start_DMA(&hadc1, (uint32_t*)adc_buf, BUF_LEN) != HAL_OK) {
    Error_Handler();
  }
  if (HAL_TIM_Base_Start(&htim6) != HAL_OK) {
    Error_Handler();
  }
}

uint32_t audio_now(void) {
  uint32_t h;
  uint32_t pos;
  do {
    h   = blocks_started;
    pos = BUF_LEN - hdma_adc1.Instance->CNDTR;
  } while (h != blocks_started);

  if (pos >= BUF_LEN) {
    pos = 0u;
  }
  /* An odd count means the first half is done. If the DMA already wrapped
   * but the full-buffer callback has not run yet, the lap is one ahead. */
  uint32_t lap = h / 2u;
  if ((h & 1u) != 0u && pos < AUDIO_BLOCK) {
    lap++;
  }
  return lap * BUF_LEN + pos;
}

static void run_block(uint32_t half) {
  uint32_t k = blocks_started;
  blocks_started = k + 1u;
  le_process(&adc_buf[half * AUDIO_BLOCK], &dac_buf[half * AUDIO_BLOCK], k * AUDIO_BLOCK);
}

void HAL_ADC_ConvHalfCpltCallback(ADC_HandleTypeDef* hadc) {
  (void)hadc;
  run_block(0u);
}

void HAL_ADC_ConvCpltCallback(ADC_HandleTypeDef* hadc) {
  (void)hadc;
  run_block(1u);
}
