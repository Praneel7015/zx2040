# ZX2040 on a Pico-GB handheld with a 1.8" ST7735

This branch adds a build of ZX2040 for the
[Pico-GB](https://github.com/YouMakeTech/Pico-GB) handheld wiring with a 1.8"
128x160 ST7735 display module and the I2S amplifier. It goes with the Game
Boy build and SD-card boot loader at
[Praneel7015/Pico-GB](https://github.com/Praneel7015/Pico-GB) and the NES,
Master System / Game Gear and Doom ports listed there.

Written with the help of an AI assistant (Anthropic's Claude). Not yet tested
on real hardware: it was checked in a cycle-counted RP2040 emulator (see
"Testing").

Without `-DHANDHELD=ON` this repository builds exactly as before.

## Download

Ready-made files are on the [releases page](https://github.com/Praneel7015/zx2040/releases/latest):
`ZX.uf2` (for the SD boot loader) and `ZX-standalone.uf2`. The SD boot loader itself (`handheld_loader.uf2`) is in the
[Pico-GB release](https://github.com/Praneel7015/Pico-GB/releases/latest).

Every push is built by GitHub Actions (`.github/workflows/handheld.yml`), and a tag like `st7735-v1.0` publishes a release. To build the same files on a PC (arm-none-eabi-gcc and pico-sdk 2.1.1): `PICO_SDK_PATH=/path/to/pico-sdk .github/scripts/build-handheld.sh` puts them in `dist/`.

## What changes on the handheld

* **Picture**: the 256x192 Spectrum screen is scaled to 160x120 by area
  averaging (8 pixels to 5 both ways), so thin lines and small text stay
  visible instead of being dropped; 4-pixel bars above and below show the
  border colour (menu: `border` off makes them black). ZX2040's tracking of
  changed screen lines still works: one row of characters (8 lines) becomes
  exactly five panel rows, and only changed rows are sent. The second core
  does the scaling and drives the panel by DMA, so the emulator keeps the
  first core to itself. The `scaling` menu entry is not used.
* **Sound**: the beeper goes to the I2S amplifier (GP26 DIN, GP27 BCLK, GP28
  LRCLK) at 44.1 kHz instead of a PWM pin. Each batch of sound waits for the
  previous one to finish playing, which holds the emulation at the real
  Spectrum's 50 frames a second when the Pico is fast enough (the `sync`
  menu entry is not needed and is gone). `volume` sets the level.
* **Clock**: like upstream, 400 MHz at 1.3 V for full speed. Not every Pico
  manages that: if yours is unstable, hold RIGHT while switching on (300 MHz)
  or lower `clock` in the menu; games then run slower.
* **Games**: one `.z80` snapshot (48K) put in flash at 0x10080000 by the SD
  boot loader, with its keymap found in a built-in copy of
  `games/keymaps.txt` (matched by memory contents, as upstream). The
  upstream `games.bin` bundle (`games/loadgames.py`) also still works with
  the stand-alone build.

## Controls

| Button | Does |
|---|---|
| D-pad | left / right / up / down, as mapped by the game's keymap |
| A or B | fire |
| START | open the menu (UP/DOWN choose, LEFT/RIGHT change a setting); START again closes it and goes back to the game where it was (fire on the game restarts it, as upstream) |
| SELECT + START, hold 2 s | back to the boot loader's list |
| LEFT + RIGHT, hold | open the menu (upstream) |

Games without a keymap get upstream's default one (Kempston joystick).

## Building

```bash
cmake -S . -B build-hh -DHANDHELD=ON -DPICO_BOARD=pico -DPICO_SDK_PATH=/path/to/pico-sdk
cmake --build build-hh
```

| Target | For |
|---|---|
| `zx_handheld_loader` | the SD boot loader: copy `zx_handheld_loader.uf2` to the card as `ZX.uf2` |
| `zx_handheld` | flashing on its own; then a game with `games/loadgames.py`, or one `.z80` with `picotool load -v -t bin game.z80 -o 0x10080000` |

Display settings are passed with
`-DST7735_DEFS="ST7735_MADCTL=0xA8;ST7735_INVERT=1"` (picture upside down:
`ST7735_MADCTL=0xA8`, as the default `0x68` puts the module's SD slot on
top; red and blue swapped: `0x60` or `0xA0`; colours like a
negative: `ST7735_INVERT=1`; a line of garbage on one edge:
`ST7735_XOFF=1;ST7735_YOFF=2`).

## With the boot loader

1. Flash the boot loader once (`handheld_loader.uf2` from the Pico-GB repo).
2. Copy `ZX.uf2` and your `.z80` files to the root folder of the SD card.
3. Switch on, choose a game from the list, press A.

Only 48K snapshots in the compressed `.z80` format load (as upstream;
others show "PLEASE LOAD GAMES", SELECT+START goes back);
`.tap`/`.tzx` tapes and 128K games don't.

## Testing

Run in the rp2040js emulator (both cores, cycle-counted) with a model of the
ST7735, using the demo in `games/z80`.

## Files

* `handheld/hh_zx.h`: scaler, I2S sound, clock and buttons for this build
* `handheld/hh_display.h`: the part of `st77xx.h`'s interface `zx.c` uses,
  on the handheld's ST7735 driver
* `handheld/st7735.c/.h`, `handheld_boot.h`, `handheld_app.cmake`: shared with
  the other handheld ports
* `handheld/i2s/`: I2S output from Pico-GB: `i2s.c`/`i2s.h` by Vincent Mistler (MIT), `audio_i2s.pio` by Raspberry Pi (BSD-3-Clause)
* `handheld/handheld.cmake`, `devices/picogb_st7735.h`: build and pins
* `zx.c`, `zx.h`, `CMakeLists.txt`: small changes, each marked `HH_ST7735`
  or `HANDHELD`

All of it is MIT licensed, like ZX2040, except `handheld/i2s/audio_i2s.pio` (BSD-3-Clause, Raspberry Pi).

## Credits

ZX2040 by Salvatore Sanfilippo (antirez), built on Andre Weissflog's
[chips](https://github.com/floooh/chips) emulators. ZX Spectrum ROM ©
Amstrad, who allow its use with emulators. Pico-GB by YouMakeTech.
