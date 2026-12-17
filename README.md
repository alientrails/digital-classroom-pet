<p align="center"><a href="PROGRESS.md"><img src=".github/progress.svg" alt="Project progress: 67%" width="620"></a></p>

# Digital classroom pet

A gentle pet for a third-grade class, on an Elecrow CrowPanel 2.1" round touch screen with a knob.
There is nothing to feed and no score. Holding the knob puts it to sleep, and only a person can wake it.
It never goes online.

![Simulator screenshots](docs/preview.png)

## Using it

| Do this | What happens |
|---|---|
| **Turn** the knob | Opens the menu, then moves the highlight |
| **Press** the knob | Opens the menu, then does the highlighted thing. Wakes a sleeping pet |
| **Hold** the knob 3 seconds, then let go | The pet sleeps, from any screen |
| **Hold** the knob 10 seconds | Settings, from the pet or its menu (turn for the next one, press or tap to change it) |
| **Tap** an icon, or the middle | Does it: Pet, Play, Explore, Sleep |
| **Tap** the pet | Opens the menu |
| **Tap** the ground | The pet goes there |

While the knob is held, the seconds are written on the screen in marker pen and wiped off again, with a
message saying when to let go.
Pushing hard on the glass also clicks the knob, so a press that comes with a tap is ignored.

## Status

| | |
|---|---|
| Art downloaded and checked | Done; 10 strips re-rolled, and a brown pitbull added, so the manifest is newer than `BUILD_BRIEF.md` |
| Converter, firmware, bring-up sketch | Written, and they compile |
| App behaviour | Tested in the simulator |
| **Anything on the real board** | **Not tested yet: the board arrives Thu Dec 10** |

## When the board arrives

Install [PlatformIO](https://platformio.org) and plug in the board.

1. **Flash the hardware test** and follow the checks at the top of `src/bringup/main.cpp`:
   ```
   pio run -e bringup -t upload && pio device monitor
   ```
   - Bars should be red, green, blue, white. If not, flip `SWAP_RED_BLUE` in `src/board/board.cpp`.
   - The dot should land under your finger. If not, set `TOUCH_Y_OFFSET` in the same file.
   - One knob click should be one step, and clockwise should go right.
2. **Flash the pet** (the program, then the art):
   ```
   pio run -e pet -t upload && pio run -e pet -t uploadfs
   ```
3. **Watch the log** with `pio device monitor`. Every 10 s it prints frames per second, free PSRAM and
   scene count. Awake should be 20 fps or more, and free PSRAM should not shrink.

Still to prove on the board:
- [ ] Sleeps within 2 s of letting go, including while a pet's art is loading
- [ ] 20 fps or better while walking
- [ ] No flicker while a scene loads or a setting saves (reading flash can disturb this type of screen)
- [ ] Free PSRAM unchanged after 100 scene changes
- [ ] An hour asleep; unplugged while asleep
- [ ] All six pets look right

## How it works

```
assets/raw/  --tools/convert_assets.py-->  data/  --uploadfs-->  board's flash  -->  PSRAM  -->  screen
```

| Path | What it is |
|---|---|
| `src/app/app.cpp` | The pet: behaviour, menus, sleep. Start here; numbers to tweak are at the top |
| `src/app/assets.cpp` | Reads `pets.json`, decodes pictures |
| `src/app/knob.cpp` | Debounce, press and hold |
| `src/app/hal.h` | The few things the app asks of the hardware |
| `src/board/` | Pins and drivers for this board |
| `src/pet/main.cpp` | Joins the app to the board |
| `src/bringup/main.cpp` | Hardware test |
| `src/sim/main.cpp` | Runs the app on a PC and tests it |
| `data/` | Generated; do not edit |

**Why it doesn't leak memory:** every picture's memory is taken once and reused.
**Why travel doesn't freeze:** there are two background buffers. One is shown while the other fills on
the second processor core.
**Why backgrounds don't need to loop:** the pet turns round before the edge of the painting.

### Simulator

Runs the same app code with a pretend clock, so an hour asleep takes under a second.
It checks behaviour, not speed or drivers. Screenshots go to `sim_out/`.

```
pio run -e sim && .pio/build/sim/program
```

### Adding a pet

1. Save its `base.png`, `walk_strip.png` and `pose_strip.png` in `assets/raw/pets/<id>/`.
2. Copy a pet's entry in `assets/runway-manifest.json` and change it.
3. Run `python3 tools/convert_assets.py` (needs Pillow and NumPy), which writes `data/pets.json`.
4. `pio run -e pet -t uploadfs`. No code changes.

## Hardware notes

- **Touch chip: CST826** at I2C 0x15, according to Elecrow's code and datasheet folder.
- **No speaker or buzzer** on Elecrow's schematic, so there is no sounds setting.
- Elecrow's repo now uses LVGL 9.1. This project stays on 8.3.11 as the brief asks; its other
  library versions match Elecrow's.

## Differences from the brief

- **Knob:** a press selects, a 3-second hold sleeps and a 10-second hold opens Settings. The brief's
  one-press sleep went off by accident, because tapping the glass firmly clicks the knob.
- **Ground line:** set per scene (y=380-420) instead of 336, which fell on walls and shop doors.
  Change `GROUND_Y` in the converter.
- **Sounds:** left out; there is no speaker.
- **Walk frames** share one crop box, so the animation doesn't jitter.
