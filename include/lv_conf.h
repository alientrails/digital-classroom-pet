// LVGL settings. Anything not listed keeps LVGL's default.
#ifndef LV_CONF_H
#define LV_CONF_H

#define LV_COLOR_DEPTH 16
#define LV_COLOR_16_SWAP 0

// Use the normal heap. On the ESP32, large blocks then land in PSRAM by themselves.
#define LV_MEM_CUSTOM 1

// Our pictures are reloaded in place, so LVGL must not remember old copies.
#define LV_IMG_CACHE_DEF_SIZE 0

// Only used for their decoders (lodepng and tjpgd); see src/app/assets.cpp.
#define LV_USE_PNG 1
#define LV_USE_SJPG 1

#define LV_FONT_MONTSERRAT_20 1
#define LV_FONT_MONTSERRAT_36 1

#endif
