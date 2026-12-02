/**
 * @file    ui.c
 * @brief   TFT screens for the RF analyzer (landscape 480 x 320).
 *          Only the parts that change are redrawn, to keep the shared SPI
 *          bus free for the CC1101 most of the time.
 */
#include "ui.h"
#include "tft.h"
#include <stdio.h>
#include <stdlib.h>

/* ---- Layout -------------------------------------------------------------- */
#define SCR_W          480
#define HEADER_H       36
#define INFO_Y         42
#define DIVIDER_Y      68
#define BODY_Y         72
#define BODY_H         214
#define FOOTER_Y       290
#define FOOTER_H       30

#define MENU_ROW_Y0    76
#define MENU_ROW_H     42

#define BAR_X          20
#define BAR_W          440
#define DBM_MIN_X10    (-1100)     /* bar empty  at -110 dBm */
#define DBM_MAX_X10    (-300)      /* bar full   at  -30 dBm */
#define DBM_ACTIVE_X10 (-800)      /* bar turns orange above -80 dBm */

#define COL_BG         TFT_BLACK
#define COL_TEXT       TFT_WHITE
#define COL_DIM        TFT_GREY
#define COL_HEADER     TFT_NAVY
#define COL_FOOTER     TFT_DARKGREY
#define COL_SEL_BG     TFT_YELLOW
#define COL_SEL_TEXT   TFT_BLACK
#define COL_BAR        TFT_GREEN
#define COL_BAR_HOT    TFT_ORANGE

/* ---- Helpers ------------------------------------------------------------- */
static void fmt_mhz(char *out, size_t n, uint32_t hz)
{
  snprintf(out, n, "%lu.%03lu MHz", (unsigned long)(hz / 1000000UL),
           (unsigned long)((hz / 1000UL) % 1000UL));
}

static void fmt_dbm(char *out, size_t n, int16_t dbm_x10)
{
  const int v = abs(dbm_x10);
  snprintf(out, n, "%s%d.%d dBm", (dbm_x10 < 0) ? "-" : "", v / 10, v % 10);
}

/* Maps dBm (x10) to 0..span pixels. */
static int32_t dbm_to_px(int16_t dbm_x10, int32_t span)
{
  int32_t v = dbm_x10;
  if (v < DBM_MIN_X10) v = DBM_MIN_X10;
  if (v > DBM_MAX_X10) v = DBM_MAX_X10;
  return ((v - DBM_MIN_X10) * span) / (DBM_MAX_X10 - DBM_MIN_X10);
}

static void clear_body(void)
{
  TFT_FillRect(0, BODY_Y, SCR_W, BODY_H, COL_BG);
}

/* ---- Frame --------------------------------------------------------------- */
void UI_Init(void)
{
  TFT_Init();
  TFT_FillRect(0, 0, SCR_W, HEADER_H, COL_HEADER);
  TFT_DrawString(8, 10, "433 MHz RF ANALYZER", COL_TEXT, COL_HEADER, 2);
  TFT_DrawHLine(0, DIVIDER_Y, SCR_W, COL_DIM);
  TFT_DrawString(20, 150, "Starting...", COL_TEXT, COL_BG, 3);
  UI_Footer("Checking radio");
}

void UI_Header(int radio_ok, uint32_t freq_hz, int alert_on)
{
  /* Status on the right of the header */
  TFT_FillRect(360, 0, SCR_W - 360, HEADER_H, COL_HEADER);
  if (radio_ok) TFT_DrawString(376, 10, "RADIO OK", TFT_GREEN, COL_HEADER, 2);
  else          TFT_DrawString(376, 10, "NO RADIO", TFT_RED,   COL_HEADER, 2);

  /* Info line */
  char mhz[16];
  fmt_mhz(mhz, sizeof(mhz), freq_hz);
  TFT_FillRect(0, INFO_Y - 2, SCR_W, 24, COL_BG);
  TFT_Printf(8, INFO_Y, COL_TEXT, COL_BG, 2, "Freq %s", mhz);
  TFT_Printf(300, INFO_Y, alert_on ? TFT_GREEN : COL_DIM, COL_BG, 2,
             "Alert %s", alert_on ? "ON" : "OFF");
}

void UI_Footer(const char *hint)
{
  TFT_FillRect(0, FOOTER_Y, SCR_W, FOOTER_H, COL_FOOTER);
  TFT_DrawString(8, FOOTER_Y + 7, hint, COL_TEXT, COL_FOOTER, 2);
}

void UI_Message(const char *msg, uint16_t color)
{
  TFT_FillRect(0, FOOTER_Y, SCR_W, FOOTER_H, COL_FOOTER);
  TFT_DrawString(8, FOOTER_Y + 7, msg, color, COL_FOOTER, 2);
}

/* ---- Menu ---------------------------------------------------------------- */
static void draw_menu_row(const char *const *labels, int32_t i, int selected,
                          int32_t alert_item, int alert_on)
{
  const int16_t  y  = (int16_t)(MENU_ROW_Y0 + i * MENU_ROW_H);
  const uint16_t bg = selected ? COL_SEL_BG : COL_BG;
  const uint16_t fg = selected ? COL_SEL_TEXT : COL_TEXT;

  TFT_FillRect(8, y, SCR_W - 16, MENU_ROW_H - 4, bg);
  if (i == alert_item)
    TFT_Printf(20, (int16_t)(y + 7), fg, bg, 3, "%s: %s", labels[i], alert_on ? "ON" : "OFF");
  else
    TFT_DrawString(20, (int16_t)(y + 7), labels[i], fg, bg, 3);
}

void UI_Menu(const char *const *labels, int32_t n, int32_t sel,
             int32_t alert_item, int alert_on)
{
  clear_body();
  for (int32_t i = 0; i < n; i++)
  {
    draw_menu_row(labels, i, i == sel, alert_item, alert_on);
  }
  UI_Footer("Knob: choose    Button: select");
}

void UI_MenuMove(const char *const *labels, int32_t old_sel, int32_t new_sel,
                 int32_t alert_item, int alert_on)
{
  if (old_sel != new_sel) draw_menu_row(labels, old_sel, 0, alert_item, alert_on);
  draw_menu_row(labels, new_sel, 1, alert_item, alert_on);
}

/* ---- Live RSSI ----------------------------------------------------------- */
#define LIVE_VALUE_Y   112
#define LIVE_BAR_Y     170
#define LIVE_BAR_H     40
#define LIVE_FLAG_Y    238

static int32_t  live_bar_px;
static uint16_t live_bar_col;
static int      live_flag_shown;

void UI_LiveBegin(uint32_t freq_hz)
{
  char mhz[16];
  fmt_mhz(mhz, sizeof(mhz), freq_hz);

  clear_body();
  TFT_Printf(8, 78, COL_DIM, COL_BG, 2, "LIVE RSSI at %s", mhz);
  TFT_DrawRect(BAR_X - 2, LIVE_BAR_Y - 2, BAR_W + 4, LIVE_BAR_H + 4, COL_TEXT);
  TFT_DrawString(BAR_X, LIVE_BAR_Y + LIVE_BAR_H + 6, "-110", COL_DIM, COL_BG, 1);
  TFT_DrawString(BAR_X + BAR_W - 18, LIVE_BAR_Y + LIVE_BAR_H + 6, "-30", COL_DIM, COL_BG, 1);

  live_bar_px     = 0;
  live_bar_col    = COL_BAR;
  live_flag_shown = 0;
  UI_Footer("Button: back to menu");
}

void UI_LiveUpdate(int16_t dbm_x10, int active)
{
  /* Value, padded so a shorter number erases the previous one */
  char txt[16], line[16];
  fmt_dbm(txt, sizeof(txt), dbm_x10);
  snprintf(line, sizeof(line), "%-11s", txt);
  TFT_DrawString(40, LIVE_VALUE_Y, line, COL_TEXT, COL_BG, 4);

  /* Bar: only redraw the part that changed */
  const int32_t  px  = dbm_to_px(dbm_x10, BAR_W);
  const uint16_t col = (dbm_x10 >= DBM_ACTIVE_X10) ? COL_BAR_HOT : COL_BAR;

  if (col != live_bar_col)
  {
    TFT_FillRect(BAR_X, LIVE_BAR_Y, (int16_t)px, LIVE_BAR_H, col);
    TFT_FillRect((int16_t)(BAR_X + px), LIVE_BAR_Y, (int16_t)(BAR_W - px), LIVE_BAR_H, COL_BG);
  }
  else if (px > live_bar_px)
  {
    TFT_FillRect((int16_t)(BAR_X + live_bar_px), LIVE_BAR_Y, (int16_t)(px - live_bar_px), LIVE_BAR_H, col);
  }
  else if (px < live_bar_px)
  {
    TFT_FillRect((int16_t)(BAR_X + px), LIVE_BAR_Y, (int16_t)(live_bar_px - px), LIVE_BAR_H, COL_BG);
  }
  live_bar_px  = px;
  live_bar_col = col;

  /* Detection flag */
  if (active && !live_flag_shown)
  {
    TFT_DrawString(BAR_X, LIVE_FLAG_Y, "SIGNAL DETECTED", TFT_RED, COL_BG, 3);
    live_flag_shown = 1;
  }
  else if (!active && live_flag_shown)
  {
    TFT_FillRect(BAR_X, LIVE_FLAG_Y, BAR_W, 24, COL_BG);
    live_flag_shown = 0;
  }
}

/* ---- Band scan ----------------------------------------------------------- */
#define SCAN_TOP       104
#define SCAN_BASE      270          /* bars grow up from here */
#define SCAN_SPAN      (SCAN_BASE - SCAN_TOP)

static int32_t scan_n = 1;

static void scan_slot(int32_t i, int16_t *x, int16_t *w)
{
  const int32_t slot = BAR_W / scan_n;
  *x = (int16_t)(BAR_X + i * slot + 1);
  *w = (int16_t)((slot > 4) ? slot - 3 : slot);
}

void UI_ScanBegin(uint32_t start_hz, uint32_t stop_hz, int32_t n)
{
  char a[16], b[16];
  fmt_mhz(a, sizeof(a), start_hz);
  fmt_mhz(b, sizeof(b), stop_hz);
  scan_n = (n > 0) ? n : 1;

  clear_body();
  TFT_DrawString(8, 78, "BAND SCAN ...", COL_DIM, COL_BG, 2);
  TFT_DrawHLine(BAR_X, SCAN_BASE + 1, BAR_W, COL_DIM);
  TFT_DrawString(BAR_X, SCAN_BASE + 5, a, COL_DIM, COL_BG, 1);
  TFT_DrawString((int16_t)(BAR_X + BAR_W - 66), SCAN_BASE + 5, b, COL_DIM, COL_BG, 1);
  UI_Footer("Scanning...");
}

void UI_ScanBar(int32_t i, int16_t dbm_x10)
{
  int16_t x, w;
  scan_slot(i, &x, &w);
  const int32_t  h   = dbm_to_px(dbm_x10, SCAN_SPAN);
  const uint16_t col = (dbm_x10 >= DBM_ACTIVE_X10) ? COL_BAR_HOT : COL_BAR;

  TFT_FillRect(x, SCAN_TOP, w, (int16_t)(SCAN_SPAN - h), COL_BG);
  TFT_FillRect(x, (int16_t)(SCAN_BASE - h), w, (int16_t)h, col);
}

void UI_ScanDone(int32_t peak_i, uint32_t peak_hz, int16_t peak_dbm_x10)
{
  char mhz[16], dbm[16];
  fmt_mhz(mhz, sizeof(mhz), peak_hz);
  fmt_dbm(dbm, sizeof(dbm), peak_dbm_x10);

  /* Highlight the strongest bar */
  int16_t x, w;
  scan_slot(peak_i, &x, &w);
  const int32_t h = dbm_to_px(peak_dbm_x10, SCAN_SPAN);
  TFT_FillRect(x, (int16_t)(SCAN_BASE - h), w, (int16_t)h, TFT_YELLOW);

  TFT_FillRect(0, 76, SCR_W, 20, COL_BG);
  TFT_Printf(8, 78, TFT_YELLOW, COL_BG, 2, "Peak %s  %s", mhz, dbm);
  UI_Footer("Button: back to menu");
}

/* ---- Set frequency ------------------------------------------------------- */
#define SF_VALUE_Y     130
#define SF_SLIDER_Y    210
#define SF_SLIDER_H    16

static uint32_t sf_min, sf_max;
static int32_t  sf_marker_x = -1;

void UI_SetFreqBegin(uint32_t min_hz, uint32_t max_hz)
{
  char a[16], b[16];
  fmt_mhz(a, sizeof(a), min_hz);
  fmt_mhz(b, sizeof(b), max_hz);
  sf_min = min_hz;
  sf_max = (max_hz > min_hz) ? max_hz : min_hz + 1U;
  sf_marker_x = -1;

  clear_body();
  TFT_DrawString(8, 78, "SET FREQUENCY", COL_DIM, COL_BG, 2);
  TFT_DrawRect(BAR_X - 2, SF_SLIDER_Y - 2, BAR_W + 4, SF_SLIDER_H + 4, COL_DIM);
  TFT_DrawString(BAR_X, SF_SLIDER_Y + SF_SLIDER_H + 6, a, COL_DIM, COL_BG, 1);
  TFT_DrawString((int16_t)(BAR_X + BAR_W - 66), SF_SLIDER_Y + SF_SLIDER_H + 6, b, COL_DIM, COL_BG, 1);
  UI_Footer("Button: apply   Hold: cancel");
}

void UI_SetFreqUpdate(uint32_t hz)
{
  char mhz[16];
  fmt_mhz(mhz, sizeof(mhz), hz);
  TFT_DrawString(108, SF_VALUE_Y, mhz, TFT_CYAN, COL_BG, 4);

  /* Slider marker */
  const int32_t x = BAR_X + (int32_t)(((uint64_t)(hz - sf_min) * (BAR_W - 8)) / (sf_max - sf_min));
  if (sf_marker_x >= 0)
    TFT_FillRect((int16_t)sf_marker_x, SF_SLIDER_Y, 8, SF_SLIDER_H, COL_BG);
  TFT_FillRect((int16_t)x, SF_SLIDER_Y, 8, SF_SLIDER_H, TFT_CYAN);
  sf_marker_x = x;
}
