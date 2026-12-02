/**
 * @file    tft.h
 * @brief   3.5" 320x480 SPI TFT driver (write-only, shared SPI1 bus).
 *
 *          Supported controllers (set TFT_CONTROLLER):
 *            TFT_ST7796S  - default; usual chip on modules with pins
 *                           GND VCC SCL SDA RST DC CS BL
 *            TFT_ILI9488  - e.g. "MSP3520"; uses 18-bit colour over SPI
 *            TFT_ILI9486
 *
 *          Pins (board_pins.h): CS = PB7, DC = PA8, RST = PA9,
 *          SCK = PA5, MOSI = PA7. The TFT's MISO (SDO / SDA-O) stays
 *          unconnected, so the driver never reads from the display.
 *
 *          If the picture is wrong, change only these settings:
 *            stays white / garbage  -> set TFT_PROBE 1 to find the right
 *                                      controller, or try another TFT_CONTROLLER
 *            colours inverted       -> TFT_INVERT 1 (or 0)
 *            red and blue swapped   -> TFT_BGR 0 (or 1)
 *            mirrored / upside down -> TFT_ROTATION 0..3
 */
#ifndef TFT_H
#define TFT_H

#include <stdint.h>

#define TFT_ST7796S   1
#define TFT_ILI9488   2
#define TFT_ILI9486   3

#ifndef TFT_CONTROLLER
#define TFT_CONTROLLER  TFT_ST7796S
#endif

#ifndef TFT_PROBE         /* 1 = at start-up, try every controller and SPI speed,
                             each with its own screen colour (see app.c) */
#define TFT_PROBE       0
#endif

#ifndef TFT_SPI_FAST      /* 1 = 8 MHz SPI for the TFT, 0 = CubeMX speed (4 MHz) */
#define TFT_SPI_FAST    1
#endif

#ifndef TFT_ROTATION      /* 1 = landscape 480x320 (default), 3 = landscape flipped,
                             0 = portrait 320x480, 2 = portrait flipped */
#define TFT_ROTATION    1
#endif

#ifndef TFT_INVERT        /* 1 for IPS panels that show inverted colours */
#define TFT_INVERT      0
#endif

#ifndef TFT_BGR           /* most of these panels are BGR */
#define TFT_BGR         1
#endif

/* RGB565 colours */
#define TFT_BLACK     0x0000U
#define TFT_WHITE     0xFFFFU
#define TFT_RED       0xF800U
#define TFT_GREEN     0x07E0U
#define TFT_BLUE      0x001FU
#define TFT_YELLOW    0xFFE0U
#define TFT_CYAN      0x07FFU
#define TFT_ORANGE    0xFD20U
#define TFT_GREY      0x8410U
#define TFT_DARKGREY  0x4208U
#define TFT_NAVY      0x000FU
#define TFT_DARKGREEN 0x03E0U

#define TFT_RGB(r, g, b) \
  ((uint16_t)((((r) & 0xF8U) << 8) | (((g) & 0xFCU) << 3) | ((b) >> 3)))

/* Font: 5x7 glyphs in a 6x8 cell, scaled 1..4 (cell = 6s x 8s pixels). */
#define TFT_CHAR_W(scale)  (6U * (scale))
#define TFT_CHAR_H(scale)  (8U * (scale))

void        TFT_Init(void);                                  /* uses TFT_CONTROLLER */
void        TFT_InitController(uint8_t ctrl, uint8_t fast_spi);
uint8_t     TFT_Controller(void);
const char *TFT_ControllerName(uint8_t ctrl);
uint32_t    TFT_SpiErrors(void);       /* failed SPI transfers since start-up */
uint32_t    TFT_LastSpiStatus(void);   /* 1 = HAL_ERROR, 2 = HAL_BUSY, 3 = HAL_TIMEOUT */
uint16_t TFT_Width(void);
uint16_t TFT_Height(void);

void TFT_FillScreen(uint16_t color);
void TFT_FillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);
void TFT_DrawHLine(int16_t x, int16_t y, int16_t w, uint16_t color);
void TFT_DrawVLine(int16_t x, int16_t y, int16_t h, uint16_t color);
void TFT_DrawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color);

void TFT_DrawChar(int16_t x, int16_t y, char c, uint16_t fg, uint16_t bg, uint8_t scale);
void TFT_DrawString(int16_t x, int16_t y, const char *s, uint16_t fg, uint16_t bg, uint8_t scale);
void TFT_Printf(int16_t x, int16_t y, uint16_t fg, uint16_t bg, uint8_t scale,
                const char *fmt, ...) __attribute__((format(printf, 6, 7)));

#endif /* TFT_H */
