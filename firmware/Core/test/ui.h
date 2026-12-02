/**
 * @file    ui.h
 * @brief   Screens drawn on the 3.5" TFT (landscape 480 x 320).
 *
 *   +------------------------------------------------+
 *   | 433 MHz RF ANALYZER                  RADIO OK  |  header
 *   | Freq 433.920 MHz          Alert ON             |  info line
 *   |------------------------------------------------|
 *   |                                                |
 *   |   body: menu / live RSSI / scan / set freq     |
 *   |                                                |
 *   |------------------------------------------------|
 *   | Knob: choose   Button: select                  |  footer / messages
 *   +------------------------------------------------+
 */
#ifndef UI_H
#define UI_H

#include <stdint.h>

void UI_Init(void);

void UI_Header(int radio_ok, uint32_t freq_hz, int alert_on);
void UI_Footer(const char *hint);
void UI_Message(const char *msg, uint16_t color);   /* shown in the footer */

void UI_Menu(const char *const *labels, int32_t n, int32_t sel,
             int32_t alert_item, int alert_on);
void UI_MenuMove(const char *const *labels, int32_t old_sel, int32_t new_sel,
                 int32_t alert_item, int alert_on);

void UI_LiveBegin(uint32_t freq_hz);
void UI_LiveUpdate(int16_t dbm_x10, int active);

void UI_ScanBegin(uint32_t start_hz, uint32_t stop_hz, int32_t n);
void UI_ScanBar(int32_t i, int16_t dbm_x10);
void UI_ScanDone(int32_t peak_i, uint32_t peak_hz, int16_t peak_dbm_x10);

void UI_SetFreqBegin(uint32_t min_hz, uint32_t max_hz);
void UI_SetFreqUpdate(uint32_t hz);

#endif /* UI_H */
