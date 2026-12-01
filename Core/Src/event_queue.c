/**
 * @file  event_queue.c
 * @brief Lock-free SPSC event queue. See event_queue.h.
 */
#include "event_queue.h"
#include "stm32l4xx.h"

#define EQ_SIZE 16u /* power of two */

static event_t           q[EQ_SIZE];
static volatile uint32_t head; /* written by producer only */
static volatile uint32_t tail; /* written by consumer only */

bool eq_push(event_t e) {
  uint32_t h = head;
  if (h - tail >= EQ_SIZE) {
    return false;
  }
  q[h % EQ_SIZE] = e;
  __DMB(); /* entry is visible before the new head */
  head = h + 1u;
  return true;
}

bool eq_pop(event_t* e) {
  uint32_t t = tail;
  if (t == head) {
    return false;
  }
  *e = q[t % EQ_SIZE];
  __DMB(); /* entry is read before the slot is released */
  tail = t + 1u;
  return true;
}
