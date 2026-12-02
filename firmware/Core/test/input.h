/**
 * @file    input.h
 * @brief   User input: B103 (10 kOhm) potentiometer on PC0 (ADC1_IN10)
 *          plus a select button.
 *
 *          Potentiometer : position chooses the menu item or the frequency
 *          Select button : short press = select / confirm
 *                          long press (0.6 s) = back / cancel
 *          The button is the blue USER button B1 on the Nucleo (PC13); an
 *          optional external button on PC2 (BTN_SEL) works the same way.
 */
#ifndef INPUT_H
#define INPUT_H

#include "main.h"
#include <stdint.h>

/* Build options:
 *   POT_REVERSE  1 if turning clockwise moves the wrong way
 *                (or swap the potentiometer's two outer pins) */

typedef enum
{
  BTN_NONE = 0,
  BTN_SHORT,
  BTN_LONG
} Input_Button;

/* Remembers the selected position for one screen, with hysteresis so the
 * choice does not flicker when the knob sits on a boundary. */
typedef struct
{
  int32_t index;   /* -1 = not yet known */
  int32_t n;
} PotZone;

#define POTZONE_INIT  { -1, 0 }

void         Input_Init(ADC_HandleTypeDef *hadc);
void         Input_Update(void);                       /* every loop pass */
uint16_t     Input_PotRaw(void);                       /* filtered 0..4095 */
int32_t      Input_PotZone(PotZone *z, int32_t n);     /* 0..n-1           */
Input_Button Input_GetButton(void);                    /* one event, then cleared */

#endif /* INPUT_H */
