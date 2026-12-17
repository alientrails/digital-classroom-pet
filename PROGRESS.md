# Progress

![Project progress: 67%](.github/progress.svg)

**Overall: 67%** (12 of 18 milestones) · **Stage:** Hardware testing · **Last reviewed:** 2026-12-17

## Summary
This is offline ESP32-S3 firmware that shows a gentle class pet on a round touch screen with a knob. The art, the converter, the firmware and a PC simulator are all written, and the firmware has run on the real board in two sessions. The biggest thing left is the list of acceptance checks on the board, none of which is recorded as passed.

## Milestones
- [x] Build brief and art manifest committed (`BUILD_BRIEF.md`, `assets/runway-manifest.json`)
- [x] Art downloaded, checked and re-rolled where needed (commits 2b9f6f9, 96c1c9d)
- [x] Asset converter and generated data (`tools/convert_assets.py`, `data/pets.json`)
- [x] Bring-up sketch written and run on the real board (`src/bringup/main.cpp`, colour and knob fixes in 658a30e)
- [x] Home scene and walking with a scrolling background (`src/app/app.cpp`, simulator check "walks both ways")
- [x] Sleep and wake, with the state saved across power loss (`hal_save("asleep")`, simulator check "boots back asleep")
- [x] Ring menu and reactions: Pet, Play, Explore, Sleep, tap the ground (`src/app/app.cpp`)
- [x] Travel between scenes with two background buffers (`tick_travel` in `src/app/app.cpp`)
- [x] Pet picker with a coat step, and Settings (`src/app/app.cpp`)
- [x] PC simulator with behaviour checks (`src/sim/main.cpp`)
- [x] A sixth pet added with art and data only (pitbull, commit 89a073b changed no source code)
- [x] Pet firmware running on the real board, with fixes from that session (commit c62d7c7)
- [ ] On the board: sleeps within 2 s of letting go, including while art is loading
- [ ] On the board: 20 fps or better while walking
- [ ] On the board: no flicker while a scene loads or a setting saves
- [ ] On the board: free PSRAM unchanged after 100 scene changes
- [ ] On the board: an hour asleep changes nothing, and it boots back asleep after being unplugged
- [ ] On the board: all six pets look right

## Recent activity
- 2026-12-15: Countdown numbers, hold-to-sleep on the knob, touch read retries and a picker memory fix, from a board session on 2026-12-11
- 2026-12-10: Fixed swapped colours and a reversed knob found on the real board
- 2026-12-08: Firmware build merged (PR #1): converter, pet firmware, bring-up sketch and simulator
- 2026-12-08: Raw art added (43 files), then re-rolled art and a second dog

## Next up
- Run the six board checks listed in the README and record the results
- Update the README "Status" table, which still says nothing has been tested on the board
- Confirm the touch offset and the touch chip on the real board
- Check each of the six pets on the real screen
- Delete the merged `build/firmware` branch

## Blockers and open questions
- The remaining checks need a person with the board. Nothing in the code is known to block them.
- The knob behaviour now differs from the brief (hold 3 s to sleep instead of one press). The brief's "sleeps within 2 s of a press" needs restating for the new behaviour.
- There is no speaker on the board, so the brief's sound setting was dropped.

## How this is tracked
The percentage is completed milestones divided by total milestones in the list above. To update: tick or add milestones, recompute the percentage, update the "Overall" line, then update `.github/progress.svg` (set the fill bar width to percent x 6 and edit the two text labels). The bar at the top of the README shows that image.
