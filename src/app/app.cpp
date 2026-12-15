// How it fits together
// --------------------
// The world is a 1920-pixel-wide painting. The 480-pixel screen is a window
// onto it whose left edge is camX. The pet stands at petX in the painting.
// Because the pet turns round before either end, the painting never has to loop.
//
//   mode  which screen the person sees (pet, ring menu, picker, settings, asleep)
//   act   what the pet is doing while awake
//
// The knob works the same everywhere:
//   TURN   choose              PRESS  do it (like tapping the screen), or wake the pet
//   HOLD   3 seconds then let go = sleep; 10 seconds = settings
#include "app.h"
#include "assets.h"
#include "hal.h"
#include <math.h>
#include <stdio.h>

// ------------------------------------------------------------ numbers to tweak
static const int SCREEN = 480, WORLD = 1920, SPRITE = 192, FEET_Y = 184;
static const float PET_LEFT = 200, PET_RIGHT = 280;   // pet stays between these screen columns
static const uint32_t AWAKE_FRAME_MS = 33, ASLEEP_FRAME_MS = 500;
static const int SLEEP_HOLD_S = 3, SETTINGS_HOLD_S = 10;  // seconds holding the knob
// Each second of a hold: the number is written, stays, then is wiped before the next one.
static const uint32_t WRITE_MS = 450, WIPE_AT_MS = 750, WIPE_MS = 200;
static const uint32_t SLEEP_FADE_MS = 1500, MENU_MS = 6000, SETTINGS_MS = 60000;
static const uint32_t BREATH_MS = 3000, Z_EVERY_MS = 8000, Z_FLOAT_MS = 3000;
static const uint32_t WALK_FRAME_MS = 166;            // 6 pictures per second
static const float FLY_HEIGHT = 90, LAND_SPEED = 120; // the bird; pixels, pixels per second
static const uint32_t DROP_MS = 700, HAPPY_MS = 1600;
static const uint32_t HAND_IN_MS = 500, STROKE_MS = 900, HAND_OUT_MS = 500, HEARTS_MS = 1800;
static const uint32_t STROKES_END = HAND_IN_MS + 2 * STROKE_MS, HAND_END = STROKES_END + HAND_OUT_MS;

// -------------------------------------------------------------- saved settings
static int petIndex, coat, tone, awakeLight, sleepLight, touchWake, travelRate;
static const int AWAKE_LIGHTS[] = {100, 80, 60, 40};
static const int SLEEP_LIGHTS[] = {15, 5, 30, 0};     // 0 = screen off
// Minutes between trips: {at least, at most}. {0,0} = only when Explore is chosen.
static const int TRAVEL_MIN[][2] = {{2, 4}, {1, 2}, {5, 8}, {0, 0}};
static const char *TRAVEL_NAME[] = {"Normal", "Often", "Rarely", "Only Explore"};

// ---------------------------------------------------------------- current state
static Mode mode;
static Act act;
static uint32_t lastTick, modeSince, actSince, idleFor, lastUse;
static float petX, camX, targetX, height, toyX;       // height = how far the bird is off the ground
static int facing;                                    // 0 right, 1 left (index into art.pet)
static int menuPick;
static bool handDown, toyLanded;                      // petting / play have got past their first stage
static float light, lightTarget, lightPerSec;         // backlight now, where it is going, how fast
static int lightSent;
static int sceneIndex, scenesVisited;
static enum { STAY, WANT, LOADING, FADING } trip;
static uint32_t nextTrip;
static int choosing, choosingCoat;                    // in the pickers
static int settingsRow;
static int count;                                     // seconds the knob has been held, 0 = not held
static uint32_t countAt;                              // when that number last changed
static bool resetArmed, reloadPet, reloadHand;

// ---------------------------------------------------------------- what is drawn
static lv_obj_t *uiBg, *uiToy, *uiPet, *uiHand, *uiHeart[3], *uiZ, *uiRing, *uiIcon[4];
static lv_obj_t *uiPanel, *uiPortrait, *uiTitle, *uiValue, *uiHint;
static lv_obj_t *uiNumber, *uiNumberHint;             // shown while the knob is held
static const int ICON_X[] = {240, 390, 240, 90}, ICON_Y[] = {90, 240, 390, 240};

static const Pet &pet() { return art.pets[petIndex]; }
static int ground() { return scene_ground_y(pet().scenes[sceneIndex]); }
static int random_between(int a, int b) { return a + (int)(hal_random() % (uint32_t)(b - a + 1)); }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
// Step an index forward or back, wrapping round.
static int wrap(int i, int step, int count) { return (i + step % count + count) % count; }

static void show(lv_obj_t *o, bool on) {
  if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;
  if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void fade_light(float to, uint32_t ms) {
  lightTarget = to;
  lightPerSec = fabsf(to - light) * 1000.0f / ms;
  if (lightPerSec < 1) lightPerSec = 1;
}

static void set_act(Act a, uint32_t now) {
  act = a;
  actSince = now;
  idleFor = random_between(3000, 8000);
  handDown = toyLanded = false;
}

static void set_mode(Mode m, uint32_t now) { mode = m; modeSince = lastUse = now; }

static void plan_trip(uint32_t now) {
  trip = STAY;
  const int *m = TRAVEL_MIN[travelRate];
  nextTrip = now + random_between(m[0] * 60, m[1] * 60) * 1000;
}

static void walk_to(float x, uint32_t now) {
  targetX = clampf(x, PET_LEFT, WORLD - PET_LEFT);
  facing = targetX < petX;
  set_act(Act::Walk, now);
}

// Put the pet in the middle of the current scene with this background.
static void enter_scene(const lv_img_dsc_t *bg, uint32_t now) {
  lv_img_set_src(uiBg, bg);
  lv_obj_invalidate(uiBg);
  petX = 400;
  camX = 160;
  height = 0;
  facing = 0;
  scenesVisited++;
  set_act(Act::Idle, now);
}

// Load the chosen pet's art and take it home. The light is off while this happens.
static void load_chosen_pet(uint32_t now) {
  hal_backlight(0);
  load_pet(petIndex, coat);
  load_hand(petIndex, tone);
  sceneIndex = 0;
  enter_scene(scene_now(pet().scenes[0]), now);
  plan_trip(now);
  reloadPet = reloadHand = false;
  hal_backlight(lightSent);
}

// ------------------------------------------------------------- sleeping, waking

static void apply_settings(uint32_t now) {
  if (reloadPet) load_chosen_pet(now);
  else if (reloadHand) load_hand(petIndex, tone);
  reloadPet = reloadHand = false;
}

static void hide_overlays() {
  show(uiPanel, false);
  show(uiHand, false);
  show(uiToy, false);
  show(uiRing, false);
  for (auto i : uiIcon) show(i, false);
  for (auto h : uiHeart) show(h, false);
}

// Must be quick, so any new coat or hand is loaded on waking instead.
static void go_to_sleep(uint32_t now) {
  hide_overlays();
  set_mode(Mode::Asleep, now);
  set_act(Act::Idle, now);
  trip = STAY;
  fade_light(sleepLight, SLEEP_FADE_MS);
  hal_save("asleep", 1);
}

static void wake_up(uint32_t now) {
  hal_save("asleep", 0);
  apply_settings(now);
  set_mode(Mode::Awake, now);
  set_act(Act::Happy, now);
  lv_img_set_zoom(uiPet, 256);
  show(uiZ, false);
  fade_light(awakeLight, 700);
  plan_trip(now);
}

// ------------------------------------------------------------------- ring menu

static void highlight() {
  lv_obj_set_pos(uiRing, ICON_X[menuPick] - 45, ICON_Y[menuPick] - 45);
}

static void open_menu(uint32_t now) {
  set_mode(Mode::Menu, now);
  menuPick = 0;
  highlight();
  show(uiRing, true);
  for (auto i : uiIcon) show(i, true);
}

static void close_menu(uint32_t now) {
  show(uiRing, false);
  for (auto i : uiIcon) show(i, false);
  set_mode(Mode::Awake, now);
}

static void choose_menu(uint32_t now) {
  int pick = menuPick;
  close_menu(now);
  show(uiToy, false);
  show(uiHand, false);
  for (auto h : uiHeart) show(h, false);
  switch (pick) {
    case 0:                                    // Pet
      facing = 0;                              // the hand is lined up with this side
      set_act(Act::Petting, now);
      break;
    case 1: {                                  // Play
      // Drop the toy on whichever side has room.
      bool right = petX + 300 < WORLD ? (hal_random() & 1 || petX < 500) : false;
      toyX = petX + (right ? 180 : -180);
      facing = !right;
      set_act(Act::Play, now);
      break;
    }
    case 2:                                    // Explore
      if (trip == STAY) trip = WANT;
      break;
    case 3:
      go_to_sleep(now);
      break;
  }
}

// ----------------------------------------------------------- picker and settings

static void draw_picker() {
  bool coats = mode == Mode::CoatPicker;
  const Pet &p = art.pets[choosing];
  load_portrait(choosing, coats ? choosingCoat : 0);
  lv_img_set_src(uiPortrait, &art.portrait);
  lv_obj_invalidate(uiPortrait);
  show(uiPortrait, true);
  show(uiValue, false);
  lv_label_set_text(uiTitle, coats ? p.coats[choosingCoat].name.c_str() : p.name.c_str());
  show(uiPanel, true);
}

static void open_picker(uint32_t now) {
  set_mode(Mode::Picker, now);
  choosing = petIndex;
  lv_label_set_text(uiHint, "Turn to look\nTap or press to choose");
  draw_picker();
}

static void finish_picker(uint32_t now) {
  petIndex = choosing;
  coat = choosingCoat;
  hal_save("pet", petIndex);
  hal_save("coat", coat);
  hal_save("chosen", 1);
  load_chosen_pet(now);
  show(uiPanel, false);
  set_mode(Mode::Awake, now);
  set_act(Act::Happy, now);
}

enum { S_PET, S_COAT, S_TONE, S_AWAKE, S_SLEEP, S_TOUCH, S_TRAVEL, S_RESET, S_DONE, S_COUNT };

static void draw_settings() {
  static const char *TITLE[] = {"Pet", "Coat", "Hand", "Awake light", "Sleep light",
                                "Touch to wake", "Travel", "Reset everything", "Done"};
  char v[40] = "";
  switch (settingsRow) {
    case S_PET:    snprintf(v, sizeof v, "%s", pet().name.c_str()); break;
    case S_COAT:   snprintf(v, sizeof v, "%s", pet().coats[coat].name.c_str()); break;
    case S_TONE:   snprintf(v, sizeof v, "%s", art.tones[tone].c_str()); break;
    case S_AWAKE:  snprintf(v, sizeof v, "%d%%", awakeLight); break;
    case S_SLEEP:  snprintf(v, sizeof v, sleepLight ? "%d%%" : "Screen off", sleepLight); break;
    case S_TOUCH:  snprintf(v, sizeof v, touchWake ? "On" : "Off"); break;
    case S_TRAVEL: snprintf(v, sizeof v, "%s", TRAVEL_NAME[travelRate]); break;
    case S_RESET:  snprintf(v, sizeof v, resetArmed ? "Tap again!" : "Tap"); break;
    case S_DONE:   snprintf(v, sizeof v, "Tap"); break;
  }
  for (char *c = v; *c; c++) if (*c == '_') *c = ' ';
  lv_label_set_text(uiTitle, TITLE[settingsRow]);
  lv_label_set_text(uiValue, v);
  lv_label_set_text(uiHint, "Turn for more\nTap or press to change");
  show(uiPortrait, false);
  show(uiValue, true);
  show(uiPanel, true);
}

static void open_settings(uint32_t now) {
  hide_overlays();
  set_act(Act::Idle, now);
  set_mode(Mode::Settings, now);
  settingsRow = 0;
  resetArmed = false;
  draw_settings();
}

static void close_settings(uint32_t now) {
  apply_settings(now);
  show(uiPanel, false);
  set_mode(Mode::Awake, now);
}

// Pick the entry after `value` in a list of choices.
template <int N> static int next_choice(const int (&list)[N], int value) {
  for (int i = 0; i < N; i++)
    if (list[i] == value) return list[(i + 1) % N];
  return list[0];
}

static void load_settings() {
  // Anything out of range (say, after removing a pet) falls back to the default.
  auto get = [](const char *key, int fallback, int count) {
    int v = hal_load(key, fallback);
    return v >= 0 && v < count ? v : fallback;
  };
  petIndex = get("pet", 0, art.pets.size());
  coat = get("coat", 0, pet().coats.size());
  tone = get("tone", art.defaultTone, art.tones.size());
  awakeLight = get("awakeLight", 100, 101);
  sleepLight = get("sleepLight", 15, 101);
  touchWake = get("touchWake", 0, 2);
  travelRate = get("travel", 0, 4);
}

static void change_setting(uint32_t now) {
  bool wasArmed = resetArmed;
  resetArmed = false;
  switch (settingsRow) {
    case S_PET:
      apply_settings(now);
      open_picker(now);
      return;
    case S_COAT:
      hal_save("coat", coat = wrap(coat, 1, pet().coats.size()));
      reloadPet = true;
      break;
    case S_TONE:
      hal_save("tone", tone = wrap(tone, 1, art.tones.size()));
      reloadHand = true;
      break;
    case S_AWAKE:
      hal_save("awakeLight", awakeLight = next_choice(AWAKE_LIGHTS, awakeLight));
      fade_light(awakeLight, 200);
      break;
    case S_SLEEP:
      hal_save("sleepLight", sleepLight = next_choice(SLEEP_LIGHTS, sleepLight));
      break;
    case S_TOUCH:
      hal_save("touchWake", touchWake = !touchWake);
      break;
    case S_TRAVEL:
      hal_save("travel", travelRate = wrap(travelRate, 1, 4));
      plan_trip(now);
      break;
    case S_RESET:
      if (wasArmed) {
        hal_erase();
        load_settings();
        fade_light(awakeLight, 200);
        load_chosen_pet(now);
        open_picker(now);
        return;
      }
      resetArmed = true;
      break;
    case S_DONE:
      close_settings(now);
      return;
  }
  draw_settings();
}

// ------------------------------------------------------------------------ input

static void on_turn(int step, uint32_t now) {
  switch (mode) {
    case Mode::Awake: open_menu(now); break;
    case Mode::Menu: menuPick = wrap(menuPick, step, 4); highlight(); break;
    case Mode::Picker: choosing = wrap(choosing, step, art.pets.size()); draw_picker(); break;
    case Mode::CoatPicker:
      choosingCoat = wrap(choosingCoat, step, art.pets[choosing].coats.size());
      draw_picker();
      break;
    case Mode::Settings:
      resetArmed = false;
      do settingsRow = wrap(settingsRow, step, S_COUNT);
      while (settingsRow == S_COAT && !pet().hasCoats);   // skip a row that means nothing
      draw_settings();
      break;
    case Mode::Asleep: break;                             // never wakes the pet
  }
}

static void on_tap(int x, int y, uint32_t now) {
  switch (mode) {
    case Mode::Awake: {
      bool busy = act == Act::Petting || act == Act::Play;
      int feet = ground() - (int)height;
      if (abs(x - (int)(petX - camX)) < 80 && y > feet - 170 && y < feet) open_menu(now);
      else if (!busy && y > ground() - 60) walk_to(camX + x, now);
      break;
    }
    case Mode::Menu: {
      for (int i = 0; i < 4; i++)
        if (hypotf(x - ICON_X[i], y - ICON_Y[i]) < 55) { menuPick = i; choose_menu(now); return; }
      if (hypotf(x - 240, y - 240) < 90) choose_menu(now);  // middle = the highlighted one
      else close_menu(now);
      break;
    }
    case Mode::Picker:
      choosingCoat = choosing == petIndex ? coat : 0;
      if (art.pets[choosing].hasCoats) { mode = Mode::CoatPicker; draw_picker(); }
      else { choosingCoat = 0; finish_picker(now); }
      break;
    case Mode::CoatPicker: finish_picker(now); break;
    case Mode::Settings: change_setting(now); break;
    case Mode::Asleep: if (touchWake) wake_up(now); break;
  }
}

// Show how long the knob has been held, so the person knows when to let go.
static void draw_count(uint32_t now) {
  show(uiNumber, count > 0);
  show(uiNumberHint, count > 0);
  if (!count) return;
  uint32_t t = now - countAt;
  float wiped = t > WIPE_AT_MS ? clampf((t - WIPE_AT_MS) / (float)WIPE_MS, 0, 1) : 0;
  lv_img_set_src(uiNumber, number_frame(count, clampf(t / (float)WRITE_MS, 0, 1), wiped));
  lv_label_set_text_static(uiNumberHint, count < SLEEP_HOLD_S      ? "Keep holding to sleep"
                                         : count < SETTINGS_HOLD_S ? "Let go to sleep"
                                                                   : "Settings");
}

// The knob has been held all the way: once the last number is written, open Settings.
static void end_hold(uint32_t now) {
  count = 0;
  draw_count(now);
  if (mode == Mode::Awake || mode == Mode::Menu) open_settings(now);
}

static void on_count(int seconds, uint32_t now) {
  if (mode == Mode::Asleep || seconds > SETTINGS_HOLD_S) return;
  count = seconds;
  countAt = now;
  draw_count(now);
}

// The knob was let go.
static void on_press(int seconds, uint32_t now) {
  bool holding = count > 0;
  count = 0;
  draw_count(now);
  if (mode == Mode::Asleep) wake_up(now);
  else if (seconds >= SETTINGS_HOLD_S) { if (holding) end_hold(now); }   // else already ended
  else if (seconds >= SLEEP_HOLD_S) go_to_sleep(now);
  else if (mode == Mode::Awake) open_menu(now);
  else on_tap(SCREEN / 2, SCREEN / 2, now);             // same as tapping the middle
}

void app_input(Input in, int x, int y, uint32_t now) {
  lastUse = now;
  switch (in) {
    case Input::Press: on_press(x, now); break;
    case Input::Count: on_count(x, now); break;
    case Input::Turn: on_turn(x, now); break;
    case Input::Tap: on_tap(x, y, now); break;
  }
}

// ------------------------------------------------------------- moving and drawing

static void move_light(float dt) {
  float step = lightPerSec * dt;
  light += clampf(lightTarget - light, -step, step);
  if ((int)lroundf(light) != lightSent) hal_backlight(lightSent = lroundf(light));
}

// Walk toward x. Returns true on arrival.
static bool step_toward(float x, float speed, float dt) {
  float step = speed * dt;
  petX += clampf(x - petX, -step, step);
  return fabsf(x - petX) < 1;
}

static void move_camera() {
  float onScreen = petX - camX;
  if (onScreen < PET_LEFT) camX = petX - PET_LEFT;
  if (onScreen > PET_RIGHT) camX = petX - PET_RIGHT;
  camX = clampf(camX, 0, WORLD - SCREEN);
  lv_obj_set_x(uiBg, -(int)lroundf(camX));
}

static void draw_pet(Frame f, float hop = 0) {
  const lv_img_dsc_t *src = &art.pet[facing][f];
  if (lv_img_get_src(uiPet) != src) lv_img_set_src(uiPet, src);
  lv_obj_set_pos(uiPet, lroundf(petX - camX) - SPRITE / 2,
                 ground() - FEET_Y - (int)(height + hop));
}

static Frame walk_frame(uint32_t now) { return (Frame)(WALK0 + now / WALK_FRAME_MS % 4); }

static float hop(uint32_t t) { return fabsf(sinf(t * 0.0075f)) * 24; }

static void tick_travel(uint32_t now) {
  bool free = mode == Mode::Awake && (act == Act::Idle || act == Act::Walk || act == Act::Happy);
  if (trip == STAY && free && TRAVEL_MIN[travelRate][1] && (int32_t)(now - nextTrip) >= 0) trip = WANT;

  int next = wrap(sceneIndex, 1, pet().scenes.size());
  // Each step waits for the one before; the pet carries on meanwhile.
  if (trip == WANT && scene_start(pet().scenes[next])) trip = LOADING;
  if (trip == LOADING && scene_ready() && free) { trip = FADING; fade_light(0, 400); }
  if (trip == FADING && light <= 0) {
    sceneIndex = next;
    enter_scene(scene_swap(), now);
    fade_light(awakeLight, 400);
    plan_trip(now);
  }
}

static void tick_petting(uint32_t now) {
  if (!handDown) {                      // a flying bird lands first
    draw_pet(height > 0 ? walk_frame(now) : SIT);
    if (height > 0) return;
    handDown = true;
    actSince = now;
  }
  uint32_t t = now - actSince;
  const Coat &c = pet().coats[coat];
  int left = lroundf(petX - camX) - SPRITE / 2, top = ground() - FEET_Y;
  int handX = left + c.pettedX - art.touch.x, handY = top + c.pettedTop + 28 - art.touch.y;

  if (t < HAND_END) {
    HandFrame f = HOVER;
    float lift = 0, slide = 0;
    if (t < HAND_IN_MS) {
      lift = 60.0f * (HAND_IN_MS - t) / HAND_IN_MS;
    } else if (t < STROKES_END) {       // two strokes from the head toward the back
      float p = (t - HAND_IN_MS) % STROKE_MS / (float)STROKE_MS;
      f = p < 0.4f ? REST : STROKE;
      slide = 14 - 40 * p;
    } else {
      f = LIFT;
      lift = 60.0f * (t - STROKES_END) / HAND_OUT_MS;
    }
    if (lv_img_get_src(uiHand) != &art.hand[f]) lv_img_set_src(uiHand, &art.hand[f]);
    lv_obj_set_pos(uiHand, handX + (int)slide, handY - (int)lift);
    show(uiHand, true);
    draw_pet(PETTED);
    return;
  }

  show(uiHand, false);
  t -= HAND_END;
  for (int i = 0; i < 3; i++) {
    int age = (int)t - i * 300;         // hearts leave one after another
    bool on = age >= 0 && age < 1200;
    show(uiHeart[i], on);
    if (on) lv_obj_set_pos(uiHeart[i], left + 60 + i * 34 + (int)(6 * sinf(age * 0.006f)), top + 10 - age / 14);
  }
  draw_pet(HAPPY, hop(t));
  if (t > HEARTS_MS) {
    for (auto h : uiHeart) show(h, false);
    set_act(Act::Idle, now);
  }
}

static void tick_play(uint32_t now, float dt) {
  uint32_t t = now - actSince;
  int floor = ground() - 92;            // toy pictures are 96 tall
  int y = floor;
  if (!toyLanded) {
    float p = clampf(t / (float)DROP_MS, 0, 1);
    y = lroundf(-96 + (floor + 96) * p * p);   // speeds up as it falls
    draw_pet(height > 0 ? walk_frame(now) : SIT);
    if (p >= 1) toyLanded = true;
  } else if (act == Act::Play) {
    draw_pet(walk_frame(now));
    // Stop just short, so the pet is beside the toy and not on top of it.
    if (step_toward(toyX + (facing ? 90 : -90), pet().speed * 2, dt)) {
      set_act(Act::Happy, now);         // hops, then Idle hides the toy
    }
  }
  show(uiToy, true);
  lv_obj_set_pos(uiToy, lroundf(toyX - camX) - 48, y);
}

static void tick_awake(uint32_t now, float dt) {
  uint32_t t = now - actSince;
  // The bird takes off to travel and lands for everything else.
  bool flying = pet().flies && (act == Act::Walk || (act == Act::Play && toyLanded));
  float change = LAND_SPEED * dt;
  height += clampf((flying ? FLY_HEIGHT : 0) - height, -change, change);

  move_camera();
  switch (act) {
    case Act::Idle:
      show(uiToy, false);
      draw_pet(height > 0 ? walk_frame(now) : SIT);
      if (t > idleFor && mode == Mode::Awake) {
        int step = random_between(150, 500);
        // Turn back rather than bump into the end of the painting.
        bool right = petX - step < PET_LEFT || (petX + step < WORLD - PET_LEFT && hal_random() & 1);
        walk_to(petX + (right ? step : -step), now);
      }
      break;
    case Act::Walk:
      show(uiToy, false);
      draw_pet(walk_frame(now), flying ? 5 * sinf(now * 0.004f) : 0);
      if (step_toward(targetX, pet().speed, dt)) set_act(Act::Idle, now);
      break;
    case Act::Happy:
      lv_obj_set_x(uiToy, lroundf(toyX - camX) - 48);
      draw_pet(HAPPY, hop(t));
      if (t > HAPPY_MS) set_act(Act::Idle, now);
      break;
    case Act::Petting: tick_petting(now); break;
    case Act::Play: tick_play(now, dt); break;
  }
}

static void tick_asleep(uint32_t now, float dt) {
  height = clampf(height - LAND_SPEED * dt, 0, FLY_HEIGHT);
  draw_pet(height > 0 ? walk_frame(now) : SLEEP);

  uint32_t t = now - modeSince;
  if (t < SLEEP_FADE_MS) return;
  // Breathing: 100% to 103% and back. In LVGL a zoom of 256 means 100%.
  float breath = (1 - cosf(t % BREATH_MS * 2 * (float)M_PI / BREATH_MS)) / 2;
  lv_img_set_zoom(uiPet, 256 + lroundf(256 * 0.03f * breath));

  uint32_t z = t % Z_EVERY_MS;
  bool on = z < Z_FLOAT_MS && t >= Z_EVERY_MS;
  show(uiZ, on);
  if (on) lv_obj_set_pos(uiZ, lv_obj_get_x(uiPet) + (facing ? 40 : 140), ground() - 130 - (int)z / 40);
}

void app_tick(uint32_t now) {
  float dt = (now - lastTick) / 1000.0f;
  lastTick = now;
  move_light(dt);
  if (count == SETTINGS_HOLD_S && now - countAt > WIPE_AT_MS) end_hold(now);
  draw_count(now);
  if (dt > 0.1f) dt = 0.1f;            // after a pause, do not let the pet leap

  switch (mode) {
    case Mode::Asleep:
      tick_asleep(now, dt);
      return;
    case Mode::Settings:
      if (now - lastUse > SETTINGS_MS) close_settings(now);
      return;
    case Mode::Picker:
    case Mode::CoatPicker:
      return;
    case Mode::Menu:
      if (now - lastUse > MENU_MS) close_menu(now);
      break;
    case Mode::Awake:
      break;
  }
  tick_travel(now);
  tick_awake(now, dt);
}

uint32_t app_frame_ms(uint32_t now) {
  bool settled = mode == Mode::Asleep && now - modeSince > SLEEP_FADE_MS + 500;
  return settled ? ASLEEP_FRAME_MS : AWAKE_FRAME_MS;
}

// ---------------------------------------------------------------------- startup

static lv_obj_t *new_image(lv_obj_t *parent, const lv_img_dsc_t *src) {
  lv_obj_t *o = lv_img_create(parent);
  if (src) lv_img_set_src(o, src);
  return o;
}

static lv_obj_t *new_label(lv_obj_t *parent, const lv_font_t *font, int y) {
  lv_obj_t *o = lv_label_create(parent);
  lv_obj_set_style_text_font(o, font, 0);
  lv_obj_set_style_text_align(o, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_align(o, LV_ALIGN_CENTER, 0, y);
  lv_label_set_text(o, "");
  return o;
}

static void build_screen() {
  lv_obj_t *s = lv_scr_act();
  lv_obj_clean(s);
  lv_obj_clear_flag(s, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(s, lv_color_black(), 0);

  // Created back to front.
  uiBg = new_image(s, nullptr);
  uiToy = new_image(s, &art.toy);
  uiPet = new_image(s, nullptr);
  lv_img_set_pivot(uiPet, SPRITE / 2, FEET_Y);          // breathing grows from the feet
  uiHand = new_image(s, nullptr);
  for (auto &h : uiHeart) h = new_image(s, &art.heart);
  uiZ = new_label(s, &lv_font_montserrat_36, 0);
  lv_label_set_text(uiZ, "z");
  lv_obj_set_align(uiZ, LV_ALIGN_TOP_LEFT);
  lv_obj_set_style_text_color(uiZ, lv_color_hex(0x3B3F7A), 0);   // reads on pale walls and sky

  uiRing = lv_obj_create(s);                            // white disc behind the chosen icon
  lv_obj_set_size(uiRing, 90, 90);
  lv_obj_set_style_radius(uiRing, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_border_width(uiRing, 0, 0);
  for (int i = 0; i < 4; i++) {
    uiIcon[i] = new_image(s, &art.icon[i]);
    lv_obj_set_pos(uiIcon[i], ICON_X[i] - 36, ICON_Y[i] - 36);
  }

  uiPanel = lv_obj_create(s);                           // picker and settings
  lv_obj_set_size(uiPanel, SCREEN, SCREEN);
  lv_obj_set_style_radius(uiPanel, 0, 0);
  lv_obj_set_style_border_width(uiPanel, 0, 0);
  lv_obj_set_style_pad_all(uiPanel, 0, 0);
  lv_obj_set_style_bg_color(uiPanel, lv_color_hex(0xFFF4DE), 0);
  lv_obj_set_style_text_color(uiPanel, lv_color_hex(0x5A3A2E), 0);
  lv_obj_clear_flag(uiPanel, LV_OBJ_FLAG_SCROLLABLE);
  uiPortrait = new_image(uiPanel, nullptr);
  lv_obj_align(uiPortrait, LV_ALIGN_CENTER, 0, 0);
  uiTitle = new_label(uiPanel, &lv_font_montserrat_36, -160);
  uiValue = new_label(uiPanel, &lv_font_montserrat_36, 0);
  uiHint = new_label(uiPanel, &lv_font_montserrat_20, 170);

  uiNumber = new_image(s, nullptr);                     // on top of everything
  lv_obj_align(uiNumber, LV_ALIGN_CENTER, 0, -85);   // above the pet's face
  uiNumberHint = new_label(s, &lv_font_montserrat_20, 130);
  lv_obj_set_style_bg_color(uiNumberHint, lv_color_hex(0xFFF4DE), 0);
  lv_obj_set_style_bg_opa(uiNumberHint, LV_OPA_COVER, 0);
  lv_obj_set_style_text_color(uiNumberHint, lv_color_hex(0x5A3A2E), 0);
  lv_obj_set_style_radius(uiNumberHint, LV_RADIUS_CIRCLE, 0);
  lv_obj_set_style_pad_hor(uiNumberHint, 18, 0);
  lv_obj_set_style_pad_ver(uiNumberHint, 8, 0);
  count = 0;

  hide_overlays();
  show(uiNumber, false);
  show(uiNumberHint, false);
  show(uiZ, false);
}

bool app_begin(uint32_t now) {
  if (!assets_begin()) return false;
  load_settings();
  lastTick = now;
  light = 0;
  lightSent = 0;
  hal_backlight(0);
  build_screen();
  load_chosen_pet(now);
  set_mode(Mode::Awake, now);

  if (hal_load("asleep", 0)) {           // unplugged while asleep: come back asleep
    set_mode(Mode::Asleep, now);
    fade_light(sleepLight, 500);
  } else {
    fade_light(awakeLight, 700);
    if (!hal_load("chosen", 0)) open_picker(now);
  }
  move_camera();
  return true;
}

AppStatus app_status() {
  return {mode, act, petIndex, coat, tone, sceneIndex, scenesVisited, light, petX};
}
