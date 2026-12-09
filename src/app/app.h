// The classroom pet itself: what it does, what is drawn, how it reacts.
#pragma once
#include <stdint.h>

enum class Input { Press, Hold, Turn, Tap };
enum class Mode { Awake, Menu, Picker, CoatPicker, Settings, Asleep };
enum class Act { Idle, Walk, Happy, Petting, Play };

bool app_begin(uint32_t now);                             // false if the art is missing
void app_input(Input in, int x, int y, uint32_t now);     // Turn: x = +1/-1. Tap: x,y on screen
void app_tick(uint32_t now);                              // advance and draw one step
uint32_t app_frame_ms(uint32_t now);                      // how long until the next step

// A peek inside, used by the simulator's tests and the serial log.
struct AppStatus { Mode mode; Act act; int pet, coat, tone, sceneIndex, scenesVisited; float light, petX; };
AppStatus app_status();
