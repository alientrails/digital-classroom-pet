// Runs the real app on a PC with a pretend clock: tests it and saves screenshots.
//   pio run -e sim && .pio/build/sim/program        (run from the project folder)
// Screenshots go to sim_out/. Exits with an error if any check fails.
#include "../app/app.h"
#include "../app/assets.h"
#include "../app/hal.h"
#include "../app/knob.h"
#include <malloc.h>
#include <map>
#include <math.h>
// LVGL's copy of lodepng is plain C without the usual C++ guards.
#define LODEPNG_NO_COMPILE_CPP
extern "C" {
#include <src/extra/libs/png/lodepng.h>
}
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <sys/stat.h>
#include <vector>

// ---- pretend hardware
const char *HAL_DATA_DIR = "data";
static std::map<std::string, int> saved;      // stands in for flash; survives "reboots" below
static int backlight = -1;
void hal_backlight(int p) { backlight = p; }
int hal_load(const char *k, int d) { auto i = saved.find(k); return i == saved.end() ? d : i->second; }
void hal_save(const char *k, int v) { saved[k] = v; }
void hal_erase() { saved.clear(); }
uint32_t hal_random() { return rand(); }
void hal_async(void (*job)()) { job(); }
void hal_wait() {}

static uint32_t now = 1000;
static lv_color_t screen[480 * 480], lines[480 * 40];
static long pixelsDrawn;
static void flush(lv_disp_drv_t *d, const lv_area_t *a, lv_color_t *p) {
  for (int y = a->y1; y <= a->y2; y++)
    for (int x = a->x1; x <= a->x2; x++, p++) { screen[y * 480 + x] = *p; pixelsDrawn++; }
  lv_disp_flush_ready(d);
}

static void run(uint32_t ms) {
  for (uint32_t end = now + ms; (int32_t)(end - now) > 0;) {
    uint32_t step = app_frame_ms(now);
    now += step;
    lv_tick_inc(step);
    app_tick(now);
    lv_refr_now(nullptr);
  }
}
// Hold the knob for some whole seconds, then let go.
static void hold(int s) { for (int i = 1; i <= s; i++) app_input(Input::Count, i, 0, now); app_input(Input::Press, s, 0, now); }
static void press() { app_input(Input::Press, 0, 0, now); }
static void turn(int n) { for (; n; n += n > 0 ? -1 : 1) app_input(Input::Turn, n > 0 ? 1 : -1, 0, now); }
static void tap(int x, int y) { app_input(Input::Tap, x, y, now); }
static void menu(int item) { turn(1); turn(item); tap(240, 240); }   // open, move, choose

// Save the screen as the person would see it: round, and dimmed by the backlight.
static void shot(const char *name) {
  std::vector<uint8_t> rgb(480 * 480 * 3);
  for (int i = 0; i < 480 * 480; i++) {
    float b = hypotf(i % 480 - 239.5f, i / 480 - 239.5f) < 240 ? 1 : 0;
    uint32_t c = lv_color_to32(screen[i]);
    for (int k = 0; k < 3; k++) rgb[i * 3 + k] = ((c >> (16 - 8 * k)) & 255) * b;
  }
  mkdir("sim_out", 0755);
  uint8_t *png = nullptr;
  size_t size = 0;
  lodepng_encode24(&png, &size, rgb.data(), 480, 480);
  FILE *f = fopen((std::string("sim_out/") + name + ".png").c_str(), "wb");
  fwrite(png, 1, size, f);
  fclose(f);
  lv_mem_free(png);
}

// ---- checks
static int failures;
static void check(bool ok, const std::string &what) {
  printf("%s  %s\n", ok ? "pass" : "FAIL", what.c_str());
  failures += !ok;
}
static bool is(Mode m) { return app_status().mode == m; }
static void reboot() { now += 5000; check(app_begin(now), "boots"); run(1500); }
static void fresh(int pet = 0) {
  saved = {{"chosen", 1}, {"pet", pet}};
  reboot();
}

static void test_sleep_from(const char *from, Mode expect) {
  check(is(expect), std::string("reached ") + from);
  hold(3);
  run(1900);
  check(is(Mode::Asleep) && backlight == 15, std::string("asleep and dim within 2 s from ") + from);
  press();
  run(2500);
  check(is(Mode::Awake) && backlight == 100, std::string("wakes again after ") + from);
}

// All memory in use. Big blocks (pictures) are counted separately by the C library.
static size_t memory_used() {
  struct mallinfo2 m = mallinfo2();
  return m.uordblks + m.hblkhd;
}

static void test_knob() {
  Knob k;
  int presses = 0, counts = 0;
  uint32_t t = 0;
  auto feed = [&](bool down, uint32_t ms) {
    for (uint32_t e = t + ms; t < e; t += 10) {
      KnobEvent ev = k.sample(down, t);
      presses += ev == KnobEvent::Press;
      counts += ev == KnobEvent::Count;
    }
  };
  feed(false, 100); feed(true, 30); feed(false, 200);
  check(presses == 0, "knob: a 30 ms blip is ignored");
  feed(true, 150); feed(false, 100); feed(true, 150); feed(false, 800);
  check(presses == 1, "knob: a second press within 600 ms is ignored");
  feed(true, 150); feed(false, 800);
  check(presses == 2, "knob: a later press counts");
  feed(true, 3500); feed(false, 500);
  check(counts == 3 && presses == 3 && k.seconds() == 3, "knob: a 3.5 s hold counts 1, 2, 3");
}

int main() {
  lv_init();
  static lv_disp_draw_buf_t buf;
  static lv_disp_drv_t drv;
  lv_disp_draw_buf_init(&buf, lines, nullptr, 480 * 40);
  lv_disp_drv_init(&drv);
  drv.hor_res = drv.ver_res = 480;
  drv.draw_buf = &buf;
  drv.flush_cb = flush;
  lv_disp_drv_register(&drv);

  test_knob();

  puts("\n-- first start: pick a pet");
  reboot();
  check(is(Mode::Picker), "first start shows the picker");
  shot("01_picker");
  tap(240, 240);
  check(is(Mode::CoatPicker), "cat asks for a coat");
  turn(1); run(100); shot("02_coat");
  tap(240, 240); run(200);
  check(is(Mode::Awake) && app_status().coat == 1, "coat chosen");

  puts("\n-- every screen sleeps in 2 s");
  fresh();
  shot("03_home");
  test_sleep_from("awake", Mode::Awake);
  turn(1); run(300); shot("04_menu");
  test_sleep_from("menu", Mode::Menu);
  menu(0); run(1200); shot("05_petting");
  check(app_status().act == Act::Petting, "petting");
  test_sleep_from("petting", Mode::Awake);
  menu(0); run(3500); shot("06_hearts"); run(3000);
  menu(1); run(1200); shot("07_play");
  check(app_status().act == Act::Play, "playing");
  test_sleep_from("playing", Mode::Awake);
  menu(2); run(150);
  test_sleep_from("mid-travel fade", Mode::Awake);
  hold(10); run(100); shot("08_settings");
  test_sleep_from("settings", Mode::Settings);
  hold(10); tap(240, 240); run(100);
  test_sleep_from("picker", Mode::Picker);
  hold(10); tap(240, 240); tap(240, 240); run(100);
  test_sleep_from("coat picker", Mode::CoatPicker);
  menu(3); run(1900);
  check(is(Mode::Asleep), "the menu's Sleep works");

  puts("\n-- the knob alone");
  fresh();
  press(); check(is(Mode::Menu), "a press opens the menu");
  press(); check(app_status().act == Act::Petting, "another press picks the highlighted Pet");
  run(8000); hold(2);
  check(!is(Mode::Asleep), "letting go after 2 s does not sleep");
  fresh();
  app_input(Input::Count, 2, 0, now); run(230); shot("14_writing_2");
  run(500); shot("15_written_2"); run(120); shot("16_wiping_2"); run(140);
  app_input(Input::Count, 3, 0, now); run(600); shot("17_written_3"); run(390);
  app_input(Input::Press, 3, 0, now); run(1900); check(is(Mode::Asleep), "letting go after 3 s sleeps");
  hold(3); check(is(Mode::Awake), "a hold while asleep wakes");
  hold(9); check(is(Mode::Asleep), "letting go after 9 s sleeps");
  press(); hold(10); check(is(Mode::Settings), "10 s opens settings, and letting go stays there");
  fresh(); for (int i = 1; i <= 10; i++) { app_input(Input::Count, i, 0, now); run(400); if (i == 10) shot("18_hold_10"); run(560); }
  check(is(Mode::Settings), "settings opens at 10 s while still holding");
  app_input(Input::Press, 11, 0, now); check(is(Mode::Settings), "and stays when the knob is let go");
  run(1500); float bright = app_status().light;
  turn(3); press(); run(1000);
  check(is(Mode::Settings) && app_status().light < bright, "a press changes a setting");
  turn(5); press(); check(is(Mode::Awake), "a press on Done closes settings");

  puts("\n-- an hour asleep");
  fresh();
  hold(3); run(3000); shot("09_asleep");
  auto before = saved;
  AppStatus a = app_status();
  for (int i = 0; i < 600; i++) { turn(i % 2 ? 1 : -3); tap(i % 480, 300); run(6000); }
  AppStatus b = app_status();
  check(is(Mode::Asleep) && backlight == 15, "still asleep and dim after turns and taps");
  check(a.petX == b.petX && a.sceneIndex == b.sceneIndex && a.act == b.act && saved == before, "nothing changed");
  check(app_frame_ms(now) == 500, "2 frames per second");
  run(8000 - (now % 1000)); bool z = false;
  for (int i = 0; i < 20 && !z; i++) { run(500); shot("10_asleep_z"); z = i > 12; }

  puts("\n-- unplugged while asleep");
  reboot(); run(2000);
  check(is(Mode::Asleep) && backlight == 15, "boots back asleep");
  shot("11_boot_asleep");
  saved["touchWake"] = 1; reboot(); tap(240, 240); run(1000);
  check(is(Mode::Awake), "touch-wake works when switched on");
  reboot();
  check(is(Mode::Awake), "boots awake after waking");

  puts("\n-- walking");
  fresh();
  bool left = false, right = false, inRange = true;
  float last = app_status().petX;
  for (int i = 0; i < 3000; i++) {
    run(33);
    float x = app_status().petX;
    if (app_status().sceneIndex == 0) { left |= x < last; right |= x > last; }
    inRange &= x >= 200 && x <= 1720;
    last = x;
  }
  check(left && right && inRange, "walks both ways and stays inside the painting");
  fresh(); run(100); tap(330, 440);
  check(app_status().act == Act::Walk, "tapping the ground walks there");
  turn(1); run(6500);
  check(is(Mode::Awake), "menu closes by itself after 6 s");

  puts("\n-- travel");
  fresh();
  int seen = app_status().sceneIndex;
  uint32_t start = now;
  while (app_status().sceneIndex == seen && now - start < 300000) run(33);
  check(now - start >= 120000 && now - start < 250000, "first trip after 2-4 minutes");
  size_t used = 0;
  for (int i = 0; i < 110; i++) {
    menu(2); run(3000);
    if (i == 9) used = memory_used();
  }
  size_t after = memory_used();
  printf("      memory in use: %zu then %zu bytes\n", used, after);
  check(llabs((long long)after - (long long)used) < 2048, "100 scene changes leak nothing");
  check(app_status().scenesVisited > 100, "they really were scene changes");

  puts("\n-- settings survive a reboot");
  fresh();
  hold(10);
  turn(1); tap(240, 240);                 // coat
  turn(1); tap(240, 240); run(100);       // hand tone
  shot("12_settings_hand");
  turn(6); tap(240, 240); run(200);       // done
  check(is(Mode::Awake) && app_status().coat == 1 && app_status().tone == 3, "coat and tone changed");
  menu(0); run(1500); shot("13_new_coat_and_hand");
  reboot();
  check(app_status().coat == 1 && app_status().tone == 3, "and kept after a reboot");
  hold(10); turn(1); tap(240, 240);   // new coat, then straight to sleep
  test_sleep_from("settings with a new coat", Mode::Settings);
  check(app_status().coat == 2, "and the new coat is kept");
  hold(10); turn(-2); tap(240, 240);
  check(is(Mode::Settings), "reset asks twice");
  tap(240, 240); run(100);
  check(is(Mode::Picker) && app_status().coat == 0 && app_status().tone == 2, "reset goes back to the start");

  puts("\n-- every pet in every scene");
  for (size_t p = 0; p < art.pets.size(); p++) {
    fresh(p);
    std::string id = art.pets[p].id;
    for (size_t s = 0; s < art.pets[p].scenes.size(); s++) {
      run(400); tap(400, 450); run(1400);
      shot(("pet_" + id + "_" + std::to_string(s) + "_" + art.pets[p].scenes[s]).c_str());
      if (s == 0) {
        menu(0); run(2000);            // mid-stroke (the bird has had time to land)
        shot(("pet_" + id + "_petting").c_str());
        run(6000);
        hold(3); run(4000); shot(("pet_" + id + "_asleep").c_str()); press(); run(2500);
      }
      menu(2); run(1200);
    }
  }

  printf("\n%s (%d failed)\n", failures ? "FAILED" : "ALL PASSED", failures);
  return failures != 0;
}
