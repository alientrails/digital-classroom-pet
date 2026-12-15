// The real firmware: connects the app to the board.
// Wi-Fi and Bluetooth are never started, so they stay off.
#include "../app/app.h"
#include "../app/hal.h"
#include "../board/board.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <lvgl.h>

// ---- what the app needs from the board (see app/hal.h)
static Preferences flash;
const char *HAL_DATA_DIR = "/littlefs";
void hal_backlight(int percent) { board_backlight(percent); }
int hal_load(const char *key, int fallback) { return flash.getInt(key, fallback); }
void hal_save(const char *key, int value) { flash.putInt(key, value); }
void hal_erase() { flash.clear(); }
uint32_t hal_random() { return esp_random(); }
void hal_wait() { delay(5); }

static void run_job(void *job) {
  ((void (*)())job)();
  vTaskDelete(nullptr);
}
// Background work runs on core 0; the pet is drawn on core 1.
void hal_async(void (*job)()) {
  xTaskCreatePinnedToCore(run_job, "job", 8192, (void *)job, 1, nullptr, 0);
}

static void flush(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *pixels) {
  board_draw(a->x1, a->y1, a->x2 - a->x1 + 1, a->y2 - a->y1 + 1, (uint16_t *)pixels);
  lv_disp_flush_ready(d);
}

static bool running;

void setup() {
  Serial.begin(115200);
  board_begin();
  flash.begin("pet");

  // LVGL draws the screen 40 rows at a time in fast internal memory.
  static lv_color_t rows[480 * 40];
  static lv_disp_draw_buf_t buf;
  static lv_disp_drv_t drv;
  lv_init();
  lv_disp_draw_buf_init(&buf, rows, nullptr, 480 * 40);
  lv_disp_drv_init(&drv);
  drv.hor_res = drv.ver_res = 480;
  drv.draw_buf = &buf;
  drv.flush_cb = flush;
  lv_disp_drv_register(&drv);

  running = LittleFS.begin(false, "/littlefs", 10, "littlefs") && app_begin(millis());
  if (!running) {
    lv_obj_t *l = lv_label_create(lv_scr_act());
    lv_label_set_text(l, "No art found.\nRun: pio run -e pet -t uploadfs");
    lv_obj_center(l);
    lv_refr_now(nullptr);
    board_backlight(60);
  }
}

void loop() {
  static uint32_t lastFrame, lastLog, frames;
  if (!running) { delay(1000); return; }

  uint32_t now = millis();
  BoardEvent e;
  while (board_event(e)) app_input(e.kind, e.x, e.y, now);

  now = millis();   // handling an input may have loaded art, which takes a moment
  if (now - lastFrame >= app_frame_ms(now)) {
    lv_tick_inc(now - lastFrame);
    lastFrame = now;
    app_tick(now);
    lv_refr_now(nullptr);
    frames++;
  }
  if (now - lastLog >= 10000) {   // for the "20 fps" and "no memory leak" checks
    Serial.printf("fps %.1f  free PSRAM %u (lowest %u)  scenes visited %d\n", frames * 1000.0f / (now - lastLog),
                  (unsigned)ESP.getFreePsram(), (unsigned)ESP.getMinFreePsram(), app_status().scenesVisited);
    lastLog = now;
    frames = 0;
  }
  delay(1);
}
