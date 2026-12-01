/**
 * @file  event_queue.h
 * @brief Single-producer, single-consumer queue of footswitch events.
 *
 * The gesture detector (TIM7 ISR) pushes. The looper state machine (main
 * loop) pops. No locks are needed with one producer and one consumer.
 */
#ifndef EVENT_QUEUE_H
#define EVENT_QUEUE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
  EVT_TAP,    /**< One switch actuation. */
  EVT_DOUBLE, /**< A second actuation within DOUBLE_TAP_MS of a TAP. */
} event_type_t;

typedef struct {
  event_type_t type;
  uint32_t     sample; /**< Sample index of the actuation's first edge. */
} event_t;

/** Push from the producer context. Returns false if the queue is full. */
bool eq_push(event_t e);

/** Pop from the consumer context. Returns false if the queue is empty. */
bool eq_pop(event_t* e);

#endif /* EVENT_QUEUE_H */
