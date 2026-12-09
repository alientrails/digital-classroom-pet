#include "board.h"
#include "../app/knob.h"
#include <Adafruit_CST8XX.h>
#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <PCF8574.h>
#include <Wire.h>

// ---- Check these two with the bring-up sketch. Elecrow's own examples disagree on both.
static const bool SWAP_RED_BLUE = false;   // true if the bring-up bars are not red, green, blue
static const int TOUCH_Y_OFFSET = 0;       // Elecrow's factory demo uses -20

static const int I2C_SDA = 38, I2C_SCL = 39, BACKLIGHT = 6, ENC_A = 42, ENC_B = 4;
static const int TOUCH_ADDR = 0x15;

static PCF8574 expander(0x21);             // chip that adds extra pins (P0-P7)
static Adafruit_CST8XX touch;
static bool touchFound;
static QueueHandle_t events;

static Arduino_DataBus *bus = new Arduino_SWSPI(GFX_NOT_DEFINED, 16 /*CS*/, 2 /*SCK*/, 1 /*SDA*/, GFX_NOT_DEFINED);
static Arduino_ESP32RGBPanel *panel = new Arduino_ESP32RGBPanel(
    40 /*DE*/, 7 /*VSYNC*/, 15 /*HSYNC*/, 41 /*PCLK*/,
    46, 3, 8, 18, 17,            // red
    14, 13, 12, 11, 10, 9,       // green
    5, 45, 48, 47, 21,           // blue
    1, 10, 4, 20,                // horizontal timing
    1, 10, 4, 20,                // vertical timing
    0, 12000000, false, 0, 0,
    480 * 20);                   // small fast buffer so the picture does not tear or drift
static Arduino_RGB_Display *gfx = new Arduino_RGB_Display(
    480, 480, panel, 0, true, bus, GFX_NOT_DEFINED,
    st7701_type5_init_operations, sizeof(st7701_type5_init_operations));

// ---------------------------------------------------------------------- knob turning
// The encoder's two signals step through a 4-state pattern; the order gives the
// direction. Done in an interrupt so no step is missed while the screen is drawing.
static volatile int quarterSteps;
static volatile uint8_t encState;

static void IRAM_ATTR on_encoder() {
  static const int8_t MOVE[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};
  uint8_t s = digitalRead(ENC_A) << 1 | digitalRead(ENC_B);
  quarterSteps = quarterSteps + MOVE[encState << 2 | s];
  encState = s;
}

static void send(Input kind, int x = 0, int y = 0) {
  BoardEvent e = {kind, x, y};
  xQueueSend(events, &e, 0);
}

// Watches the knob and touch screen on the second processor core, so a press is
// noticed even while the main core is busy. Only this task uses I2C after start-up.
static void input_task(void *) {
  Knob knob;
  int stepsSent = 0, x = 0, y = 0, startX = 0, startY = 0;
  bool touching = false;
  uint32_t touchedAt = 0;
  for (;;) {
    uint32_t now = millis();

    KnobEvent k = knob.sample(expander.digitalRead(P5, true) == LOW, now);
    if (k == KnobEvent::Press) send(Input::Press);
    if (k == KnobEvent::Hold) send(Input::Hold);

    int steps = quarterSteps / 4;              // four quarter steps per click of the knob
    for (; stepsSent < steps; stepsSent++) send(Input::Turn, 1);
    for (; stepsSent > steps; stepsSent--) send(Input::Turn, -1);

    // A tap is a short touch that stays in one place.
    bool down = touchFound && touch.touched();
    if (down) {
      CST_TS_Point p = touch.getPoint(0);
      if (p.z) {                               // z is 0 if the finger lifted in between
        x = constrain(p.x, 0, 479);
        y = constrain(p.y + TOUCH_Y_OFFSET, 0, 479);
        if (!touching) { touching = true; startX = x; startY = y; touchedAt = now; }
      }
    } else if (touching) {
      touching = false;
      if (now - touchedAt < 1000 && abs(x - startX) < 40 && abs(y - startY) < 40) send(Input::Tap, x, y);
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

void board_begin() {
  ledcAttach(BACKLIGHT, 5000, 8);
  board_backlight(0);                          // dark until there is something to show

  Wire.begin(I2C_SDA, I2C_SCL, 400000);
  expander.pinMode(P0, OUTPUT);                // touch reset
  expander.pinMode(P2, OUTPUT);                // touch interrupt
  expander.pinMode(P3, OUTPUT);                // screen power
  expander.pinMode(P4, OUTPUT);                // screen reset
  expander.pinMode(P5, INPUT_PULLUP);          // knob press
  if (!expander.begin()) Serial.println("PCF8574 not found");
  expander.digitalWrite(P3, HIGH); delay(50);
  expander.digitalWrite(P4, LOW);  delay(100);
  expander.digitalWrite(P4, HIGH); delay(100);
  expander.digitalWrite(P0, LOW);  delay(100);
  expander.digitalWrite(P0, HIGH); delay(100);
  expander.digitalWrite(P2, HIGH);

  gfx->begin();
  bus->beginWrite();                           // colour order, as in Elecrow's code
  bus->writeCommand(0x36);
  bus->write(0x08);
  bus->endWrite();
  gfx->fillScreen(0);
  touchFound = touch.begin(&Wire, TOUCH_ADDR);
  Serial.println(touchFound ? "touch: CST826 found" : "touch: NOT found");

  pinMode(ENC_A, INPUT);
  pinMode(ENC_B, INPUT);
  encState = digitalRead(ENC_A) << 1 | digitalRead(ENC_B);
  attachInterrupt(ENC_A, on_encoder, CHANGE);
  attachInterrupt(ENC_B, on_encoder, CHANGE);
  events = xQueueCreate(32, sizeof(BoardEvent));
  xTaskCreatePinnedToCore(input_task, "input", 4096, nullptr, 3, nullptr, 0);
}

void board_backlight(int percent) { ledcWrite(BACKLIGHT, percent * 255 / 100); }

void board_draw(int x, int y, int w, int h, uint16_t *pixels) {
  if (SWAP_RED_BLUE)
    for (int i = 0; i < w * h; i++) {
      uint16_t c = pixels[i];
      pixels[i] = (c & 0x07E0) | (c << 11) | (c >> 11);
    }
  gfx->draw16bitRGBBitmap(x, y, pixels, w, h);
}

bool board_event(BoardEvent &e) { return xQueueReceive(events, &e, 0) == pdTRUE; }
bool board_touch_found() { return touchFound; }
