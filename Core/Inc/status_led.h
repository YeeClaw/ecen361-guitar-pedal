/**
 * @file  status_led.h
 * @brief Status LED: one blink pattern per looper state on LD2 (PA5).
 */
#ifndef STATUS_LED_H
#define STATUS_LED_H

typedef enum {
  LED_PATTERN_OFF,        /**< Empty */
  LED_PATTERN_FAST,       /**< Recording: 8 Hz blink */
  LED_PATTERN_ON,         /**< Playing */
  LED_PATTERN_SLOW,       /**< Overdubbing: 2 Hz blink */
  LED_PATTERN_BLIP,       /**< Stopped: 50 ms flash every second */
  LED_PATTERN_ERROR,      /**< SD card unusable: two flashes every second */
} led_pattern_t;

void status_led_set(led_pattern_t p);

/** Main loop: update the pin from HAL_GetTick(). */
void status_led_service(void);

#endif /* STATUS_LED_H */
