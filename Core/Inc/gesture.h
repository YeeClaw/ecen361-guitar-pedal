/**
 * @file  gesture.h
 * @brief Gesture detector: turns footswitch actuations into TAP / DOUBLE
 *        events. Runs in the TIM7 1 ms interrupt.
 *
 * The footswitch on PB0 is latching, so every debounced change of level,
 * in either direction, is one actuation. The Nucleo USER button (B1) also
 * counts: each press is one actuation, for testing at the desk.
 *
 * The first actuation emits EVT_TAP at once. A second one within
 * DOUBLE_TAP_MS emits EVT_DOUBLE instead of a second TAP. Each event
 * carries the sample index of the actuation's first edge.
 */
#ifndef GESTURE_H
#define GESTURE_H

/** Read the current switch level and start the TIM7 tick. */
void gesture_start(void);

/** Main loop: inject one actuation as if the footswitch moved (serial testing). */
void gesture_inject(void);

#endif /* GESTURE_H */
