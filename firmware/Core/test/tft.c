/**
 * @file    tft.c
 * @brief   3.5" 320x480 SPI TFT driver: ST7796S / ILI9488 / ILI9486.
 *
 *  Shared-bus rules:
 *   - TFT_CS is low only while a TFT transfer is in progress.
 *   - SPI1 is switched to a faster clock (TFT_SPI_PRESCALER) for TFT
 *     transfers only, then restored, so the CC1101 always sees its own
 *     slower setting.
 */
#include "tft.h"
#include "board_pins.h"
#include <stdarg.h>
#include <stdio.h>

extern SPI_HandleTypeDef hspi1;

/* Faster SPI clock for TFT transfers only (APB2 / 2 = 8 MHz at a 16 MHz
 * clock), used when TFT_SPI_FAST is 1 (tft.h). */
#ifndef TFT_SPI_PRESCALER
#define TFT_SPI_PRESCALER   SPI_BAUDRATEPRESCALER_2
#endif

#define TFT_SPI_TIMEOUT_MS  100U

#define MAX_BYTES_PER_PIXEL  3U  /* ILI9488 in SPI mode cannot do 16-bit colour */

/* MADCTL bits */
#define MADCTL_MY   0x80U
#define MADCTL_MX   0x40U
#define MADCTL_MV   0x20U
#define MADCTL_BGR  0x08U

static uint16_t tft_w = 480;
static uint16_t tft_h = 320;
static uint8_t  tft_ctrl = TFT_CONTROLLER;
static uint8_t  tft_bpp  = 2;          /* bytes per pixel on the wire */
static uint8_t  tft_fast = TFT_SPI_FAST;

/* ==========================================================================
 * Controller start-up sequences
 * ========================================================================== */
typedef struct
{
  uint8_t  cmd;
  uint8_t  len;
  uint8_t  data[15];
  uint16_t delay_ms;
} TFT_InitCmd;

static const TFT_InitCmd seq_st7796s[] =
{
  { 0x01, 0,  {0},                                    120 }, /* software reset  */
  { 0x11, 0,  {0},                                    120 }, /* sleep out       */
  { 0xF0, 1,  {0xC3},                                   0 }, /* command set 2   */
  { 0xF0, 1,  {0x96},                                   0 },
  { 0x3A, 1,  {0x55},                                   0 }, /* 16-bit colour   */
  { 0xB4, 1,  {0x01},                                   0 }, /* 1-dot inversion */
  { 0xB6, 3,  {0x80, 0x02, 0x3B},                       0 },
  { 0xE8, 8,  {0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33}, 0 },
  { 0xC1, 1,  {0x06},                                   0 },
  { 0xC2, 1,  {0xA7},                                   0 },
  { 0xC5, 1,  {0x18},                                 120 },
  { 0xE0, 14, {0xF0, 0x09, 0x0B, 0x06, 0x04, 0x15, 0x2F, 0x54,
               0x42, 0x3C, 0x17, 0x14, 0x18, 0x1B},     0 }, /* gamma + */
  { 0xE1, 14, {0xE0, 0x09, 0x0B, 0x06, 0x04, 0x03, 0x2B, 0x43,
               0x42, 0x3B, 0x16, 0x14, 0x17, 0x1B},   120 }, /* gamma - */
  { 0xF0, 1,  {0x3C},                                   0 },
  { 0xF0, 1,  {0x69},                                 120 },
};
static const TFT_InitCmd seq_ili9488[] =
{
  { 0x01, 0,  {0},                                    120 },
  { 0xE0, 15, {0x00, 0x03, 0x09, 0x08, 0x16, 0x0A, 0x3F, 0x78,
               0x4C, 0x09, 0x0A, 0x08, 0x16, 0x1A, 0x0F}, 0 },
  { 0xE1, 15, {0x00, 0x16, 0x19, 0x03, 0x0F, 0x05, 0x32, 0x45,
               0x46, 0x04, 0x0E, 0x0D, 0x35, 0x37, 0x0F}, 0 },
  { 0xC0, 2,  {0x17, 0x15},                             0 },
  { 0xC1, 1,  {0x41},                                   0 },
  { 0xC5, 3,  {0x00, 0x12, 0x80},                       0 },
  { 0x3A, 1,  {0x66},                                   0 }, /* 18-bit colour */
  { 0xB0, 1,  {0x00},                                   0 },
  { 0xB1, 1,  {0xA0},                                   0 },
  { 0xB4, 1,  {0x02},                                   0 },
  { 0xB6, 3,  {0x02, 0x02, 0x3B},                       0 },
  { 0xB7, 1,  {0xC6},                                   0 },
  { 0xF7, 4,  {0xA9, 0x51, 0x2C, 0x82},                 0 },
  { 0x11, 0,  {0},                                    120 },
};
static const TFT_InitCmd seq_ili9486[] =
{
  { 0x01, 0,  {0},                                    120 },
  { 0x11, 0,  {0},                                    120 },
  { 0x3A, 1,  {0x55},                                   0 },
  { 0xC0, 2,  {0x0E, 0x0E},                             0 },
  { 0xC1, 2,  {0x41, 0x00},                             0 },
  { 0xC2, 1,  {0x55},                                   0 },
  { 0xC5, 4,  {0x00, 0x00, 0x00, 0x00},                 0 },
  { 0xE0, 15, {0x0F, 0x1F, 0x1C, 0x0C, 0x0F, 0x08, 0x48, 0x98,
               0x37, 0x0A, 0x13, 0x04, 0x11, 0x0D, 0x00}, 0 },
  { 0xE1, 15, {0x0F, 0x32, 0x2E, 0x0B, 0x0D, 0x05, 0x47, 0x75,
               0x37, 0x06, 0x10, 0x03, 0x24, 0x20, 0x00}, 0 },
};

#define SEQ_LEN(a)  (sizeof(a) / sizeof((a)[0]))

/* ==========================================================================
 * 5x7 font, ASCII 0x20..0x7E. One byte per column, bit 0 = top row,
 * bit 7 = descender row (g j p q y).
 * ========================================================================== */
static const uint8_t font5x7[95][5] =
{
  {0x00,0x00,0x00,0x00,0x00}, {0x00,0x00,0x5F,0x00,0x00}, {0x00,0x07,0x00,0x07,0x00}, /*   ! " */
  {0x14,0x7F,0x14,0x7F,0x14}, {0x24,0x2A,0x7F,0x2A,0x12}, {0x23,0x13,0x08,0x64,0x62}, /* # $ % */
  {0x36,0x49,0x55,0x22,0x50}, {0x00,0x05,0x03,0x00,0x00}, {0x00,0x1C,0x22,0x41,0x00}, /* & ' ( */
  {0x00,0x41,0x22,0x1C,0x00}, {0x08,0x2A,0x1C,0x2A,0x08}, {0x08,0x08,0x3E,0x08,0x08}, /* ) * + */
  {0x00,0x50,0x30,0x00,0x00}, {0x08,0x08,0x08,0x08,0x08}, {0x00,0x60,0x60,0x00,0x00}, /* , - . */
  {0x20,0x10,0x08,0x04,0x02}, {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00}, /* / 0 1 */
  {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31}, {0x18,0x14,0x12,0x7F,0x10}, /* 2 3 4 */
  {0x27,0x45,0x45,0x45,0x39}, {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03}, /* 5 6 7 */
  {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E}, {0x00,0x36,0x36,0x00,0x00}, /* 8 9 : */
  {0x00,0x56,0x36,0x00,0x00}, {0x00,0x08,0x14,0x22,0x41}, {0x14,0x14,0x14,0x14,0x14}, /* ; < = */
  {0x41,0x22,0x14,0x08,0x00}, {0x02,0x01,0x51,0x09,0x06}, {0x32,0x49,0x79,0x41,0x3E}, /* > ? @ */
  {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36}, {0x3E,0x41,0x41,0x41,0x22}, /* A B C */
  {0x7F,0x41,0x41,0x22,0x1C}, {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x01,0x01}, /* D E F */
  {0x3E,0x41,0x41,0x51,0x32}, {0x7F,0x08,0x08,0x08,0x7F}, {0x00,0x41,0x7F,0x41,0x00}, /* G H I */
  {0x20,0x40,0x41,0x3F,0x01}, {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40}, /* J K L */
  {0x7F,0x02,0x04,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F}, {0x3E,0x41,0x41,0x41,0x3E}, /* M N O */
  {0x7F,0x09,0x09,0x09,0x06}, {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46}, /* P Q R */
  {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01}, {0x3F,0x40,0x40,0x40,0x3F}, /* S T U */
  {0x1F,0x20,0x40,0x20,0x1F}, {0x7F,0x20,0x18,0x20,0x7F}, {0x63,0x14,0x08,0x14,0x63}, /* V W X */
  {0x03,0x04,0x78,0x04,0x03}, {0x61,0x51,0x49,0x45,0x43}, {0x00,0x7F,0x41,0x41,0x00}, /* Y Z [ */
  {0x02,0x04,0x08,0x10,0x20}, {0x00,0x41,0x41,0x7F,0x00}, {0x04,0x02,0x01,0x02,0x04}, /* \ ] ^ */
  {0x40,0x40,0x40,0x40,0x40}, {0x00,0x01,0x02,0x04,0x00}, {0x20,0x54,0x54,0x54,0x78}, /* _ ` a */
  {0x7F,0x48,0x44,0x44,0x38}, {0x38,0x44,0x44,0x44,0x20}, {0x38,0x44,0x44,0x48,0x7F}, /* b c d */
  {0x38,0x54,0x54,0x54,0x18}, {0x08,0x7E,0x09,0x01,0x02}, {0x18,0xA4,0xA4,0xA4,0x7C}, /* e f g */
  {0x7F,0x08,0x04,0x04,0x78}, {0x00,0x44,0x7D,0x40,0x00}, {0x40,0x80,0x84,0x7D,0x00}, /* h i j */
  {0x00,0x7F,0x10,0x28,0x44}, {0x00,0x41,0x7F,0x40,0x00}, {0x7C,0x04,0x18,0x04,0x78}, /* k l m */
  {0x7C,0x08,0x04,0x04,0x78}, {0x38,0x44,0x44,0x44,0x38}, {0xFC,0x24,0x24,0x24,0x18}, /* n o p */
  {0x18,0x24,0x24,0x18,0xFC}, {0x7C,0x08,0x04,0x04,0x08}, {0x48,0x54,0x54,0x54,0x20}, /* q r s */
  {0x04,0x3F,0x44,0x40,0x20}, {0x3C,0x40,0x40,0x20,0x7C}, {0x1C,0x20,0x40,0x20,0x1C}, /* t u v */
  {0x3C,0x40,0x30,0x40,0x3C}, {0x44,0x28,0x10,0x28,0x44}, {0x1C,0xA0,0xA0,0xA0,0x7C}, /* w x y */
  {0x44,0x64,0x54,0x4C,0x44}, {0x00,0x08,0x36,0x41,0x00}, {0x00,0x00,0x7F,0x00,0x00}, /* z { | */
  {0x00,0x41,0x36,0x08,0x00}, {0x08,0x04,0x08,0x10,0x08},                             /* } ~   */
};

/* ==========================================================================
 * Bus access
 * ========================================================================== */
static uint32_t saved_br;

static void bus_begin(void)
{
  if (tft_fast)
  {
    saved_br = hspi1.Instance->CR1 & SPI_CR1_BR;
    __HAL_SPI_DISABLE(&hspi1);
    MODIFY_REG(hspi1.Instance->CR1, SPI_CR1_BR, TFT_SPI_PRESCALER);
  }
  HAL_GPIO_WritePin(TFT_CS_GPIO_Port, TFT_CS_Pin, GPIO_PIN_RESET);
}

static void bus_end(void)
{
  HAL_GPIO_WritePin(TFT_CS_GPIO_Port, TFT_CS_Pin, GPIO_PIN_SET);
  if (tft_fast)
  {
    __HAL_SPI_DISABLE(&hspi1);
    MODIFY_REG(hspi1.Instance->CR1, SPI_CR1_BR, saved_br);
  }
}

static inline void dc_command(void) { HAL_GPIO_WritePin(TFT_DC_GPIO_Port, TFT_DC_Pin, GPIO_PIN_RESET); }
static inline void dc_data(void)    { HAL_GPIO_WritePin(TFT_DC_GPIO_Port, TFT_DC_Pin, GPIO_PIN_SET); }

static uint32_t tft_spi_errors;
static uint32_t tft_last_status;

static void spi_send(const uint8_t *buf, uint16_t len)
{
  const HAL_StatusTypeDef st = HAL_SPI_Transmit(&hspi1, (uint8_t *)buf, len, TFT_SPI_TIMEOUT_MS);
  if (st != HAL_OK)
  {
    tft_spi_errors++;
    tft_last_status = (uint32_t)st;
  }
}

uint32_t TFT_SpiErrors(void)     { return tft_spi_errors; }
uint32_t TFT_LastSpiStatus(void) { return tft_last_status; }

static void write_command(uint8_t cmd, const uint8_t *data, uint8_t len)
{
  bus_begin();
  dc_command();
  spi_send(&cmd, 1);
  if (len > 0U)
  {
    dc_data();
    spi_send(data, len);
  }
  bus_end();
}

/* Sets the drawing window and leaves the bus open for pixel data.
 * Caller must send exactly w*h pixels, then call bus_end(). */
static void open_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
  const uint8_t col[4] = { (uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)x1 };
  const uint8_t row[4] = { (uint8_t)(y0 >> 8), (uint8_t)y0, (uint8_t)(y1 >> 8), (uint8_t)y1 };
  const uint8_t cmd_col = 0x2A, cmd_row = 0x2B, cmd_mem = 0x2C;

  bus_begin();
  dc_command(); spi_send(&cmd_col, 1);
  dc_data();    spi_send(col, 4);
  dc_command(); spi_send(&cmd_row, 1);
  dc_data();    spi_send(row, 4);
  dc_command(); spi_send(&cmd_mem, 1);
  dc_data();
}

static inline uint8_t *put_pixel(uint8_t *p, uint16_t c)
{
  if (tft_bpp == 3U)
  {
    *p++ = (uint8_t)((c >> 8) & 0xF8U);
    *p++ = (uint8_t)((c >> 3) & 0xFCU);
    *p++ = (uint8_t)((c << 3) & 0xF8U);
  }
  else
  {
    *p++ = (uint8_t)(c >> 8);
    *p++ = (uint8_t)c;
  }
  return p;
}

/* Makes CS, DC and RST push-pull outputs even if CubeMX did not, so the
 * display can never be left with floating control lines. CS starts high. */
static void tft_gpio_init(void)
{
  GPIO_InitTypeDef g = {0};

  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOC_CLK_ENABLE();

  HAL_GPIO_WritePin(TFT_CS_GPIO_Port,  TFT_CS_Pin,  GPIO_PIN_SET);
  HAL_GPIO_WritePin(TFT_DC_GPIO_Port,  TFT_DC_Pin,  GPIO_PIN_SET);
  HAL_GPIO_WritePin(TFT_RST_GPIO_Port, TFT_RST_Pin, GPIO_PIN_SET);

  g.Mode  = GPIO_MODE_OUTPUT_PP;
  g.Pull  = GPIO_NOPULL;
  g.Speed = GPIO_SPEED_FREQ_HIGH;

  g.Pin = TFT_CS_Pin;  HAL_GPIO_Init(TFT_CS_GPIO_Port,  &g);
  g.Pin = TFT_DC_Pin;  HAL_GPIO_Init(TFT_DC_GPIO_Port,  &g);
  g.Pin = TFT_RST_Pin; HAL_GPIO_Init(TFT_RST_GPIO_Port, &g);
}

const char *TFT_ControllerName(uint8_t ctrl)
{
  switch (ctrl)
  {
    case TFT_ST7796S: return "ST7796S";
    case TFT_ILI9488: return "ILI9488";
    case TFT_ILI9486: return "ILI9486";
    default:          return "unknown";
  }
}

/* ==========================================================================
 * Public API
 * ========================================================================== */
void TFT_Init(void)
{
  TFT_InitController(TFT_CONTROLLER, TFT_SPI_FAST);
}

void TFT_InitController(uint8_t ctrl, uint8_t fast_spi)
{
  const TFT_InitCmd *seq;
  uint32_t           len;

  switch (ctrl)
  {
    case TFT_ILI9488: seq = seq_ili9488; len = SEQ_LEN(seq_ili9488); tft_bpp = 3; break;
    case TFT_ILI9486: seq = seq_ili9486; len = SEQ_LEN(seq_ili9486); tft_bpp = 2; break;
    default:          ctrl = TFT_ST7796S;
                      seq = seq_st7796s; len = SEQ_LEN(seq_st7796s); tft_bpp = 2; break;
  }
  tft_ctrl = ctrl;
  tft_fast = fast_spi ? 1U : 0U;

  tft_gpio_init();

  /* Hardware reset */
  HAL_GPIO_WritePin(TFT_RST_GPIO_Port, TFT_RST_Pin, GPIO_PIN_SET);
  HAL_Delay(5);
  HAL_GPIO_WritePin(TFT_RST_GPIO_Port, TFT_RST_Pin, GPIO_PIN_RESET);
  HAL_Delay(20);
  HAL_GPIO_WritePin(TFT_RST_GPIO_Port, TFT_RST_Pin, GPIO_PIN_SET);
  HAL_Delay(150);

  for (uint32_t i = 0; i < len; i++)
  {
    write_command(seq[i].cmd, seq[i].data, seq[i].len);
    if (seq[i].delay_ms) HAL_Delay(seq[i].delay_ms);
  }

  /* Orientation */
  static const uint8_t rot_bits[4] =
  {
    MADCTL_MX,                          /* 0: portrait            */
    MADCTL_MV,                          /* 1: landscape           */
    MADCTL_MY,                          /* 2: portrait, flipped   */
    MADCTL_MX | MADCTL_MY | MADCTL_MV,  /* 3: landscape, flipped  */
  };
  uint8_t madctl = rot_bits[TFT_ROTATION & 3U];
#if TFT_BGR
  madctl |= MADCTL_BGR;
#endif
  write_command(0x36, &madctl, 1);

  if (TFT_ROTATION & 1U) { tft_w = 480; tft_h = 320; }
  else                   { tft_w = 320; tft_h = 480; }

#if TFT_INVERT
  write_command(0x21, NULL, 0);    /* inversion on  */
#else
  write_command(0x20, NULL, 0);    /* inversion off */
#endif

  write_command(0x29, NULL, 0);    /* display on */
  HAL_Delay(25);

  TFT_FillScreen(TFT_BLACK);
}

uint8_t  TFT_Controller(void) { return tft_ctrl; }
uint16_t TFT_Width(void)  { return tft_w; }
uint16_t TFT_Height(void) { return tft_h; }

void TFT_FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
  /* Clip to the screen */
  if (x < 0) { w = (int16_t)(w + x); x = 0; }
  if (y < 0) { h = (int16_t)(h + y); y = 0; }
  if ((x + w) > (int16_t)tft_w) w = (int16_t)((int16_t)tft_w - x);
  if ((y + h) > (int16_t)tft_h) h = (int16_t)((int16_t)tft_h - y);
  if ((w <= 0) || (h <= 0)) return;

  static uint8_t line[128U * MAX_BYTES_PER_PIXEL];
  uint8_t *p = line;
  for (uint32_t i = 0; i < 128U; i++) p = put_pixel(p, color);

  uint32_t remaining = (uint32_t)w * (uint32_t)h;
  open_window((uint16_t)x, (uint16_t)y, (uint16_t)(x + w - 1), (uint16_t)(y + h - 1));
  while (remaining > 0U)
  {
    const uint32_t n = (remaining > 128U) ? 128U : remaining;
    spi_send(line, (uint16_t)(n * tft_bpp));
    remaining -= n;
  }
  bus_end();
}

void TFT_FillScreen(uint16_t color)
{
  TFT_FillRect(0, 0, (int16_t)tft_w, (int16_t)tft_h, color);
}

void TFT_DrawHLine(int16_t x, int16_t y, int16_t w, uint16_t color) { TFT_FillRect(x, y, w, 1, color); }
void TFT_DrawVLine(int16_t x, int16_t y, int16_t h, uint16_t color) { TFT_FillRect(x, y, 1, h, color); }

void TFT_DrawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
  TFT_DrawHLine(x, y, w, color);
  TFT_DrawHLine(x, (int16_t)(y + h - 1), w, color);
  TFT_DrawVLine(x, y, h, color);
  TFT_DrawVLine((int16_t)(x + w - 1), y, h, color);
}

/* Renders one character cell (6s x 8s) into a buffer and sends it in one go. */
void TFT_DrawChar(int16_t x, int16_t y, char c, uint16_t fg, uint16_t bg, uint8_t scale)
{
  if (scale < 1U) scale = 1U;
  if (scale > 4U) scale = 4U;

  const int16_t cw = (int16_t)TFT_CHAR_W(scale);
  const int16_t ch = (int16_t)TFT_CHAR_H(scale);
  if ((x < 0) || (y < 0) || ((x + cw) > (int16_t)tft_w) || ((y + ch) > (int16_t)tft_h)) return;

  if ((c < 0x20) || (c > 0x7E)) c = '?';
  const uint8_t *glyph = font5x7[(uint8_t)c - 0x20U];

  static uint8_t buf[24U * 32U * MAX_BYTES_PER_PIXEL];   /* largest cell: scale 4 */
  uint8_t *p = buf;

  for (int16_t row = 0; row < ch; row++)
  {
    const uint8_t font_row = (uint8_t)(row / scale);
    for (int16_t col = 0; col < cw; col++)
    {
      const uint8_t font_col = (uint8_t)(col / scale);
      uint8_t on = 0;
      if (font_col < 5U)
      {
        on = (uint8_t)((glyph[font_col] >> font_row) & 1U);
      }
      p = put_pixel(p, on ? fg : bg);
    }
  }

  open_window((uint16_t)x, (uint16_t)y, (uint16_t)(x + cw - 1), (uint16_t)(y + ch - 1));
  spi_send(buf, (uint16_t)(p - buf));
  bus_end();
}

void TFT_DrawString(int16_t x, int16_t y, const char *s, uint16_t fg, uint16_t bg, uint8_t scale)
{
  const int16_t cw = (int16_t)TFT_CHAR_W(scale < 1U ? 1U : (scale > 4U ? 4U : scale));
  while (*s != '\0')
  {
    if ((x + cw) > (int16_t)tft_w) break;
    TFT_DrawChar(x, y, *s++, fg, bg, scale);
    x = (int16_t)(x + cw);
  }
}

void TFT_Printf(int16_t x, int16_t y, uint16_t fg, uint16_t bg, uint8_t scale, const char *fmt, ...)
{
  char text[81];
  va_list args;
  va_start(args, fmt);
  vsnprintf(text, sizeof(text), fmt, args);
  va_end(args);
  TFT_DrawString(x, y, text, fg, bg, scale);
}
