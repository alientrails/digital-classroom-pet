// Loads pets.json and the art. All picture memory is taken once and reused,
// so changing scenes or pets can never leak memory.
#pragma once
#include <lvgl.h>
#include <string>
#include <vector>

struct Coat { std::string id, name; int pettedTop = 0, pettedX = 96; };

struct Pet {
  std::string id, name, handStyle, toy;
  bool flies = false;
  bool hasCoats = false;             // true = the picker asks which coat
  int speed = 40;                    // walking speed, pixels per second
  std::vector<std::string> scenes;   // scenes[0] is home
  std::vector<Coat> coats;           // always at least one
};

enum Frame { WALK0, WALK1, WALK2, WALK3, SIT, SLEEP, HAPPY, PETTED, FRAME_COUNT };
enum HandFrame { HOVER, REST, STROKE, LIFT, HAND_COUNT };

struct HandTouch { int x = 96, y = 180; };  // fingertip position inside the hand picture

struct Assets {
  std::vector<Pet> pets;
  std::vector<std::string> tones;
  int defaultTone = 0;
  HandTouch touch;                            // for the hand style now loaded
  lv_img_dsc_t pet[2][FRAME_COUNT] = {};      // [0] facing right, [1] facing left
  lv_img_dsc_t hand[HAND_COUNT] = {};
  lv_img_dsc_t toy = {}, heart = {}, portrait = {}, icon[4] = {};
};
extern Assets art;

bool assets_begin();                          // false if the art is missing
void load_pet(int pet, int coat);
void load_hand(int pet, int tone);
void load_portrait(int pet, int coat);

// One frame of a marker-pen number (n = 1 to 10) being written and then wiped away.
// written and wiped go from 0 (not begun) to 1 (done).
const lv_img_dsc_t *number_frame(int n, float written, float wiped);

// Backgrounds use two buffers: one on screen, one being filled.
int  scene_ground_y(const std::string &scene);
bool scene_start(const std::string &scene);   // begin loading; false if still busy
bool scene_ready();                           // finished loading?
const lv_img_dsc_t *scene_swap();             // show the freshly loaded one
const lv_img_dsc_t *scene_now(const std::string &scene);  // load and wait
