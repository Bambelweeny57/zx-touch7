# zx-touch7 – working notes for Claude

A **ZX Spectrum 48K / 128K emulator** on a **Waveshare ESP32-S3-Touch-LCD-7**, with an on-screen
touch keyboard, AY emulation and a PCM5102 I2S DAC. Started 2026-12-26. The user's general
preferences, machines and workflow (branch + compare link, commit only when asked, tell before
flashing) are in `~/.claude/CLAUDE.md`.

The user's rules for this project (2026-12-26): **write the emulator ourselves**, only referencing
other emulators and docs (no copied cores). **Legit ROMs only**: the user supplies the ROM header
file themselves. It **is** committed (user, 2026-12-26: Amstrad allows the Spectrum ROMs to be
distributed with emulators) on two conditions: the ROM data is never modified (patch behaviour in
the emulator, not in the bytes), and a comment at the top of the file says so, with Amstrad's
copyright and permission. It is `src/roms/roms.h` (ROM48, ROM128_0, ROM128_1, CRC32s checked
2026-12-26: ddee531f, e76799d2, b96a36be). A top-level `roms/` and `*.rom` files stay git-ignored.
If the S3 turned out not to be good enough, the fallback was a Mega Drive emulator on the 4.3"
ESP32-P4; the S3 7" was checked and looks fine for the Spectrum.

Related repos: `D:\Github\Repos\vgm-soundcard` (AY / SSG code, I2S output, the touch28 LVGL player
on a Waveshare 2.8" board: reuse what fits, e.g. its SSG emulation and `output`), TouchDuino
(`D:\Github\Repos\esp32-touchduino`: tape loading, ZX file formats).

## Board (checked 2026-12-26 against the V1.2 schematic)
- Module ESP32-S3-WROOM-1-N16R8: ESP32-S3 rev v0.2, 40 MHz crystal, MAC e8:f6:0a:a1:a8:f4,
  16 MB quad flash (maker 0x46, device 0x4018: not the XMC chip vgm-soundcard needed a bootloader
  fix for), 8 MB octal PSRAM (GPIO 35-37 belong to it).
- Shipped with Waveshare's Arduino factory demo (Wi-Fi attempt, I2C scan). Restore it from
  Waveshare's repo if wanted. Replaced by our own firmware on 2026-12-26.
- LCD: 800 x 480 RGB565, ST7262, parallel RGB: VSYNC 3, HSYNC 46, DE 5, PCLK 7, data on
  0, 1, 2, 10, 14, 17, 18, 21, 38, 39, 40, 41, 42, 45, 47, 48 (colour bit order in `src/board.h`).
  We run it at 24 MHz with 936 x 512 total = **50.080 Hz, exactly a 48K Spectrum's rate** (128K:
  937 x 512 would be 50.027 for 50.021, not tried: it runs 0.12% fast at the 48K's rate). PCLK must come from the 240 MHz PLL (/ 10); the
  driver's default 160 MHz does not divide to 24. Measured: 50.080 Hz, picture good.
- LCD refresh: no frame buffer. The interrupt on core 0 (`on_bounce_empty`) makes the picture from a
  Spectrum screen (400 x 240, 4 bits, 48 KB in internal RAM, two of them) into the two 10-line bounce
  buffers: 3.5 ms a frame, 17% of core 0. (An 800 x 480 frame buffer in PSRAM took 11.6%, but kept
  the PSRAM busy at least a quarter of the time.)
- Touch: GT911 on I2C SDA 8 / SCL 9, address 0x5D, IRQ GPIO 4.
- CH422G I/O expander on the same I2C (answers at 0x20-0x27 and 0x30-0x3F):
  EXIO1 CTP_RST, EXIO2 DISP (backlight), EXIO3 LCD_RST, EXIO4 SD_CS, **EXIO5 USB_SEL**,
  EXIO6 LCD_VDD_EN (high = on). It keeps its state over an ESP32 reset and its levels power up
  high: write the levels (0x38) before turning the outputs on (0x24).
- **EXIO5 / USB_SEL** drives an FSUSB42 that switches GPIO 19/20 between the "USB" socket and the
  TJA1051 CAN chip. 10k pull-down: low = USB, the default. The factory demo sets it high (CAN),
  which is why Windows saw the native USB only briefly (as COM14) and then lost it. **Our
  firmware must keep EXIO5 low.**
- SD: SPI MOSI 11, SCK 12, MISO 13, CS on EXIO4.
- RS485 on GPIO 15/16. Sensor AD connector J8: 3V3, AD = GPIO 6, GND.
- Sockets: "UART1" USB-C = CH343P (COM15 here); "USB" USB-C = the ESP32's own USB via the FSUSB42.
- UART1 / UART2 slide switch: another FSUSB42 sends GPIO 43 (TXD0, via 499 R R107) and GPIO 44
  (RXD0) either to the CH343 or to the UART2 header H3 (3V3, GND, RXD, TXD).
- No audio on the board. CS8501 battery charger.

## DAC (PCM5102, agreed 2026-12-26)
BCK -> GPIO 44 (UART2 RXD), LCK -> GPIO 43 (UART2 TXD), DIN -> GPIO 6 (Sensor AD), VIN / GND from
the UART2 header, SCK to GND. Switch on UART2, so flashing and the console go over the "USB" socket
(native USB Serial/JTAG, EXIO5 low). Pads: FLT L, DEMP L, XSMT H, FMT L. 44.1 or 48 kHz.
Working 2026-12-26 (rough wiring, sound bar): 48 kHz, 16-bit Philips stereo (`src/audio.c`).
Flash and console: the native USB, COM14 (opening the port resets the board). If it disappears, hold
BOOT and tap RESET, or put the switch on UART1 and use COM15.

## Build
The firmware fills 91% of its 1 MB partition (2026-12-27): a larger one is needed before much more goes in.

PlatformIO + ESP-IDF 5.2.1 (espressif32@6.6.0), as vgm-soundcard and TouchDuino. Run pio from
PowerShell. Tell the user before every upload.

## Z80 core (`components/z80/`)
- `z80_core.h` is a template: the machine's .c file defines the memory, port and contention hooks and
  includes it, so they are compiled in without calls. No ESP32 code in it.
- Exact T-state and address for every bus access and idle cycle, WZ and Q included, so contention only
  needs the hooks. The machine gives INT (`z80_interrupt`) and calls `z80_rebase` at each frame's end.
- **After any change to it run `~/.platformio/penv/Scripts/python.exe test/z80/run.py`** (about a
  minute): our own checks, FUSE's tests, SingleStepTests (1,604,000, bus included), ZEXDOC, ZEXALL.
  All pass (2026-12-26). The suites are fetched into `test/z80/data/` (git-ignored, 1.4 GB).
- PC compiler: Zig 0.13's clang in `D:/Github/Tools/zig` (this PC's Visual Studio has no Windows SDK).

## 48K machine (`components/spectrum/`)
- Also plain C: `test/spectrum/run.py` boots it on the PC, types a BASIC program, checks contention,
  beam, FLASH and border timing, and saves its screens as PNGs in `test/spectrum/build/`.
- Speed on the S3 (2026-12-26): 6.25 ms a frame waiting for a key in BASIC, of the 19.97 there are.
- Runs on core 1 from internal RAM (`linker.lf`). It has to be a component for that: PlatformIO links
  the files in `src/` directly, so linker fragments do not reach them.
- `display_show` waits for the LCD to take the screen: that is what keeps the 50.080 Hz.
- Sound: 48 kHz is exactly 875/12 T-states a sample, and LCD, Spectrum and I2S share one crystal, so a
  frame is 958.464 samples and nothing drifts: no resampling. `spectrum_frame` leaves the samples in
  `sound`; `src/audio.c` keeps 20 to 40 ms queued and counts the times it ran dry ("sound gaps").
- Not checked against real hardware or timing test programs yet: floating bus and border positions.

## 128K machine (2026-12-26, the same `components/spectrum/`)
- `spectrum_set_model` switches; times in `models[]`: 228 T-states a line, 70908 a frame, first held up access at
  14361, INT 36. Memory is 8 banks of 16 KB from the caller (`spectrum_memory_t`), reached through `map[4]` (pointers
  less the address). `BANK_ORDER` puts the most used first, and the 48K's three in one piece in snapshots and tests.
- `find_memory` (`src/main.c`): 6 of the 8 banks fit in internal RAM (50 KB stays free), the rest are in PSRAM. The BASIC
  ROM in use has an internal copy; the 128K's editor runs from flash.
- `ay.c`: our own AY-3-8912, from event to event instead of tick by tick. Tones above 22 kHz count as their average:
  Marauder leaves channels at period 0, and that took 4 ms a frame. Sound is stereo pairs now (`sound`, `audio_write`).
- A sample is 42539 / 575 T-states on the 128K: not exact, but it takes days to add up to a frame.
- Speed on the board: 6.6 to 8.2 ms a frame in games with music, no late frames or sound gaps.
- The setting "Machine" counts at power on, Reset and tapes; a snapshot brings its own machine until then. Tapes on the
  128K: ENTER on the menu's Tape Loader. The fast load only acts with the BASIC ROM paged in.
- Checked with D.N.A. Warrior, Marauder (`m/MARAUDER.TAP` works), Auf Wiedersehen Monty, Gauntlet, Amaurote, Arkanoid 2 and
  Dream Warrior. The first is 128K only (black screen on a 48K), and without a Kempston it reads FIRE as held.
- Not done: reads of 7FFDh (on a real one they write to it), the AY's port, +2A / +3 paging. Not checked: timing test programs.

## Touch keyboard
- `src/keyboard.c`: fingers to key matrix, plain C; `test/keyboard/run.py` tests it on the PC by typing
  into the emulated Spectrum. The user chose (2026-12-26) a keyboard that slides over the picture: the
  menu bar shows it, a tap on the picture hides it, and the picture moves up to keep its last lines in view.
- A shift tapped on its own latches for the next key; CAPS then SYMBOL gives E mode.
- Two of them: the 48K's 40 keys, and on a 128K the grey +2's 58 (user, 2026-12-27), by the machine that is running
  (`ui_set_machine`). The +2's layout is the table `plus2` in `keyboard.c`; each key presses one or two of the 48K's, as its
  own membrane does. Its look and legends are after a photo of a real one: no keywords except LOAD, CODE and RUN.
- `src/keyboard.bin` and `keyboard_plus2.bin` are the pictures, drawn by `tools/keyboard.py` (needs Pillow; it reads that
  table): run it after changing legends, colours or the table. PlatformIO needs them listed in platformio.ini and src/CMakeLists.txt.
- `src/touch.c`: our own GT911 driver, polled every 5 ms on core 0 (`src/ui.c`).

## Menu and settings
- A tap on the picture brings down the bar: Games, Keyboard, Joystick, Settings, Reset (asks first).
  Pages (Settings, Games) fill the screen, and the Spectrum waits meanwhile.
- `src/menu.c`, `gfx.c`, `settings.c`: plain C; `test/menu/run.py` tests them and saves the screens as
  PNGs. The fonts and icons are `src/font.bin` (`tools/font.py`, needs Pillow; the icons are drawn there).
- Look (user, 2026-12-26): TouchDuino's blue glass, 3D buttons, icons, and the Spectrum's stripes on
  the right. New pages and buttons use the same (`gfx_glass`, `face`, `gfx_stripes`).
- **To add a setting:** a line in the enum (`settings.h`) and one in the table (`settings.c`); the page
  shows it by itself. `is_key` settings get a page to choose the key. Planned: joystick size; I2C pads.
- Saved in `zx-touch7.cfg` on the SD card when the page closes, not in flash: flash writes can disturb the LCD.
- A change of volume beeps: `ui_take_beep`, played by the Spectrum task while it is paused (only that task
  writes sound). The White level row has a preview in the real level (`setting_white`).
- `display_panels`: pictures in PSRAM over the top and bottom of the Spectrum's.

## SD card and Games page
- `src/storage.c`: SPI at 20 MHz, FAT32. CS is on the expander, so ESP-IDF gets `SDSPI_SLOT_NO_CS`: we give the
  card its first clocks with CS high, then keep it low (nothing else is on that bus). Opening Games checks
  the card again, so it can be changed.
- `src/files.c` lists a folder; the page starts in `/games` if the card has it, else at its root (the user's
  card has folders 0 FAV, 123, a to z there).
- `components/spectrum/snapshot.c`: reads and writes 48K and 128K: `.sna` and `.z80` (versions 1-3) in, `.z80` out.
  Loaded into PSRAM on core 0, then taken over by the Spectrum's task between two frames.

## Tapes
- `components/spectrum/tape.c` turns `.tap` and `.tzx` into the signal; not supported: CSW (18h) and
  generalized data (19h) blocks. `tape_open` checks the whole file first.
- Choosing a tape resets the Spectrum and types LOAD "" (`spectrum_load_tape`). It plays when something reads the
  EAR port like a loader (`listen`), and stops after 60 frames of quiet, so there are no Play / Stop buttons.
  Reads of a single key row other than SPACE's do not count: Decathlon's menu polls 1-5 in a loader-like loop.
  Without counting in B, the program must also test bit 6 (`tests_ear`). The log says when it plays and stops.
- A `.tap` has no stop marks: after a pause the tape stops if nothing is listening (`rested`), so the next part (Decathlon day 2)
  is not heard. `.tzx` marks: 20h with 0 always stops; 2Ah "stop if 48K" stops too, but not on the 128K (`on_128`).
- Setting "Tape speed": Fast (default; user agreed 2026-12-26) or Real. Fast: when the ROM's LD-BYTES does its first
  IN (PC = 0564h) a standard block is loaded at once (`load_bytes`; the ROM is not changed), and other blocks play
  with frames skipped (`skip_frames` in `src/main.c`).
- The file stays in PSRAM while in use; `ui_insert_tape` keeps the one in use and the next.

## PC link: use it to test on the board
- `tools/link.py` (its help lists the commands) over the USB socket, `src/link.c` on the board: load and save
  snapshots, registers, peek / poke, keys, touches, `screen` (the Spectrum) and `lcd` (everything, menus
  included) as PNG, `ls` / `get` / `run` files on the SD card, `set` a setting. Several commands in one call. Opening the port this way does not reset the board.
- No 5-second log line means that a menu page is open: the Spectrum waits then.
- A 5-frame key press is too short for Manic Miner's title screen; `key` holds for 10.

## Joysticks and I2C (agreed 2026-12-26)
- Plan for the expander (user, 2026-12-26): probably a Pi Pico as an I2C device at a free address, which can also be
  the USB host for a joypad; else SX1509 at 0x70 / 0x71 or TCA9539. The user cannot get the AW9523B, and an MCP23017
  clashes with the CH422G. The S3's own USB socket stays for the PC (ESP-IDF 5.2.1 has no hub support either).
- On-screen joystick in the side borders (`src/joystick.c`, `test/joystick/run.py`): stick left, fire right
  (user, 2026-12-26; a setting swaps them); Kempston, Sinclair 1 (6-0) and 2 (1-5), Cursor, own keys. The
  Joystick button in the bar turns it on and off, and that is saved too (`SET_JOYSTICK`, not on the page).
  Its round pads are laid over the picture in the LCD interrupt (`add_pads`), so the border shows around them.
- The Kempston interface is there from power on: games look for it once, when they start. No ENTER button by the
  joystick (tried; the user does not want it, 2026-12-26).
- Auto fire (`joystick_auto_fire`): on and off for whole frames of the Spectrum, 5 / 8 / 12 / 25 shots a second, for every
  joystick type. A game that looks at the joystick every second frame can miss 25 a second: use a slower one.
- With it on, touches at the sides (200 pixels, from line 120 down) are the joystick's; the middle opens the menu.
- The Kempston port (A5-A7 low) only answers while the joystick is on and set to Kempston.
- Manic Miner looks for a Kempston only before its title screen (flag at 8459h), and the snapshots in `games/`
  were saved after that without one: Kempston does nothing there until a game is over. Own keys (O P SPACE) work.
- Later perhaps a 16-bit I2C expander for real joysticks or a Spectrum keyboard (8 + 5 lines). **Not an
  MCP23017 or PCF8575** (0x20-0x27: the CH422G is there): AW9523B (0x58-0x5B) or TCA9539 (0x74-0x77).

## Snapshots from tapes
ZEsarUX without a window (`--vo null --ao null --enable-remoteprotocol`, port 10000 or
`--remoteprotocol-port`): `smartload`, wait, `snapshot-save x.sna` / `x.z80`, `save-screen x.scr`. Paths
must have no spaces. Manic Miner's are in `games/01 FAV/` (git-ignored), saved on its title screen.

## Plan
- [x] Display: EXIO5 low, backlight and panel on, 800 x 480 RGB at 50.080 Hz
- [x] I2S test tone through the PCM5102
- [x] Z80 core (our own), tested on the PC
- [x] 48K machine: ULA, contended memory, interrupts, picture and border at 50 Hz
- [x] Touch keyboard (GT911)
- [x] Beeper through the DAC (heard on the board 2026-12-26)
- [x] Menu bar and settings
- [x] SD card, saved settings, Games page, 48K .sna / .z80
- [x] PC link
- [x] Tapes from SD (.tap / .tzx)
- [x] On-screen joystick
- [x] 128K: paging, AY-3-8912 (our own), AY mixed with the beeper, stereo
- [x] Auto fire
- [ ] Real joysticks over I2C (above)

## Folders
- `images/`: the user's photos for Claude to look at. Git-ignored (location data).
- `docs/*.png`: the README's pictures, from the board's LCD (`tools/link.py lcd`). `banner.png` is drawn by
  `tools/make_banner.py` (needs Pillow) around `keyboard-plus2.png`.
- `docs/waveshare/`: Waveshare's schematic and demo code, git-ignored (not ours to publish).
