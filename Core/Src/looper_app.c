/**
 * @file  looper_app.c
 * @brief Wires the looper modules together, plus a serial console on
 *        USART2 (ST-LINK virtual COM port, 115200 8N1).
 *
 * Console keys:
 *   f  one footswitch actuation (type ff quickly for a double tap)
 *   s  status and statistics
 */
#include "looper_app.h"
#include "audio_io.h"
#include "gesture.h"
#include "loop_engine.h"
#include "looper.h"
#include "status_led.h"
#include "storage.h"
#include "main.h"
#include <stdio.h>

extern UART_HandleTypeDef huart2;

/** printf() goes to USART2 (syscalls.c calls this). */
int __io_putchar(int ch) {
  uint8_t c = (uint8_t)ch;
  if (c == '\n') {
    uint8_t cr = '\r';
    (void)HAL_UART_Transmit(&huart2, &cr, 1u, 10u);
  }
  (void)HAL_UART_Transmit(&huart2, &c, 1u, 10u);
  return ch;
}

static void print_status(void) {
  ss_stats_t st;
  ss_get_stats(&st);
  uint32_t len = ss_loop_len();
  printf("[status] %s, loop %lu ms, card %s, underruns %lu, overruns %lu, io errors %lu, recoveries %lu, "
         "worst io %lu ms, worst backlog %lu blocks\n",
         looper_state_name(looper_state()), len / 48u, st.card_ok ? "ok" : "FAILED",
         le_underruns(), st.rec_overruns, st.io_errors, st.recoveries, st.worst_io_ms, st.worst_backlog);
  if (st.err_op != 0) {
    printf("[status] first io error: op=%c FR=%d sd=0x%08lx pos=%lu after %lu ms\n",
           st.err_op, st.err_fr, st.err_sd, st.err_pos, st.err_ms);
  }
}

/* ---- Console input ----
 * USART2 receive runs on its own interrupt, so keys typed while the main
 * loop waits on the SD card are not lost. CubeMX does not enable the
 * USART2 interrupt; this file owns USART2_IRQHandler. If the interrupt is
 * ever enabled in CubeMX, delete the handler here or the link fails.
 */
#define RX_SIZE 32u /* power of two */

static volatile uint8_t  rx_buf[RX_SIZE];
static volatile uint32_t rx_head; /* ISR only */
static uint32_t          rx_tail; /* main only */

void USART2_IRQHandler(void) {
  USART_TypeDef* u = huart2.Instance;
  if ((u->ISR & USART_ISR_ORE) != 0u) {
    u->ICR = USART_ICR_ORECF;
  }
  if ((u->ISR & USART_ISR_RXNE) != 0u) {
    uint8_t c = (uint8_t)(u->RDR & 0xFFu);
    if (rx_head - rx_tail < RX_SIZE) {
      rx_buf[rx_head % RX_SIZE] = c;
      rx_head++;
    }
  }
}

static void console_start(void) {
  SET_BIT(huart2.Instance->CR1, USART_CR1_RXNEIE);
  HAL_NVIC_SetPriority(USART2_IRQn, 10, 0);
  HAL_NVIC_EnableIRQ(USART2_IRQn);
}

static void poll_console(void) {
  while (rx_tail != rx_head) {
    char c = (char)rx_buf[rx_tail % RX_SIZE];
    rx_tail++;
    if (c == 'f') {
      gesture_inject();
    } else if (c == 's') {
      print_status();
    }
  }
}

void looper_app_init(void) {
  console_start();
  printf("\n[boot] guitar looper\n");
  bool card_ok = ss_init();
  if (!card_ok) {
    printf("[boot] SD card not usable: passthrough only\n");
  }
  looper_init(card_ok);
  audio_io_start();
  gesture_start();
}

void looper_app_poll(void) {
  poll_console();
  looper_poll();
  ss_service();
  status_led_service();
}
