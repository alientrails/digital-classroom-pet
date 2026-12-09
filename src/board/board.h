// Everything specific to the Elecrow CrowPanel 2.1" Rotary (ESP32-S3).
// Pins and start-up order come from Elecrow's Board21.h.
#pragma once
#include "../app/app.h"   // for the Input names
#include <stdint.h>

struct BoardEvent { Input kind; int x, y; };   // Turn: x = +1 or -1. Tap: x,y on screen

void board_begin();                            // screen (dark), touch and knob
void board_backlight(int percent);
void board_draw(int x, int y, int w, int h, uint16_t *pixels);
bool board_event(BoardEvent &e);               // next thing the person did, if any
bool board_touch_found();                      // did the CST826 touch chip answer?
