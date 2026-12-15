// Hardware test. Flash this first:  pio run -e bringup -t upload && pio device monitor
//
// You should see, top to bottom:
//   - bars in this order: RED, GREEN, BLUE, WHITE  (else flip SWAP_RED_BLUE in board.cpp)
//   - the light fading up and down when the knob is pressed
//   - a white dot where you tap                    (else adjust TOUCH_Y_OFFSET)
//   - a square that moves one step per knob click, clockwise = right
#include "../board/board.h"
#include <Arduino.h>

static uint16_t line[480];

static void box(int x, int y, int w, int h, uint16_t color) {
  for (int row = 0; row < h; row++) {
    for (int i = 0; i < w; i++) line[i] = color;   // refilled because board_draw may swap colours
    board_draw(x, y + row, w, 1, line);
  }
}

static int square = 240;

static void draw_square(uint16_t color) { box(square - 10, 400, 20, 20, color); }

void setup() {
  Serial.begin(115200);
  board_begin();
  const uint16_t bars[] = {0xF800, 0x07E0, 0x001F, 0xFFFF};
  for (int i = 0; i < 4; i++) box(0, 60 + i * 70, 480, 70, bars[i]);
  draw_square(0xFFFF);
  board_backlight(80);
}

void loop() {
  static uint32_t lastReport;
  BoardEvent e;
  while (board_event(e)) {
    switch (e.kind) {
      case Input::Press:
        if (e.x > 0) break;                  // only a quick press fades
        Serial.println("knob press: fading");
        for (int p = 80; p >= 0; p--) { board_backlight(p); delay(15); }
        for (int p = 0; p <= 80; p++) { board_backlight(p); delay(15); }
        break;
      case Input::Count: Serial.printf("knob held %d s\n", e.x); break;
      case Input::Turn:
        Serial.printf("knob turn %+d\n", e.x);
        draw_square(0);
        square = constrain(square + e.x * 10, 100, 380);
        draw_square(0xFFFF);
        break;
      case Input::Tap:
        Serial.printf("tap x=%d y=%d\n", e.x, e.y);
        box(constrain(e.x - 4, 0, 472), constrain(e.y - 4, 0, 472), 8, 8, 0x0000);
        box(constrain(e.x - 2, 0, 476), constrain(e.y - 2, 0, 476), 4, 4, 0xFFFF);
        break;
    }
  }
  if (millis() - lastReport > 5000) {
    lastReport = millis();
    Serial.printf("touch %s, PSRAM %u, flash %u\n", board_touch_found() ? "CST826 found" : "NOT FOUND",
                  (unsigned)ESP.getPsramSize(), (unsigned)ESP.getFlashChipSize());
  }
  delay(5);
}
