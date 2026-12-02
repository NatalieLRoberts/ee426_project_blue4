/**
 * @file    cc1101.c
 * @brief   Minimal CC1101 receive-only driver for STM32 HAL (blocking SPI).
 */
#include "cc1101.h"
#include "cc1101_regs.h"

#define CC1101_SPI_TIMEOUT_MS   10U
#define CC1101_MISO_TIMEOUT_US  2000U   /* crystal start-up is ~150 us typ. */
#define CC1101_STATE_TIMEOUT_US 5000U   /* covers ~720 us auto-calibration  */

/* ==========================================================================
 * Baseline register profile: 433.92 MHz, OOK/ASK, asynchronous serial RX
 * (demodulated data on GDO0), ~325 kHz RX bandwidth, no sync word.
 *
 * Good for RSSI bring-up and for watching raw OOK remotes on a scope.
 * Report section 6 says to generate profiles in SmartRF Studio 7. Export
 * from there and paste over this table (values are register, value pairs).
 * ========================================================================== */
typedef struct { uint8_t addr; uint8_t value; } CC1101_RegVal;

static const CC1101_RegVal cc1101_profile_ook_433[] =
{
  { CC1101_IOCFG2,   0x0E }, /* GDO2: carrier sense                       */
  { CC1101_IOCFG1,   0x2E }, /* GDO1/SO: hi-Z when CS high (shared bus!)   */
  { CC1101_IOCFG0,   0x0D }, /* GDO0: async serial data out               */
  { CC1101_FIFOTHR,  0x47 },
  { CC1101_PKTCTRL1, 0x04 },
  { CC1101_PKTCTRL0, 0x32 }, /* async serial mode, no CRC, infinite len   */
  { CC1101_CHANNR,   0x00 },
  { CC1101_FSCTRL1,  0x06 }, /* IF = 152 kHz                              */
  { CC1101_FSCTRL0,  0x00 },
  { CC1101_FREQ2,    0x10 }, /* 433.92 MHz @ 26 MHz XOSC                  */
  { CC1101_FREQ1,    0xB0 },
  { CC1101_FREQ0,    0x71 },
  { CC1101_MDMCFG4,  0x57 }, /* RX BW ~325 kHz, DRATE_E = 7               */
  { CC1101_MDMCFG3,  0x83 }, /* ~4.8 kBaud                                */
  { CC1101_MDMCFG2,  0x30 }, /* ASK/OOK, no preamble/sync                 */
  { CC1101_MDMCFG1,  0x22 },
  { CC1101_MDMCFG0,  0xF8 },
  { CC1101_DEVIATN,  0x47 },
  { CC1101_MCSM2,    0x07 },
  { CC1101_MCSM1,    0x30 },
  { CC1101_MCSM0,    0x18 }, /* auto-calibrate on IDLE -> RX              */
  { CC1101_FOCCFG,   0x16 },
  { CC1101_BSCFG,    0x6C },
  { CC1101_AGCCTRL2, 0x03 }, /* OOK AGC settings (TI DN022)               */
  { CC1101_AGCCTRL1, 0x00 },
  { CC1101_AGCCTRL0, 0x91 },
  { CC1101_WORCTRL,  0xFB },
  { CC1101_FREND1,   0x56 },
  { CC1101_FREND0,   0x11 },
  { CC1101_FSCAL3,   0xE9 },
  { CC1101_FSCAL2,   0x2A },
  { CC1101_FSCAL1,   0x00 },
  { CC1101_FSCAL0,   0x1F },
  { CC1101_TEST2,    0x81 },
  { CC1101_TEST1,    0x35 },
  { CC1101_TEST0,    0x09 },
};

#define PROFILE_LEN (sizeof(cc1101_profile_ook_433) / sizeof(cc1101_profile_ook_433[0]))

/* ==========================================================================
 * Microsecond timing using the Cortex-M4 DWT cycle counter
 * ========================================================================== */
static void dwt_init(void)
{
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CTRL        |= DWT_CTRL_CYCCNTENA_Msk;
}

static inline uint32_t us_to_cycles(uint32_t us)
{
  return us * (SystemCoreClock / 1000000U);
}

static void delay_us(uint32_t us)
{
  const uint32_t start = DWT->CYCCNT;
  const uint32_t ticks = us_to_cycles(us);
  while ((DWT->CYCCNT - start) < ticks) { }
}

/* ==========================================================================
 * Chip select / SPI helpers
 * ========================================================================== */
static inline void cs_high(CC1101_t *dev)
{
  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_SET);
}

static inline void cs_low(CC1101_t *dev)
{
  HAL_GPIO_WritePin(dev->cs_port, dev->cs_pin, GPIO_PIN_RESET);
}

/* After CS goes low the CC1101 holds SO high until its crystal is running
 * (CHIP_RDYn). MISO must be low before clocking any data. */
static CC1101_Status wait_miso_low(CC1101_t *dev)
{
  const uint32_t start = DWT->CYCCNT;
  const uint32_t limit = us_to_cycles(CC1101_MISO_TIMEOUT_US);

  while (HAL_GPIO_ReadPin(dev->miso_port, dev->miso_pin) == GPIO_PIN_SET)
  {
    if ((DWT->CYCCNT - start) > limit)
    {
      return CC1101_ERR_TIMEOUT;
    }
  }
  return CC1101_OK;
}

static CC1101_Status select_chip(CC1101_t *dev)
{
  cs_low(dev);
  if (wait_miso_low(dev) != CC1101_OK)
  {
    cs_high(dev);
    return CC1101_ERR_TIMEOUT;
  }
  return CC1101_OK;
}

static CC1101_Status xfer(CC1101_t *dev, uint8_t tx, uint8_t *rx)
{
  uint8_t dummy;
  if (HAL_SPI_TransmitReceive(dev->hspi, &tx, rx ? rx : &dummy, 1,
                              CC1101_SPI_TIMEOUT_MS) != HAL_OK)
  {
    return CC1101_ERR_SPI;
  }
  return CC1101_OK;
}

/* ==========================================================================
 * Low-level register access
 * ========================================================================== */
CC1101_Status CC1101_WriteReg(CC1101_t *dev, uint8_t addr, uint8_t value)
{
  CC1101_Status st = select_chip(dev);
  if (st != CC1101_OK) return st;

  st = xfer(dev, (uint8_t)(addr | CC1101_WRITE_SINGLE), NULL);
  if (st == CC1101_OK) st = xfer(dev, value, NULL);

  cs_high(dev);
  return st;
}

CC1101_Status CC1101_ReadReg(CC1101_t *dev, uint8_t addr, uint8_t *value)
{
  CC1101_Status st = select_chip(dev);
  if (st != CC1101_OK) return st;

  st = xfer(dev, (uint8_t)(addr | CC1101_READ_SINGLE), NULL);
  if (st == CC1101_OK) st = xfer(dev, 0x00, value);

  cs_high(dev);
  return st;
}

CC1101_Status CC1101_WriteBurst(CC1101_t *dev, uint8_t addr, const uint8_t *buf, uint8_t len)
{
  CC1101_Status st = select_chip(dev);
  if (st != CC1101_OK) return st;

  st = xfer(dev, (uint8_t)(addr | CC1101_WRITE_BURST), NULL);
  for (uint8_t i = 0; (i < len) && (st == CC1101_OK); i++)
  {
    st = xfer(dev, buf[i], NULL);
  }

  cs_high(dev);
  return st;
}

CC1101_Status CC1101_ReadBurst(CC1101_t *dev, uint8_t addr, uint8_t *buf, uint8_t len)
{
  CC1101_Status st = select_chip(dev);
  if (st != CC1101_OK) return st;

  st = xfer(dev, (uint8_t)(addr | CC1101_READ_BURST), NULL);
  for (uint8_t i = 0; (i < len) && (st == CC1101_OK); i++)
  {
    st = xfer(dev, 0x00, &buf[i]);
  }

  cs_high(dev);
  return st;
}

/* Status registers (0x30..0x3D) must be read with the burst bit set,
 * otherwise the address is treated as a command strobe.
 * Errata SWRZ020: RSSI/MARCSTATE etc. can be corrupted if they update
 * mid-read, so read until two consecutive values match. */
CC1101_Status CC1101_ReadStatus(CC1101_t *dev, uint8_t addr, uint8_t *value)
{
  uint8_t a, b;
  CC1101_Status st;

  for (int tries = 0; tries < 8; tries++)
  {
    if ((st = CC1101_ReadBurst(dev, addr, &a, 1)) != CC1101_OK) return st;
    if ((st = CC1101_ReadBurst(dev, addr, &b, 1)) != CC1101_OK) return st;
    if (a == b)
    {
      *value = a;
      return CC1101_OK;
    }
  }
  *value = b;
  return CC1101_OK;
}

CC1101_Status CC1101_Strobe(CC1101_t *dev, uint8_t cmd, uint8_t *chip_status)
{
  CC1101_Status st = select_chip(dev);
  if (st != CC1101_OK) return st;

  st = xfer(dev, cmd, chip_status);

  cs_high(dev);
  return st;
}

/* ==========================================================================
 * Reset and initialisation
 * ========================================================================== */

/* Manual power-on reset sequence, datasheet section 19.1.2. */
CC1101_Status CC1101_Reset(CC1101_t *dev)
{
  cs_high(dev);
  delay_us(5);
  cs_low(dev);
  delay_us(10);
  cs_high(dev);
  delay_us(45);

  CC1101_Status st = select_chip(dev);
  if (st != CC1101_OK) return st;

  st = xfer(dev, CC1101_SRES, NULL);
  if (st == CC1101_OK)
  {
    delay_us(100);             /* let SO go high before polling it, so the */
    st = wait_miso_low(dev);   /* wait really covers the whole reset        */
  }

  cs_high(dev);
  return st;
}

static CC1101_Status wait_marcstate(CC1101_t *dev, uint8_t wanted)
{
  const uint32_t start = DWT->CYCCNT;
  const uint32_t limit = us_to_cycles(CC1101_STATE_TIMEOUT_US);
  uint8_t state;

  do
  {
    CC1101_Status st = CC1101_ReadStatus(dev, CC1101_MARCSTATE, &state);
    if (st != CC1101_OK) return st;
    if ((state & CC1101_MARC_MASK) == wanted) return CC1101_OK;
  } while ((DWT->CYCCNT - start) < limit);

  return CC1101_ERR_TIMEOUT;
}

CC1101_Status CC1101_Init(CC1101_t *dev, CC1101_Info *info)
{
  CC1101_Status st;
  uint8_t partnum = 0xFF, version = 0xFF;

  dwt_init();
  cs_high(dev);
  HAL_Delay(1);

  if ((st = CC1101_Reset(dev)) != CC1101_OK) return st;

  if ((st = CC1101_ReadStatus(dev, CC1101_PARTNUM, &partnum)) != CC1101_OK) return st;
  if ((st = CC1101_ReadStatus(dev, CC1101_VERSION, &version)) != CC1101_OK) return st;

  if (info != NULL)
  {
    info->partnum = partnum;
    info->version = version;
  }

  /* 0x00/0xFF on VERSION almost always means MISO stuck low/high:
   * wrong wiring, no power, or another device driving MISO. */
  if ((partnum != 0x00) || (version == 0x00) || (version == 0xFF))
  {
    return CC1101_ERR_NOT_FOUND;
  }

  /* Write the profile, then read every register back. A mismatch here
   * points at SPI mode/speed, wiring or signal-integrity problems.
   * One retry covers a write that landed while the chip was still busy. */
  for (int attempt = 0; attempt < 2; attempt++)
  {
    int bad = 0;

    for (uint32_t i = 0; i < PROFILE_LEN; i++)
    {
      st = CC1101_WriteReg(dev, cc1101_profile_ook_433[i].addr,
                                cc1101_profile_ook_433[i].value);
      if (st != CC1101_OK) return st;
    }

    for (uint32_t i = 0; i < PROFILE_LEN; i++)
    {
      uint8_t rb;
      st = CC1101_ReadReg(dev, cc1101_profile_ook_433[i].addr, &rb);
      if (st != CC1101_OK) return st;
      if (rb != cc1101_profile_ook_433[i].value)
      {
        if (info != NULL)
        {
          info->bad_addr  = cc1101_profile_ook_433[i].addr;
          info->bad_wrote = cc1101_profile_ook_433[i].value;
          info->bad_read  = rb;
        }
        bad = 1;
        break;
      }
    }

    if (!bad) break;
    if (attempt == 1) return CC1101_ERR_VERIFY;
  }

  dev->freq_hz = 433920000UL;
  return CC1101_Idle(dev);
}

/* ==========================================================================
 * Radio control
 * ========================================================================== */
CC1101_Status CC1101_Idle(CC1101_t *dev)
{
  CC1101_Status st = CC1101_Strobe(dev, CC1101_SIDLE, NULL);
  if (st != CC1101_OK) return st;
  return wait_marcstate(dev, CC1101_MARC_IDLE);
}

CC1101_Status CC1101_EnterRx(CC1101_t *dev)
{
  CC1101_Status st;

  if ((st = CC1101_Idle(dev)) != CC1101_OK) return st;
  if ((st = CC1101_Strobe(dev, CC1101_SFRX, NULL)) != CC1101_OK) return st;
  if ((st = CC1101_Strobe(dev, CC1101_SRX, NULL)) != CC1101_OK) return st;

  /* MCSM0.FS_AUTOCAL = 1 -> synthesizer calibrates (~720 us) before RX. */
  return wait_marcstate(dev, CC1101_MARC_RX);
}

/* FREQ[23:0] = f_carrier * 2^16 / f_XOSC.
 * Must be written in IDLE. Call CC1101_EnterRx() afterwards. */
CC1101_Status CC1101_SetFrequency(CC1101_t *dev, uint32_t freq_hz)
{
  const uint32_t word =
      (uint32_t)((((uint64_t)freq_hz << 16) + (CC1101_FXOSC_HZ / 2U)) / CC1101_FXOSC_HZ);

  const uint8_t regs[3] =
  {
    (uint8_t)((word >> 16) & 0xFFU),
    (uint8_t)((word >> 8)  & 0xFFU),
    (uint8_t)( word        & 0xFFU),
  };

  CC1101_Status st = CC1101_Idle(dev);
  if (st != CC1101_OK) return st;

  st = CC1101_WriteBurst(dev, CC1101_FREQ2, regs, 3);
  if (st == CC1101_OK) dev->freq_hz = freq_hz;
  return st;
}

/* Datasheet section 17.3: RSSI register is 2's complement, 0.5 dB/LSB. */
int16_t CC1101_RawRssiToDbmX10(uint8_t raw)
{
  const int16_t half_db = (raw >= 128U) ? (int16_t)((int16_t)raw - 256) : (int16_t)raw;
  return (int16_t)(half_db * 5 - CC1101_RSSI_OFFSET_DB * 10);
}

CC1101_Status CC1101_ReadRssi(CC1101_t *dev, int16_t *dbm_x10)
{
  uint8_t raw;
  CC1101_Status st = CC1101_ReadStatus(dev, CC1101_RSSI, &raw);
  if (st == CC1101_OK) *dbm_x10 = CC1101_RawRssiToDbmX10(raw);
  return st;
}

CC1101_Status CC1101_MeasureAt(CC1101_t *dev, uint32_t freq_hz, int16_t *dbm_x10)
{
  CC1101_Status st;

  if ((st = CC1101_SetFrequency(dev, freq_hz)) != CC1101_OK) return st;
  if ((st = CC1101_EnterRx(dev)) != CC1101_OK) return st;

  delay_us(CC1101_RSSI_SETTLE_US);
  return CC1101_ReadRssi(dev, dbm_x10);
}
