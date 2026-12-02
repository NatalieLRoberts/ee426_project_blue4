/**
 * @file    cc1101.h
 * @brief   Minimal CC1101 receive-only driver for STM32 HAL (blocking SPI).
 *
 * The CC1101 shares the SPI bus with the TFT and MicroSD (report section 4),
 * so every transaction asserts and releases its own chip select. Never
 * leave CS low between calls.
 */
#ifndef CC1101_H
#define CC1101_H

#include "main.h"     /* pulls in stm32f4xx_hal.h */
#include <stdint.h>

/* Crystal on the RC-CC1101-SPI-SMT-434 module. Verify against the module
 * datasheet; every frequency calculation depends on it. */
#ifndef CC1101_FXOSC_HZ
#define CC1101_FXOSC_HZ        26000000UL
#endif

/* RSSI offset for 433 MHz (CC1101 datasheet, Table 31). */
#ifndef CC1101_RSSI_OFFSET_DB
#define CC1101_RSSI_OFFSET_DB  74
#endif

/* Time to let RSSI settle after entering RX, in microseconds. */
#ifndef CC1101_RSSI_SETTLE_US
#define CC1101_RSSI_SETTLE_US  1000U
#endif

typedef enum
{
  CC1101_OK = 0,
  CC1101_ERR_SPI,        /* HAL SPI call failed                         */
  CC1101_ERR_TIMEOUT,    /* MISO never went low / state never reached   */
  CC1101_ERR_NOT_FOUND,  /* PARTNUM/VERSION wrong: wiring or power issue */
  CC1101_ERR_VERIFY      /* register read-back mismatch                 */
} CC1101_Status;

typedef struct
{
  SPI_HandleTypeDef *hspi;
  GPIO_TypeDef      *cs_port;
  uint16_t           cs_pin;
  GPIO_TypeDef      *miso_port;  /* MISO is polled for CHIP_RDYn */
  uint16_t           miso_pin;
  uint32_t           freq_hz;    /* last frequency programmed   */
} CC1101_t;

typedef struct
{
  uint8_t partnum;   /* expected 0x00                       */
  uint8_t version;   /* typically 0x14 (0x04 on old silicon) */
  uint8_t bad_addr;  /* on CC1101_ERR_VERIFY: register that failed */
  uint8_t bad_wrote; /*   value written                            */
  uint8_t bad_read;  /*   value read back                          */
} CC1101_Info;

/* ---- Bring-up ------------------------------------------------------------ */
CC1101_Status CC1101_Init(CC1101_t *dev, CC1101_Info *info);
CC1101_Status CC1101_Reset(CC1101_t *dev);

/* ---- Low-level access ---------------------------------------------------- */
CC1101_Status CC1101_WriteReg(CC1101_t *dev, uint8_t addr, uint8_t value);
CC1101_Status CC1101_ReadReg(CC1101_t *dev, uint8_t addr, uint8_t *value);
CC1101_Status CC1101_WriteBurst(CC1101_t *dev, uint8_t addr, const uint8_t *buf, uint8_t len);
CC1101_Status CC1101_ReadBurst(CC1101_t *dev, uint8_t addr, uint8_t *buf, uint8_t len);
CC1101_Status CC1101_ReadStatus(CC1101_t *dev, uint8_t addr, uint8_t *value);
CC1101_Status CC1101_Strobe(CC1101_t *dev, uint8_t cmd, uint8_t *chip_status);

/* ---- Radio control ------------------------------------------------------- */
CC1101_Status CC1101_Idle(CC1101_t *dev);
CC1101_Status CC1101_EnterRx(CC1101_t *dev);
CC1101_Status CC1101_SetFrequency(CC1101_t *dev, uint32_t freq_hz);
CC1101_Status CC1101_ReadRssi(CC1101_t *dev, int16_t *dbm_x10);
int16_t       CC1101_RawRssiToDbmX10(uint8_t raw);

/* Tune, enter RX, wait for settling, read RSSI. Used by the scanner. */
CC1101_Status CC1101_MeasureAt(CC1101_t *dev, uint32_t freq_hz, int16_t *dbm_x10);

#endif /* CC1101_H */
