/**
 * @file    encoder.h
 * @brief   Rotary encoder on PC0 (A), PC1 (B), PC2 (SW), decoded in software.
 *
 *          Encoder_Tick1ms() runs from SysTick_Handler (stm32f4xx_it.c), so
 *          rotation and button presses are caught even while the main loop
 *          is busy scanning or drawing.
 *
 *          Short press = select / confirm
 *          Long press  = back / cancel
 */
#ifndef ENCODER_H
#define ENCODER_H

#include <stdint.h>

/* Build options:
 *   ENCODER_COUNTS_PER_DETENT  4 for most EC11/KY-040 parts (default),
 *                              2 for half-step encoders
 *   ENCODER_REVERSE            1 if clockwise moves the wrong way */

typedef enum
{
  ENC_BTN_NONE = 0,
  ENC_BTN_SHORT,
  ENC_BTN_LONG
} Encoder_Button;

void           Encoder_Init(void);
void           Encoder_Tick1ms(void);       /* call from SysTick_Handler     */
int32_t        Encoder_GetSteps(void);      /* detents since last call (+CW) */
Encoder_Button Encoder_GetButton(void);     /* one event, then cleared       */

#endif /* ENCODER_H */
