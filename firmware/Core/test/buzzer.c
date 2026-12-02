/**
 * @file    buzzer.c
 * @brief   Non-blocking buzzer: N beeps of on_ms separated by BEEP_OFF_MS.
 */
#include "buzzer.h"
#include "board_pins.h"

#ifndef BUZZER_PASSIVE
#define BUZZER_PASSIVE        1
#endif

#ifndef BUZZER_ACTIVE_LEVEL
#define BUZZER_ACTIVE_LEVEL   GPIO_PIN_SET
#endif

#define BEEP_SHORT_MS         120U
#define BEEP_LONG_MS          500U
#define BEEP_OFF_MS           120U

#if BUZZER_PASSIVE
  /* BUZZER_CTRL = PB8 = TIM4_CH3 (AF2). Tone = TIM4 update rate, e.g.
   * 16 MHz / (15+1) / (369+1) = 2.7 kHz, near most piezo resonances.
   * PB8 drives the buzzer through a transistor driver, not directly. */
  extern TIM_HandleTypeDef htim4;
  #define BUZZER_TIM          (&htim4)
  #define BUZZER_CHANNEL      TIM_CHANNEL_3
#endif

static uint8_t  beeps_left;   /* beeps still to start after the current one */
static uint8_t  is_on;
static uint8_t  busy;
static uint32_t on_ms;
static uint32_t t_mark;

static void buzzer_hw(uint8_t on)
{
#if BUZZER_PASSIVE
  const uint32_t ccr = on ? ((__HAL_TIM_GET_AUTORELOAD(BUZZER_TIM) + 1U) / 2U) : 0U;
  __HAL_TIM_SET_COMPARE(BUZZER_TIM, BUZZER_CHANNEL, ccr);
#else
  const GPIO_PinState idle = (BUZZER_ACTIVE_LEVEL == GPIO_PIN_SET) ? GPIO_PIN_RESET
                                                                   : GPIO_PIN_SET;
  HAL_GPIO_WritePin(BUZZER_CTRL_GPIO_Port, BUZZER_CTRL_Pin, on ? BUZZER_ACTIVE_LEVEL : idle);
#endif
  is_on = on;
}

static void start_pattern(uint8_t count, uint32_t duration_ms)
{
  if (count == 0U) return;

  beeps_left = (uint8_t)(count - 1U);
  on_ms      = duration_ms;
  busy       = 1;
  t_mark     = HAL_GetTick();
  buzzer_hw(1);
}

void Buzzer_Init(void)
{
#if BUZZER_PASSIVE
  __HAL_TIM_SET_COMPARE(BUZZER_TIM, BUZZER_CHANNEL, 0U);
  HAL_TIM_PWM_Start(BUZZER_TIM, BUZZER_CHANNEL);
#endif
  buzzer_hw(0);
  beeps_left = 0;
  busy = 0;
}

/* A new pattern replaces one that is already playing. */
void Buzzer_Beep(uint8_t count) { start_pattern(count, BEEP_SHORT_MS); }
void Buzzer_Alert(void)         { start_pattern(1U,    BEEP_LONG_MS);  }

void Buzzer_Update(void)
{
  if (!busy) return;

  const uint32_t now = HAL_GetTick();

  if (is_on)
  {
    if ((now - t_mark) >= on_ms)
    {
      buzzer_hw(0);
      t_mark = now;
      if (beeps_left == 0U) busy = 0;
    }
  }
  else if ((now - t_mark) >= BEEP_OFF_MS)
  {
    beeps_left--;
    t_mark = now;
    buzzer_hw(1);
  }
}

uint8_t Buzzer_IsBusy(void)
{
  return busy;
}
