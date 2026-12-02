/**
 * @file    encoder.c
 * @brief   Software quadrature decoder + debounced push switch, sampled at
 *          1 kHz from SysTick. Hand-turned encoders produce well under
 *          1 kHz of edges, and the state table rejects contact bounce.
 */
#include "encoder.h"
#include "board_pins.h"

#ifndef ENCODER_COUNTS_PER_DETENT
#define ENCODER_COUNTS_PER_DETENT  4
#endif

#ifndef ENCODER_REVERSE
#define ENCODER_REVERSE            0
#endif

#define BTN_DEBOUNCE_MS            20U
#define BTN_LONG_MS                600U

/* With pull-ups and common (C) to GND, full-step encoders rest at A=1, B=1.
 * Half-step encoders also rest at A=0, B=0. */
#if ENCODER_COUNTS_PER_DETENT == 4
  #define AT_DETENT(ab)   ((ab) == 3U)
#else
  #define AT_DETENT(ab)   (((ab) == 3U) || ((ab) == 0U))
#endif

/* index = (previous AB << 2) | current AB; illegal jumps (bounce) count 0 */
static const int8_t qdec_table[16] =
{
   0, -1,  1,  0,
   1,  0,  0, -1,
  -1,  0,  0,  1,
   0,  1, -1,  0
};

static volatile uint8_t ready;
static uint8_t  ab_state;
static int32_t  partial;
static volatile int32_t steps_pending;

static uint32_t ms_count;
static uint8_t  btn_raw_last;
static uint8_t  btn_stable;       /* 1 = pressed (debounced) */
static uint32_t btn_raw_time;
static uint32_t btn_press_time;
static uint8_t  btn_long_sent;
static volatile Encoder_Button btn_event;

static uint8_t read_ab(void)
{
  const uint8_t a = (HAL_GPIO_ReadPin(ENC_A_GPIO_Port, ENC_A_Pin) == GPIO_PIN_SET) ? 1U : 0U;
  const uint8_t b = (HAL_GPIO_ReadPin(ENC_B_GPIO_Port, ENC_B_Pin) == GPIO_PIN_SET) ? 1U : 0U;
  return (uint8_t)((a << 1) | b);
}

/* Switch S1 to PC2, S2 to GND, with pull-up: pressed reads low. */
static uint8_t sw_pressed(void)
{
  return (HAL_GPIO_ReadPin(ENC_SW_GPIO_Port, ENC_SW_Pin) == GPIO_PIN_RESET) ? 1U : 0U;
}

void Encoder_Init(void)
{
  ready = 0;

  ab_state       = read_ab();
  partial        = 0;
  steps_pending  = 0;

  ms_count       = 0;
  btn_raw_last   = sw_pressed();
  btn_stable     = btn_raw_last;
  btn_raw_time   = 0;
  btn_long_sent  = btn_stable;   /* held at boot: ignore until released */
  btn_event      = ENC_BTN_NONE;

  ready = 1;
}

void Encoder_Tick1ms(void)
{
  if (!ready) return;     /* SysTick runs before App_Init() */

  ms_count++;

  /* ---- Rotation ---------------------------------------------------------- */
  const uint8_t ab = read_ab();
  if (ab != ab_state)
  {
    int32_t d = qdec_table[(ab_state << 2) | ab];
    ab_state = ab;
#if ENCODER_REVERSE
    d = -d;
#endif
    partial += d;

    if (AT_DETENT(ab))
    {
      if      (partial >=  (ENCODER_COUNTS_PER_DETENT / 2)) steps_pending++;
      else if (partial <= -(ENCODER_COUNTS_PER_DETENT / 2)) steps_pending--;
      partial = 0;
    }
  }

  /* ---- Push switch ------------------------------------------------------- */
  const uint8_t raw = sw_pressed();
  if (raw != btn_raw_last)
  {
    btn_raw_last = raw;
    btn_raw_time = ms_count;
  }

  if (((ms_count - btn_raw_time) >= BTN_DEBOUNCE_MS) && (raw != btn_stable))
  {
    btn_stable = raw;
    if (raw)
    {
      btn_press_time = ms_count;
      btn_long_sent  = 0;
    }
    else if (!btn_long_sent)
    {
      btn_event = ENC_BTN_SHORT;
    }
  }

  if (btn_stable && !btn_long_sent && ((ms_count - btn_press_time) >= BTN_LONG_MS))
  {
    btn_long_sent = 1;
    btn_event     = ENC_BTN_LONG;
  }
}

int32_t Encoder_GetSteps(void)
{
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();
  const int32_t s = steps_pending;
  steps_pending = 0;
  __set_PRIMASK(primask);
  return s;
}

Encoder_Button Encoder_GetButton(void)
{
  const uint32_t primask = __get_PRIMASK();
  __disable_irq();
  const Encoder_Button e = btn_event;
  btn_event = ENC_BTN_NONE;
  __set_PRIMASK(primask);
  return e;
}
