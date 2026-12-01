/**
 * @file  status_led.c
 * @brief Status LED. See status_led.h.
 */
#include "status_led.h"
#include "main.h"
#include <stdbool.h>

static led_pattern_t pattern;
static uint32_t      pattern_start;

void status_led_set(led_pattern_t p) {
  if (p != pattern) {
    pattern       = p;
    pattern_start = HAL_GetTick();
  }
}

static bool lit(uint32_t t) {
  switch (pattern) {
  case LED_PATTERN_FAST:  return (t % 125u) < 62u;
  case LED_PATTERN_ON:    return true;
  case LED_PATTERN_SLOW:  return (t % 500u) < 250u;
  case LED_PATTERN_BLIP:  return (t % 1000u) < 50u;
  case LED_PATTERN_ERROR: return (t % 1000u) < 80u || ((t % 1000u) >= 200u && (t % 1000u) < 280u);
  case LED_PATTERN_OFF:
  default:                return false;
  }
}

void status_led_service(void) {
  if (lit(HAL_GetTick() - pattern_start)) {
    BSP_LED_On(LED_GREEN);
  } else {
    BSP_LED_Off(LED_GREEN);
  }
}
