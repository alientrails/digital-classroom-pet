#include "assets.h"
#include "hal.h"
#include <ArduinoJson.h>
#include <atomic>
#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// Decoders that ship inside LVGL, so no extra libraries are needed.
// LVGL's copy of lodepng is plain C without the usual C++ guards.
#define LODEPNG_NO_COMPILE_CPP
extern "C" {
#include <src/extra/libs/png/lodepng.h>
}
#include <src/extra/libs/sjpg/tjpgd.h>

Assets art;
static const char *FRAME_NAME[] = {"walk_0", "walk_1", "walk_2", "walk_3",
                                   "sit", "sleep", "happy", "petted"};
static const char *HAND_NAME[] = {"hover", "rest", "stroke", "lift"};
static const char *ICON_NAME[] = {"pet", "play", "explore", "sleep"};

static std::map<std::string, int> groundY;
static std::map<std::string, HandTouch> handTouch;

// Read a whole file. The caller frees the result.
static uint8_t *read_file(const std::string &name, size_t &size) {
  size = 0;
  std::string path = std::string(HAL_DATA_DIR) + "/" + name;
  FILE *f = fopen(path.c_str(), "rb");
  if (!f) { printf("missing: %s\n", path.c_str()); return nullptr; }
  fseek(f, 0, SEEK_END);
  long len = ftell(f);
  fseek(f, 0, SEEK_SET);
  uint8_t *data = len > 0 ? (uint8_t *)malloc(len) : nullptr;
  if (data) size = fread(data, 1, len, f);
  fclose(f);
  return data;
}

// Give a picture its memory, the first time only.
static void reserve(lv_img_dsc_t &img, int w, int h, lv_img_cf_t format, int bytesPerPixel) {
  if (img.data) return;
  img.header.w = w;
  img.header.h = h;
  img.header.cf = format;
  img.data_size = w * h * bytesPerPixel;
  img.data = (uint8_t *)calloc(1, img.data_size);
  if (!img.data) { printf("out of memory for pictures\n"); abort(); }
}

// Decode a w x h PNG into img as 16-bit colour plus 8-bit transparency.
static bool load_png(lv_img_dsc_t &img, const std::string &name, int w, int h) {
  reserve(img, w, h, LV_IMG_CF_TRUE_COLOR_ALPHA, 3);
  uint8_t *out = (uint8_t *)img.data;
  size_t size;
  uint8_t *file = read_file(name, size);
  uint8_t *rgba = nullptr;
  unsigned pw = 0, ph = 0;
  bool ok = file && lodepng_decode32(&rgba, &pw, &ph, file, size) == 0 &&
            (int)pw == w && (int)ph == h;
  if (ok) {
    for (int i = 0; i < w * h; i++) {
      const uint8_t *p = rgba + i * 4;
      uint16_t c = lv_color_make(p[0], p[1], p[2]).full;
      out[i * 3] = c & 0xFF;
      out[i * 3 + 1] = c >> 8;
      out[i * 3 + 2] = p[3];
    }
  } else {
    memset(out, 0, img.data_size);   // a bad picture shows as nothing, not garbage
    printf("bad picture: %s\n", name.c_str());
  }
  lv_mem_free(rgba);
  free(file);
  return ok;
}

static std::string pet_dir(int pet, int coat) {
  const Pet &p = art.pets[pet];
  return "pets/" + p.id + "/" + (p.hasCoats ? p.coats[coat].id + "/" : "");
}

static void read_coat(JsonObject j, Coat &c) {
  c.id = j["id"] | "";
  c.name = j["name"] | "";
  c.pettedTop = j["petted_top"] | 0;
  c.pettedX = j["petted_x"] | 96;
}

bool assets_begin() {
  size_t size;
  uint8_t *text = read_file("pets.json", size);
  JsonDocument doc;
  bool bad = !text || deserializeJson(doc, (const char *)text, size);
  free(text);
  if (bad) return false;

  art.pets.clear();
  art.tones.clear();
  for (JsonObject j : doc["pets"].as<JsonArray>()) {
    Pet p;
    p.id = j["id"] | "";
    p.name = j["name"] | "";
    p.handStyle = j["hand_style"] | "palm";
    p.toy = j["toy"] | "ball";
    p.flies = j["walk_mode"] == "fly";
    p.speed = j["speed"] | 40;
    for (const char *s : j["scenes"].as<JsonArray>()) p.scenes.push_back(s);
    for (JsonObject c : j["coats"].as<JsonArray>()) {
      p.coats.emplace_back();
      read_coat(c, p.coats.back());
    }
    p.hasCoats = !p.coats.empty();
    if (!p.hasCoats) {               // one look only: treat the pet itself as its coat
      p.coats.emplace_back();
      read_coat(j, p.coats.back());
    }
    if (!p.scenes.empty()) art.pets.push_back(p);
  }
  for (JsonPair s : doc["scenes"].as<JsonObject>())
    groundY[s.key().c_str()] = s.value()["ground_y"] | 336;
  for (JsonPair s : doc["hand"]["styles"].as<JsonObject>())
    handTouch[s.key().c_str()] = {s.value()["touch_x"] | 96, s.value()["touch_y"] | 180};
  for (const char *t : doc["hand"]["tones"].as<JsonArray>()) {
    if (doc["hand"]["default_tone"] == t) art.defaultTone = art.tones.size();
    art.tones.push_back(t);
  }

  bool ok = !art.pets.empty() && !art.tones.empty();
  for (int i = 0; i < 4; i++)
    ok &= load_png(art.icon[i], std::string("ui/") + ICON_NAME[i] + ".png", 72, 72);
  return load_png(art.heart, "ui/heart.png", 40, 40) && ok;
}

void load_pet(int pet, int coat) {
  const Pet &p = art.pets[pet];
  for (int side = 0; side < 2; side++)
    for (int f = 0; f < FRAME_COUNT; f++)
      load_png(art.pet[side][f],
               pet_dir(pet, coat) + p.id + (side ? "_l_" : "_r_") + FRAME_NAME[f] + ".png", 192, 192);
  load_png(art.toy, "items/" + p.toy + ".png", 96, 96);
}

void load_hand(int pet, int tone) {
  const std::string &style = art.pets[pet].handStyle;
  for (int f = 0; f < HAND_COUNT; f++)
    load_png(art.hand[f], "hand/" + style + "/" + art.tones[tone] + "_" + HAND_NAME[f] + ".png", 192, 192);
  art.touch = handTouch[style];
}

void load_portrait(int pet, int coat) {
  load_png(art.portrait, pet_dir(pet, coat) + "portrait.png", 256, 256);
}

// ---------------------------------------------------------------- backgrounds

static const int BG_W = 1920, BG_H = 480;
static lv_img_dsc_t background[2];
static int shown = 0;                             // which of the two is on screen
static std::string loadingScene;
enum { IDLE, LOADING, READY };
static std::atomic<int> loadState{IDLE};          // shared with the loading task

struct JpegJob { const uint8_t *data; size_t size, pos; uint16_t *out; };

// The JPEG decoder asks for more bytes (a null buffer means "skip ahead").
static size_t jpeg_in(JDEC *jd, uint8_t *buf, size_t want) {
  JpegJob *job = (JpegJob *)jd->device;
  if (want > job->size - job->pos) want = job->size - job->pos;
  if (buf) memcpy(buf, job->data + job->pos, want);
  job->pos += want;
  return want;
}

// The JPEG decoder hands back a small decoded block.
static int jpeg_out(JDEC *jd, void *bitmap, JRECT *r) {
  JpegJob *job = (JpegJob *)jd->device;
  const uint8_t *p = (const uint8_t *)bitmap;
  for (int y = r->top; y <= r->bottom; y++)
    for (int x = r->left; x <= r->right; x++, p += 3)
      job->out[y * BG_W + x] = lv_color_make(p[0], p[1], p[2]).full;
  return 1;
}

static void decode_background() {
  lv_img_dsc_t &img = background[1 - shown];
  size_t size;
  uint8_t *file = read_file("scenes/" + loadingScene + ".jpg", size);
  const size_t POOL = 16 * 1024;
  void *pool = malloc(POOL);
  JDEC jd;
  JpegJob job = {file, size, 0, (uint16_t *)img.data};
  bool ok = file && pool && jd_prepare(&jd, jpeg_in, pool, POOL, &job) == JDR_OK &&
            jd.width == BG_W && jd.height == BG_H && jd_decomp(&jd, jpeg_out, 0) == JDR_OK;
  if (!ok) printf("bad background: %s\n", loadingScene.c_str());
  free(pool);
  free(file);
  loadState = READY;
}

int scene_ground_y(const std::string &scene) {
  auto it = groundY.find(scene);
  return it == groundY.end() ? 336 : it->second;
}

bool scene_start(const std::string &scene) {
  if (loadState == LOADING) return false;
  for (auto &b : background) reserve(b, BG_W, BG_H, LV_IMG_CF_TRUE_COLOR, 2);
  loadingScene = scene;
  loadState = LOADING;
  hal_async(decode_background);
  return true;
}

bool scene_ready() { return loadState == READY; }

const lv_img_dsc_t *scene_swap() {
  shown = 1 - shown;
  loadState = IDLE;
  return &background[shown];
}

const lv_img_dsc_t *scene_now(const std::string &scene) {
  while (!scene_start(scene)) hal_wait();
  while (!scene_ready()) hal_wait();
  return scene_swap();
}
