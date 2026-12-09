// The few things the app needs from the machine it runs on.
// Implemented twice: src/pet/main.cpp (real board) and src/sim/main.cpp (PC).
#pragma once
#include <stdint.h>

extern const char *HAL_DATA_DIR;             // folder holding pets.json and the art
void hal_backlight(int percent);             // 0 = off, 100 = full
int  hal_load(const char *key, int fallback);// read a saved setting
void hal_save(const char *key, int value);   // save a setting (survives power loss)
void hal_erase();                            // forget all saved settings
uint32_t hal_random();
void hal_async(void (*job)());               // run job without blocking animation
void hal_wait();                             // short pause while waiting for a job
