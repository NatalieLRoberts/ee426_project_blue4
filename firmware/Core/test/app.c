/**
 * @file    app.c
 * @brief   Application: menu driven by a potentiometer + select button, buzzer feedback,
 *          CC1101 live RSSI / band scan / frequency selection.
 *
 *          Output: the 3.5" TFT (ui.c) and, for debugging, the ST-LINK
 *          virtual COM port (USART2, 115200).
 *
 *          Controls:  potentiometer = choose menu item / frequency
 *                     short press (B1 or PC2 button) = select / confirm
 *                     long press (0.6 s)             = back / cancel
 *          Buzzer:    1 short beep = success, 2 short beeps = error,
 *                     1 long beep = signal detected (Live RSSI, can be
 *                     switched off in the menu)
 *
 *          Shared SPI1 bus: CC1101, TFT and MicroSD each have their own CS.
 *          Every CS is driven high (deselected) before the bus is used.
 */
#include "app.h"
#include "main.h"
#include "board_pins.h"
#include "cc1101.h"
#include "buzzer.h"
#include "input.h"
#include "ui.h"
#include "tft.h"
#include <stdio.h>
#include <stdlib.h>

extern SPI_HandleTypeDef  hspi1;
extern UART_HandleTypeDef huart2;
extern ADC_HandleTypeDef  hadc1;    /* potentiometer: PC0 = ADC1_IN10 */

/* ---- Radio / UI settings ------------------------------------------------- */
#define CENTER_FREQ_HZ     433920000UL
#define BAND_MIN_HZ        433050000UL   /* ISM band; CC1101 itself covers 387-464 MHz */
#define BAND_MAX_HZ        434790000UL
#define SCAN_STEP_HZ       100000UL
#define EDIT_STEP_HZ       25000UL       /* frequency resolution of the knob */
#define EDIT_STEPS         ((int32_t)((BAND_MAX_HZ - BAND_MIN_HZ) / EDIT_STEP_HZ) + 1)
#define LIVE_PERIOD_MS     100U
#define ACTIVITY_DBM_X10   (-800)        /* -80.0 dBm */
#define ALERT_HOLDOFF_MS   2000U         /* at most one detection alert per 2 s */

/* ---- Menu ---------------------------------------------------------------- */
typedef enum
{
  ITEM_LIVE = 0,
  ITEM_SCAN,
  ITEM_SET_FREQ,
  ITEM_ALERT,
  ITEM_RADIO_INFO,
  ITEM_COUNT
} MenuItem;

static const char *const menu_labels[ITEM_COUNT] =
{
  "Live RSSI",
  "Band scan",
  "Set frequency",
  "Detection alert",
  "Radio info / re-init",
};

typedef enum
{
  ST_MENU = 0,
  ST_LIVE,
  ST_SET_FREQ,
  ST_SCAN_RESULT
} AppState;

static AppState state     = ST_MENU;
static int32_t  menu_sel  = 0;
static PotZone  menu_zone = POTZONE_INIT;
static PotZone  freq_zone = POTZONE_INIT;
static uint32_t cur_freq  = CENTER_FREQ_HZ;
static uint32_t edit_freq = CENTER_FREQ_HZ;
static int      radio_ok  = 0;
static int      alert_on  = 1;

static CC1101_t radio =
{
  .hspi      = &hspi1,
  .cs_port   = RF_CS_GPIO_Port,
  .cs_pin    = RF_CS_Pin,
  .miso_port = SPI1_MISO_GPIO_Port,
  .miso_pin  = SPI1_MISO_Pin,
};

/* All three SPI devices share SCK/MOSI/MISO. A floating CS lets the TFT or
 * SD card answer on MISO and corrupt CC1101 reads, so deselect them all. */
static void spi_bus_deselect_all(void)
{
  HAL_GPIO_WritePin(RF_CS_GPIO_Port,  RF_CS_Pin,  GPIO_PIN_SET);
  HAL_GPIO_WritePin(TFT_CS_GPIO_Port, TFT_CS_Pin, GPIO_PIN_SET);
  HAL_GPIO_WritePin(SD_CS_GPIO_Port,  SD_CS_Pin,  GPIO_PIN_SET);
}

/* ==========================================================================
 * printf -> USART2 (used by _write() in syscalls.c)
 * ========================================================================== */
int __io_putchar(int ch)
{
  uint8_t c = (uint8_t)ch;
  HAL_UART_Transmit(&huart2, &c, 1, HAL_MAX_DELAY);
  return ch;
}

/* ==========================================================================
 * Formatting helpers (no float printf needed with newlib-nano)
 * ========================================================================== */
static const char *status_str(CC1101_Status st)
{
  switch (st)
  {
    case CC1101_OK:            return "OK";
    case CC1101_ERR_SPI:       return "SPI error";
    case CC1101_ERR_TIMEOUT:   return "timeout (MISO never went low)";
    case CC1101_ERR_NOT_FOUND: return "chip not found (bad PARTNUM/VERSION)";
    case CC1101_ERR_VERIFY:    return "register read-back mismatch";
    default:                   return "unknown";
  }
}

static void print_dbm(int16_t dbm_x10)
{
  const int v = abs(dbm_x10);
  printf("%s%3d.%d dBm", (dbm_x10 < 0) ? "-" : " ", v / 10, v % 10);
}

static void print_mhz(uint32_t hz)
{
  printf("%3lu.%03lu MHz", (unsigned long)(hz / 1000000UL),
                           (unsigned long)((hz / 1000UL) % 1000UL));
}

static void print_bar(int16_t dbm_x10)   /* -110 dBm empty .. -30 dBm full */
{
  int n = (dbm_x10 + 1100) / 20;
  if (n < 0)  n = 0;
  if (n > 40) n = 40;
  putchar('|');
  for (int i = 0; i < 40; i++) putchar(i < n ? '#' : ' ');
  putchar('|');
}

/* ==========================================================================
 * UI rendering (replace with TFT drawing in Phase 3)
 * ========================================================================== */
static void ui_show_menu(void)
{
  printf("\r\n===== MENU =====   radio: %s   freq: ", radio_ok ? "OK" : "NOT READY");
  print_mhz(cur_freq);
  printf("\r\n");
  for (int32_t i = 0; i < ITEM_COUNT; i++)
  {
    printf(" %c %s", (i == menu_sel) ? '>' : ' ', menu_labels[i]);
    if (i == ITEM_ALERT) printf(": %s", alert_on ? "ON" : "OFF");
    printf("\r\n");
  }
  printf("[turn knob: move | press: select]\r\n");

  UI_Header(radio_ok, cur_freq, alert_on);
  UI_Menu(menu_labels, ITEM_COUNT, menu_sel, ITEM_ALERT, alert_on);
}

static void ui_show_set_freq(void)
{
  printf("\rSet frequency: ");
  print_mhz(edit_freq);
  printf("   [turn knob: tune | press: apply | hold: cancel]   ");

  UI_SetFreqUpdate(edit_freq);
}

static void ui_radio_not_ready(void)
{
  printf("Radio not ready.\r\n");
  UI_Message("Radio not ready - check wiring", TFT_RED);
  Buzzer_Error();
}

/* ==========================================================================
 * Radio actions
 * ========================================================================== */
static CC1101_Status radio_start(void)
{
  CC1101_Info info = { 0xFF, 0xFF };
  CC1101_Status st = CC1101_Init(&radio, &info);

  printf("PARTNUM: 0x%02X (expect 0x00)  VERSION: 0x%02X (expect 0x14)\r\n",
         info.partnum, info.version);

  if (st == CC1101_OK) st = CC1101_SetFrequency(&radio, cur_freq);
  if (st == CC1101_OK) st = CC1101_EnterRx(&radio);

  radio_ok = (st == CC1101_OK);
  if (radio_ok)
  {
    printf("CC1101 ready, RX at ");
    print_mhz(cur_freq);
    printf("\r\n");
  }
  else
  {
    printf("CC1101 FAILED: %s\r\n", status_str(st));
    UI_Message("Radio FAILED - see serial log", TFT_RED);
    printf("Check: 3V3, GND, RF_CS=PB6, SCK=PA5, MISO=PA6, MOSI=PA7, SPI mode 0,\r\n"
           "       and that TFT_CS (PB7) / SD_CS (PB9) are high.\r\n");
  }
  return st;
}

static CC1101_Status run_sweep(void)
{
  int16_t  peak_dbm = -1500;
  uint32_t peak_hz  = 0;
  CC1101_Status st  = CC1101_OK;

  printf("\r\n--- Band scan ");
  print_mhz(BAND_MIN_HZ);
  printf(" .. ");
  print_mhz(BAND_MAX_HZ);
  printf(" ---\r\n");

  const int32_t n_points = (int32_t)((BAND_MAX_HZ - BAND_MIN_HZ) / SCAN_STEP_HZ) + 1;
  int32_t i = 0, peak_i = 0;
  UI_ScanBegin(BAND_MIN_HZ, BAND_MAX_HZ, n_points);

  for (uint32_t f = BAND_MIN_HZ; f <= BAND_MAX_HZ; f += SCAN_STEP_HZ, i++)
  {
    int16_t dbm;
    st = CC1101_MeasureAt(&radio, f, &dbm);
    if (st != CC1101_OK)
    {
      printf("Measure failed at %lu Hz: %s\r\n", (unsigned long)f, status_str(st));
      UI_Message("Scan failed - radio error", TFT_RED);
      break;
    }
    print_mhz(f);
    printf("  ");
    print_dbm(dbm);
    printf("  ");
    print_bar(dbm);
    printf("\r\n");

    UI_ScanBar(i, dbm);
    if (dbm > peak_dbm) { peak_dbm = dbm; peak_hz = f; peak_i = i; }

    Input_Update();   /* keep the button debouncer running during the scan */
  }

  if (st == CC1101_OK)
  {
    printf("Peak: ");
    print_mhz(peak_hz);
    printf(" at ");
    print_dbm(peak_dbm);
    printf("\r\n");
    UI_ScanDone(peak_i, peak_hz, peak_dbm);
  }

  /* Return to the selected frequency. */
  CC1101_Status st2 = CC1101_SetFrequency(&radio, cur_freq);
  if (st2 == CC1101_OK) st2 = CC1101_EnterRx(&radio);
  return (st != CC1101_OK) ? st : st2;
}

static void report(CC1101_Status st)
{
  if (st == CC1101_OK) Buzzer_Success();
  else                 Buzzer_Error();
}

/* ==========================================================================
 * State handlers
 * ========================================================================== */
static void handle_menu(Input_Button btn)
{
  const int32_t sel = Input_PotZone(&menu_zone, ITEM_COUNT);
  if (sel != menu_sel)
  {
    const int32_t old = menu_sel;
    menu_sel = sel;
    printf("Menu: %s\r\n", menu_labels[menu_sel]);
    UI_MenuMove(menu_labels, old, menu_sel, ITEM_ALERT, alert_on);
  }

  if (btn != BTN_SHORT) return;

  switch ((MenuItem)menu_sel)
  {
    case ITEM_LIVE:
      if (!radio_ok) { ui_radio_not_ready(); break; }
      printf("\r\n--- Live RSSI at ");
      print_mhz(cur_freq);
      printf("  [press or hold: back] ---\r\n");
      UI_LiveBegin(cur_freq);
      state = ST_LIVE;
      break;

    case ITEM_SCAN:
      if (!radio_ok) { ui_radio_not_ready(); break; }
      report(run_sweep());
      state = ST_SCAN_RESULT;   /* keep the graph on screen until a press */
      break;

    case ITEM_SET_FREQ:
      freq_zone.index = -1;   /* start from where the knob is now */
      edit_freq = (uint32_t)(BAND_MIN_HZ + (uint32_t)Input_PotZone(&freq_zone, EDIT_STEPS) * EDIT_STEP_HZ);
      state = ST_SET_FREQ;
      printf("\r\n");
      UI_SetFreqBegin(BAND_MIN_HZ, (uint32_t)(BAND_MIN_HZ + (uint32_t)(EDIT_STEPS - 1) * EDIT_STEP_HZ));
      ui_show_set_freq();
      break;

    case ITEM_ALERT:
      alert_on = !alert_on;
      Buzzer_Success();
      ui_show_menu();
      break;

    case ITEM_RADIO_INFO:
      printf("\r\n");
      UI_Message("Checking radio...", TFT_YELLOW);
      report(radio_start());
      ui_show_menu();
      if (!radio_ok) UI_Message("Radio not found - check wiring", TFT_RED);
      break;

    default:
      break;
  }
}

static void handle_live(Input_Button btn)
{
  static uint32_t last = 0;
  static uint32_t last_alert = 0;
  static int      was_active = 0;
  const uint32_t now = HAL_GetTick();

  if (btn != BTN_NONE)
  {
    was_active = 0;
    state = ST_MENU;
    ui_show_menu();
    return;
  }

  if ((now - last) < LIVE_PERIOD_MS) return;
  last = now;

  int16_t dbm;
  CC1101_Status st = CC1101_ReadRssi(&radio, &dbm);
  if (st != CC1101_OK)
  {
    printf("RSSI read failed: %s\r\n", status_str(st));
    Buzzer_Error();
    radio_ok = 0;
    state = ST_MENU;
    ui_show_menu();
    return;
  }

  const int active = (dbm >= ACTIVITY_DBM_X10);

  /* Long beep when a signal appears (rising edge), rate-limited. */
  if (active && !was_active && alert_on && ((now - last_alert) >= ALERT_HOLDOFF_MS))
  {
    Buzzer_Alert();
    last_alert = now;
  }
  was_active = active;

  print_dbm(dbm);
  printf(" ");
  print_bar(dbm);
  if (active) printf(" ACTIVITY");
  printf("\r\n");

  UI_LiveUpdate(dbm, active);
}

static void handle_scan_result(Input_Button btn)
{
  if (btn != BTN_NONE)
  {
    state = ST_MENU;
    ui_show_menu();
  }
}

static void handle_set_freq(Input_Button btn)
{
  const uint32_t f = (uint32_t)(BAND_MIN_HZ + (uint32_t)Input_PotZone(&freq_zone, EDIT_STEPS) * EDIT_STEP_HZ);
  if (f != edit_freq)
  {
    edit_freq = f;
    ui_show_set_freq();
  }

  if (btn == BTN_LONG)              /* cancel, keep old frequency */
  {
    printf("\r\nCancelled.\r\n");
    state = ST_MENU;
    ui_show_menu();
  }
  else if (btn == BTN_SHORT)            /* apply */
  {
    CC1101_Status st = CC1101_ERR_NOT_FOUND;
    if (radio_ok)
    {
      st = CC1101_SetFrequency(&radio, edit_freq);
      if (st == CC1101_OK) st = CC1101_EnterRx(&radio);
    }
    if (st == CC1101_OK) cur_freq = edit_freq;

    printf("\r\nTune ");
    print_mhz(edit_freq);
    printf(": %s\r\n", radio_ok ? status_str(st) : "radio not ready");
    report(st);
    state = ST_MENU;
    ui_show_menu();
  }
}

/* ==========================================================================
 * Public
 * ========================================================================== */
void App_Init(void)
{
  setvbuf(stdout, NULL, _IONBF, 0);

  spi_bus_deselect_all();
  Buzzer_Init();
  Input_Init(&hadc1);
  menu_sel = Input_PotZone(&menu_zone, ITEM_COUNT);
  UI_Init();                /* TFT start-up, about 0.5 s */

  printf("\r\n=== 433 MHz RF Signal Analyzer ===\r\n");
  printf("SYSCLK: %lu Hz\r\n", (unsigned long)SystemCoreClock);

  report(radio_start());   /* 1 beep = radio OK, 2 beeps = radio error */
  ui_show_menu();
  if (!radio_ok) UI_Message("Radio not found - check wiring", TFT_RED);
}

void App_Loop(void)
{
  Buzzer_Update();
  Input_Update();

  const Input_Button btn = Input_GetButton();

  switch (state)
  {
    case ST_MENU:     handle_menu(btn);            break;
    case ST_LIVE:     handle_live(btn);            break;
    case ST_SET_FREQ: handle_set_freq(btn);        break;
    case ST_SCAN_RESULT: handle_scan_result(btn);  break;
    default:          state = ST_MENU;             break;
  }
}
