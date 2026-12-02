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
 *  PC0    CN7-38   POT_WIPER     B103 potentiometer wiper  ADC1_IN10 (A5 on Arduino header)
 *  PC2    CN7-35   BTN_SEL       Optional external button  GPIO_Input, pull-up
 *  PC13   (on board) B1          Blue USER button = select GPIO_Input (board default)
 *  PB8    CN10-3   BUZZER_CTRL   Buzzer driver control     TIM4_CH3 PWM (or GPIO_Output, Low)
 *  PB9    CN10-5   SD_CS         MicroSD chip select       GPIO_Output, initial High
 *  3.3 V  CN7-16   3V3           Peripheral supply
 *  GND    CN7-8    GND           Common ground
 *  E5V    CN7-6    E5V           Reserved 5 V input (prototype on USB)
 *
 *  Debug only (not on the headers by default): USART2 PA2/PA3 -> ST-LINK
 *  virtual COM port, SWD PA13/PA14.
 *
 *  Potentiometer: outer pins to 3V3 (CN7-16) and GND, wiper to PC0.
 *  Never 5 V: the ADC input is limited to 3.3 V. PC1 is now free.
 *
 *  Notes:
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

/* ---- User input: potentiometer on PC0 is read through ADC1 (hadc1) ------- */
#ifndef BTN_SEL_Pin
#define BTN_SEL_Pin            GPIO_PIN_2       /* optional external button */
#define BTN_SEL_GPIO_Port      GPIOC
#endif
#ifndef B1_Pin
#define B1_Pin                 GPIO_PIN_13      /* blue USER button on the Nucleo */
#define B1_GPIO_Port           GPIOC
#endif

/* ---- Buzzer (GPIO mode only; PWM mode uses TIM4_CH3 on the same pin) ----- */
#ifndef BUZZER_CTRL_Pin
#define BUZZER_CTRL_Pin        GPIO_PIN_8
#define BUZZER_CTRL_GPIO_Port  GPIOB
#endif

#endif /* BOARD_PINS_H */
