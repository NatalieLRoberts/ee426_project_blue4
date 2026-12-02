/**
 * @file    buzzer.h
 * @brief   Non-blocking piezo buzzer feedback.
 *
 *          Team convention:   1 short beep  = process succeeded
 *                             2 short beeps = error
 *                             1 long beep   = RF signal detected (alert)
 *
 *          Call Buzzer_Update() every main-loop pass; beeps play in the
 *          background so scanning and the UI keep running.
 */
#ifndef BUZZER_H
#define BUZZER_H

#include <stdint.h>

/* Build options (set here or with -D in CMake):
 *   BUZZER_PASSIVE      1 = piezo driven by TIM4_CH3 PWM on PB8 (default,
 *                           matches the architecture diagram)
 *                       0 = active buzzer switched by plain GPIO on PB8
 *   PB8 (BUZZER_CTRL) goes to a transistor driver, per the pin plan.
 *   BUZZER_ACTIVE_LEVEL GPIO mode only: GPIO_PIN_SET (default) or
 *                       GPIO_PIN_RESET for active-low modules */

void    Buzzer_Init(void);
void    Buzzer_Update(void);
void    Buzzer_Beep(uint8_t count);   /* short beeps */
void    Buzzer_Alert(void);           /* one long beep */
uint8_t Buzzer_IsBusy(void);

static inline void Buzzer_Success(void) { Buzzer_Beep(1); }
static inline void Buzzer_Error(void)   { Buzzer_Beep(2); }

#endif /* BUZZER_H */
