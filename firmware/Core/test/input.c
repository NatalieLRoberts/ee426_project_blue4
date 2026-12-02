/**
 * @file    input.c
 * @brief   Potentiometer (ADC1_IN10 on PC0) + debounced select button.
 *          Everything is polled from the main loop via Input_Update().
 */
#include "input.h"
#include "board_pins.h"

#ifndef POT_REVERSE
#define POT_REVERSE        0
#endif

#define POT_SAMPLE_MS      5U     /* ADC read every 5 ms                 */
#define POT_FILTER_DIV     8      /* smoothing: new = old + (raw-old)/8  */
#define POT_FULL_SCALE     4096   /* 12-bit ADC                          */
#define BTN_DEBOUNCE_MS    20U
#define BTN_LONG_MS        600U

static ADC_HandleTypeDef *pot_adc;
static uint16_t pot_last_raw;
static int32_t  pot_filt_x16;     /* filtered value x16 (extra precision) */
static uint32_t pot_last_sample;

static uint8_t  btn_raw_last;
static uint8_t  btn_stable;       /* 1 = pressed (debounced) */
static uint32_t btn_raw_time;
static uint32_t btn_press_time;
static uint8_t  btn_long_sent;
static Input_Button btn_event;

/* ---- Potentiometer ------------------------------------------------------- */
static uint16_t adc_read(void)
{
  if (HAL_ADC_Start(pot_adc) == HAL_OK)
  {
    if (HAL_ADC_PollForConversion(pot_adc, 2U) == HAL_OK)
    {
      pot_last_raw = (uint16_t)HAL_ADC_GetValue(pot_adc);
    }
    HAL_ADC_Stop(pot_adc);
  }
  return pot_last_raw;   /* on a failed read, keep the previous value */
}

/* ---- Button: B1 on the Nucleo (pressed = low) or external BTN_SEL -------- */
static uint8_t button_pressed(void)
{
  const uint8_t b1  = (HAL_GPIO_ReadPin(B1_GPIO_Port, B1_Pin) == GPIO_PIN_RESET) ? 1U : 0U;
  const uint8_t ext = (HAL_GPIO_ReadPin(BTN_SEL_GPIO_Port, BTN_SEL_Pin) == GPIO_PIN_RESET) ? 1U : 0U;
  return (uint8_t)(b1 | ext);
}

void Input_Init(ADC_HandleTypeDef *hadc)
{
  pot_adc         = hadc;
  pot_last_raw    = 0;
  pot_filt_x16    = (int32_t)adc_read() * 16;   /* start at the real position */
  pot_last_sample = HAL_GetTick();

  btn_raw_last    = button_pressed();
  btn_stable      = btn_raw_last;
  btn_raw_time    = HAL_GetTick();
  btn_long_sent   = btn_stable;   /* held at boot: ignore until released */
  btn_event       = BTN_NONE;
}

void Input_Update(void)
{
  const uint32_t now = HAL_GetTick();

  /* ---- Potentiometer sampling + smoothing ------------------------------- */
  if ((now - pot_last_sample) >= POT_SAMPLE_MS)
  {
    pot_last_sample = now;
    const int32_t raw_x16 = (int32_t)adc_read() * 16;
    pot_filt_x16 += (raw_x16 - pot_filt_x16) / POT_FILTER_DIV;
  }

  /* ---- Button debounce, short / long press ------------------------------ */
  const uint8_t raw = button_pressed();
  if (raw != btn_raw_last)
  {
    btn_raw_last = raw;
    btn_raw_time = now;
  }

  if (((now - btn_raw_time) >= BTN_DEBOUNCE_MS) && (raw != btn_stable))
  {
    btn_stable = raw;
    if (raw)
    {
      btn_press_time = now;
      btn_long_sent  = 0;
    }
    else if (!btn_long_sent)
    {
      btn_event = BTN_SHORT;
    }
  }

  if (btn_stable && !btn_long_sent && ((now - btn_press_time) >= BTN_LONG_MS))
  {
    btn_long_sent = 1;
    btn_event     = BTN_LONG;
  }
}

uint16_t Input_PotRaw(void)
{
  int32_t v = pot_filt_x16 / 16;
  if (v < 0)    v = 0;
  if (v > 4095) v = 4095;
#if POT_REVERSE
  v = 4095 - v;
#endif
  return (uint16_t)v;
}

/* Splits the knob's travel into n equal zones. The index only changes once
 * the knob is clearly past a boundary (hysteresis), so it never flickers. */
int32_t Input_PotZone(PotZone *z, int32_t n)
{
  if (n <= 1) return 0;

  const int32_t v = (int32_t)Input_PotRaw();

  if ((z->n != n) || (z->index < 0) || (z->index >= n))
  {
    z->n     = n;
    z->index = (v * n) / POT_FULL_SCALE;
    return z->index;
  }

  const int32_t width = POT_FULL_SCALE / n;
  int32_t hyst = width / 4;
  if (hyst > 40) hyst = 40;
  if (hyst < 2)  hyst = 2;

  const int32_t lo = (z->index * POT_FULL_SCALE) / n;
  const int32_t hi = ((z->index + 1) * POT_FULL_SCALE) / n;

  if ((v < lo - hyst) || (v >= hi + hyst))
  {
    int32_t idx = (v * n) / POT_FULL_SCALE;
    if (idx < 0)     idx = 0;
    if (idx > n - 1) idx = n - 1;
    z->index = idx;
  }
  return z->index;
}

Input_Button Input_GetButton(void)
{
  const Input_Button e = btn_event;
  btn_event = BTN_NONE;
  return e;
}
