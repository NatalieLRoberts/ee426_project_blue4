/**
 * @file    board_pins.h
 * @brief   Pin map for the 433 MHz RF Signal Analyzer (NUCLEO-F446RE).
 *          Follows "RF Analyzer Pin Plan" (EE 426, Blue Team 4) exactly.
 *          Names match the KiCad nets; use the same names as CubeMX
 *          user labels so main.h generates them.
 *
 *  GPIO   Header   KiCad net     Function                  CubeMX setting
 *  -----  -------  ------------  ------------------------  ---------------------------------
 *  PA5    CN10-11  SPI1_SCK      Shared SPI clock          SPI1_SCK  (AF5)
 *  PA7    CN10-15  SPI1_MOSI     Shared controller out     SPI1_MOSI (AF5)
 *  PA6    CN10-13  SPI1_MISO     Shared controller in      SPI1_MISO (AF5)
 *  PB6    CN10-17  RF_CS         CC1101 chip select        GPIO_Output, initial High
 *  PB0    CN7-34   RF_GDO0       Radio interrupt input     GPIO_Input (EXTI0 later)
 *  PC3    CN7-37   RF_GDO2       Optional radio status     GPIO_Input
 *  PB7    CN7-21   TFT_CS        Display chip select       GPIO_Output, initial High
 *  PA8    CN10-23  TFT_DC        Display command/data      GPIO_Output, initial Low
 *  PA9    CN10-21  TFT_RST       Display reset             GPIO_Output, initial High
 *  PC0    CN7-38   ENC_A         Encoder input A           GPIO_Input, pull-up
 *  PC1    CN7-36   ENC_B         Encoder input B           GPIO_Input, pull-up
 *  PC2    CN7-35   ENC_SW        Encoder switch            GPIO_Input, pull-up
 *  PB8    CN10-3   BUZZER_CTRL   Buzzer driver control     TIM4_CH3 PWM (or GPIO_Output, Low)
 *  PB9    CN10-5   SD_CS         MicroSD chip select       GPIO_Output, initial High
 *  3.3 V  CN7-16   3V3           Peripheral supply
 *  GND    CN7-8    GND           Common ground
 *  E5V    CN7-6    E5V           Reserved 5 V input (prototype on USB)
 *
 *  Debug only (not on the headers by default): USART2 PA2/PA3 -> ST-LINK
 *  virtual COM port, SWD PA13/PA14.
 *
 *  Notes:
 *  - PC0/PC1 have no timer channels, so the encoder is decoded in software
 *    from the 1 ms SysTick (see encoder.c). This also leaves EXTI line 0
 *    free for RF_GDO0 (PB0); PC0 and PB0 cannot both use EXTI0.
 *  - TFT SDA-O (its MISO) stays unconnected initially, per the pin plan.
 */
#ifndef BOARD_PINS_H
#define BOARD_PINS_H

#include "main.h"

/* ---- Shared SPI1 (MISO is polled by the CC1101 driver for CHIP_RDYn) ----- */
#define SPI1_MISO_Pin          GPIO_PIN_6
#define SPI1_MISO_GPIO_Port    GPIOA

/* ---- CC1101 -------------------------------------------------------------- */
#ifndef RF_CS_Pin
#define RF_CS_Pin              GPIO_PIN_6
#define RF_CS_GPIO_Port        GPIOB
#endif
#ifndef RF_GDO0_Pin
#define RF_GDO0_Pin            GPIO_PIN_0
#define RF_GDO0_GPIO_Port      GPIOB
#endif
#ifndef RF_GDO2_Pin
#define RF_GDO2_Pin            GPIO_PIN_3
#define RF_GDO2_GPIO_Port      GPIOC
#endif

/* ---- TFT ----------------------------------------------------------------- */
#ifndef TFT_CS_Pin
#define TFT_CS_Pin             GPIO_PIN_7
#define TFT_CS_GPIO_Port       GPIOB
#endif
#ifndef TFT_DC_Pin
#define TFT_DC_Pin             GPIO_PIN_8
#define TFT_DC_GPIO_Port       GPIOA
#endif
#ifndef TFT_RST_Pin
#define TFT_RST_Pin            GPIO_PIN_9
#define TFT_RST_GPIO_Port      GPIOA
#endif

/* ---- MicroSD ------------------------------------------------------------- */
#ifndef SD_CS_Pin
#define SD_CS_Pin              GPIO_PIN_9
#define SD_CS_GPIO_Port        GPIOB
#endif

/* ---- Rotary encoder ------------------------------------------------------ */
#ifndef ENC_A_Pin
#define ENC_A_Pin              GPIO_PIN_0
#define ENC_A_GPIO_Port        GPIOC
#endif
#ifndef ENC_B_Pin
#define ENC_B_Pin              GPIO_PIN_1
#define ENC_B_GPIO_Port        GPIOC
#endif
#ifndef ENC_SW_Pin
#define ENC_SW_Pin             GPIO_PIN_2
#define ENC_SW_GPIO_Port       GPIOC
#endif

/* ---- Buzzer (GPIO mode only; PWM mode uses TIM4_CH3 on the same pin) ----- */
#ifndef BUZZER_CTRL_Pin
#define BUZZER_CTRL_Pin        GPIO_PIN_8
#define BUZZER_CTRL_GPIO_Port  GPIOB
#endif

#endif /* BOARD_PINS_H */
