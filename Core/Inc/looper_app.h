/**
 * @file  looper_app.h
 * @brief Application entry points, called from main.c USER CODE sections.
 */
#ifndef LOOPER_APP_H
#define LOOPER_APP_H

/** Call once after CubeMX init and BSP_LED_Init(). */
void looper_app_init(void);

/** Call on every pass of the main loop. Never blocks for long. */
void looper_app_poll(void);

#endif /* LOOPER_APP_H */
