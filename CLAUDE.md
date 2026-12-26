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
  937 x 512 would be 50.027 for 50.021, not tried). PCLK must come from the 240 MHz PLL (/ 10); the
  driver's default 160 MHz does not divide to 24. Measured: 50.080 Hz, picture good.
- LCD refresh cost (one frame buffer in PSRAM, two 10-line bounce buffers): 11.6% of core 0, up to
  52 us at a time; core 1 0.4%. The driver preloads the cache, so the CPU does not wait for the
  PSRAM, but the PSRAM is busy at least a quarter of the time: keep the Spectrum's RAM and ROMs in
  internal RAM and the Z80 on core 1.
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
PlatformIO + ESP-IDF 5.2.1 (espressif32@6.6.0), as vgm-soundcard and TouchDuino. Run pio from
PowerShell. Tell the user before every upload.

## Z80 core (`src/z80/`)
- `z80_core.h` is a template: the machine's .c file defines the memory, port and contention hooks and
  includes it, so they are compiled in without calls. No ESP32 code in it.
- Exact T-state and address for every bus access and idle cycle, WZ and Q included, so contention only
  needs the hooks. The machine gives INT (`z80_interrupt`) and calls `z80_rebase` at each frame's end.
- **After any change to it run `~/.platformio/penv/Scripts/python.exe test/z80/run.py`** (about a
  minute): our own checks, FUSE's tests, SingleStepTests (1,604,000, bus included), ZEXDOC, ZEXALL.
  All pass (2026-12-26). The suites are fetched into `test/z80/data/` (git-ignored, 1.4 GB).
- PC compiler: Zig 0.13's clang in `D:/Github/Tools/zig` (this PC's Visual Studio has no Windows SDK).

## Plan
- [x] Display: EXIO5 low, backlight and panel on, 800 x 480 RGB at 50.080 Hz
- [x] I2S test tone through the PCM5102
- [x] Z80 core (our own), tested on the PC; its speed on the S3 is not measured yet
- [ ] 48K machine: ULA, contended memory, interrupts, picture and border at 50 Hz
- [ ] Touch keyboard (GT911)
- [ ] 128K: paging, AY-3-8912 (from vgm-soundcard's SSG), beeper + AY mixed to I2S
- [ ] Load games from SD (.tap / .tzx / .z80 / .sna)

## Folders
- `images/`: the user's photos for Claude to look at. Git-ignored (location data).
- `docs/waveshare/`: Waveshare's schematic and demo code, git-ignored (not ours to publish).
