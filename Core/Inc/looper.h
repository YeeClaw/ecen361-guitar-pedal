/**
 * @file  looper.h
 * @brief Looper state machine (main loop).
 *
 * | State       | Tap                       | Double tap                 |
 * |-------------|---------------------------|----------------------------|
 * | Empty       | Record                    | -                          |
 * | Recording   | Close the loop and play   | Discard the take -> Empty  |
 * | Playing     | Overdub                   | Stop, keep the loop        |
 * | Overdubbing | Back to Play, keep layer  | Stop, keep the loop        |
 * | Stopped     | Play from the start       | Clear -> Empty             |
 *
 * A tap acts at once. A double tap applies the row of the state before
 * its first tap, after undoing what that first tap started.
 */
#ifndef LOOPER_H
#define LOOPER_H

#include <stdbool.h>

typedef enum {
  LOOPER_EMPTY,
  LOOPER_RECORDING,
  LOOPER_PLAYING,
  LOOPER_OVERDUB,
  LOOPER_STOPPED,
} looper_state_t;

/** card_ok false: show the error pattern and ignore the footswitch. */
void looper_init(bool card_ok);

/** Handle queued footswitch events and timed transitions. */
void looper_poll(void);

looper_state_t looper_state(void);
const char*    looper_state_name(looper_state_t s);

#endif /* LOOPER_H */
