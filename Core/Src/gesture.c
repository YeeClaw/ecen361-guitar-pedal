/**
 * @file  gesture.c
 * @brief Gesture detector. See gesture.h.
 */
#include "gesture.h"
#include "audio_io.h"
#include "event_queue.h"
#include "looper_config.h"
#include "main.h"

extern TIM_HandleTypeDef htim7;

typedef struct {
  GPIO_TypeDef* port;
  uint16_t      pin;
  bool          latching;  /* true: both edges count; false: press only */
  GPIO_PinState stable;
  bool          pending;
  uint32_t      count;
  uint32_t      edge_sample;
  uint32_t      edge_ms;
} switch_t;

static switch_t sw_foot = { .port = FOOTSWITCH_GPIO_Port, .pin = FOOTSWITCH_Pin, .latching = true };
static switch_t sw_user = { .port = USER_BUTTON_GPIO_PORT, .pin = USER_BUTTON_PIN, .latching = false };

static uint32_t          ms;
static bool              tap_open;  /* a TAP is waiting for a possible second actuation */
static uint32_t          tap_ms;
static volatile uint32_t injected;  /* main loop -> ISR */
static uint32_t          injected_seen;

static void actuation(uint32_t sample, uint32_t at_ms) {
  event_t e = { .type = EVT_TAP, .sample = sample };
  if (tap_open && at_ms - tap_ms <= DOUBLE_TAP_MS) {
    e.type   = EVT_DOUBLE;
    tap_open = false;
  } else {
    tap_open = true;
    tap_ms   = at_ms;
  }
  (void)eq_push(e);
}

static void poll_switch(switch_t* sw) {
  GPIO_PinState raw = HAL_GPIO_ReadPin(sw->port, sw->pin);
  if (raw == sw->stable) {
    sw->pending = false;
    return;
  }
  if (!sw->pending) {
    sw->pending     = true;
    sw->count       = 0u;
    sw->edge_sample = audio_now();
    sw->edge_ms     = ms;
  }
  if (++sw->count >= DEBOUNCE_MS) {
    sw->stable  = raw;
    sw->pending = false;
    /* USER button is active low: a press is a fall to RESET. */
    if (sw->latching || raw == GPIO_PIN_RESET) {
      actuation(sw->edge_sample, sw->edge_ms);
    }
  }
}

static void tick_1ms(void) {
  ms++;
  poll_switch(&sw_foot);
  poll_switch(&sw_user);

  if (injected != injected_seen) {
    injected_seen++; /* one per tick, so "ff" arrives as TAP then DOUBLE */
    actuation(audio_now(), ms);
  }
}

void gesture_start(void) {
  sw_foot.stable = HAL_GPIO_ReadPin(sw_foot.port, sw_foot.pin);
  sw_user.stable = HAL_GPIO_ReadPin(sw_user.port, sw_user.pin);
  if (HAL_TIM_Base_Start_IT(&htim7) != HAL_OK) {
    Error_Handler();
  }
}

void gesture_inject(void) {
  injected++;
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef* htim) {
  if (htim->Instance == TIM7) {
    tick_1ms();
  }
}
